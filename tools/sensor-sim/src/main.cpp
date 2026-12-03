#include <mosquitto.h>

#include <CLI/CLI.hpp>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "foreshock/number.hpp"
#include "sim.hpp"

namespace {

using namespace sensor_sim;
using Clock = std::chrono::steady_clock;

struct Args {
    std::string csv;
    std::string sensor = "fs-sim-001";
    std::string mqtt_host = "localhost";
    std::uint16_t mqtt_port = 1883;
    double speed = 1.0;
    double noise_mhz = 1.0;
    double vrms = 230.0;
    double vrms_noise = 0.3;
    std::optional<std::string> voltage;
    std::vector<std::string> modes;
    std::optional<double> lat;
    std::optional<double> lon;
    std::uint64_t seed = 1;
    bool per_second = false;
    bool summary = false;
    std::int64_t batch_s = 1;
    std::optional<std::string> pairing_code;
    bool dry_run = false;
};

struct MosquittoDelete {
    void operator()(mosquitto* m) const { mosquitto_destroy(m); }
};
using Mosquitto = std::unique_ptr<mosquitto, MosquittoDelete>;

struct Library {
    Library() { mosquitto_lib_init(); }
    ~Library() { mosquitto_lib_cleanup(); }
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
};

struct Session {
    std::atomic<std::size_t> acked{0};
    std::atomic<bool> lost{false};
};

template <typename T>
T value_or_fail(Parsed<T> parsed, const std::string& option) {
    if (auto* e = std::get_if<std::string>(&parsed)) {
        throw std::runtime_error("invalid value for " + option + ": " + *e);
    }
    return std::get<T>(std::move(parsed));
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("reading " + path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string status_json(const Args& a) {
    std::string out = "{\"fw\":\"sim-0.1.0\"";
    if (a.lat && a.lon) {
        out += ",\"lat\":";
        foreshock::append_json(out, *a.lat);
        out += ",\"lon\":";
        foreshock::append_json(out, *a.lon);
    }
    out += "}";
    return out;
}

void check(int rc, const char* what) {
    if (rc != MOSQ_ERR_SUCCESS) {
        throw std::runtime_error(std::string("broker: ") + what + ": " + mosquitto_strerror(rc));
    }
}

void publish(const Args& a, const std::vector<Batch>& all) {
    Library library;
    Session session;
    std::string client_id = "sensor-sim-" + a.sensor;
    Mosquitto client(mosquitto_new(client_id.c_str(), true, &session));
    if (!client) throw std::runtime_error("broker: cannot create the MQTT client");
    mosquitto_publish_callback_set(client.get(), [](mosquitto*, void* user, int) {
        static_cast<Session*>(user)->acked.fetch_add(1, std::memory_order_relaxed);
    });
    mosquitto_disconnect_callback_set(client.get(), [](mosquitto*, void* user, int rc) {
        if (rc != 0) static_cast<Session*>(user)->lost.store(true);
    });
    if (a.pairing_code) {
        check(mosquitto_username_pw_set(client.get(), a.sensor.c_str(), a.pairing_code->c_str()),
              "credentials");
    }
    check(mosquitto_connect(client.get(), a.mqtt_host.c_str(), a.mqtt_port, 15), "connect");
    check(mosquitto_loop_start(client.get()), "network loop");

    std::string topic = "foreshock/v1/" + a.sensor;
    std::string status = status_json(a);
    std::string status_topic = topic + "/status";
    check(mosquitto_publish(client.get(), nullptr, status_topic.c_str(),
                            static_cast<int>(status.size()), status.data(), 1, true),
          "publish");
    std::string cycles_topic = topic + "/cycles";
    auto start = Clock::now();
    std::int64_t t0 = all.empty() ? 0 : all.front().t_us.front();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const Batch& b = all[i];
        if (a.speed > 0.0) {
            auto due = std::chrono::duration<double>(static_cast<double>(b.t_us.front() - t0) /
                                                     1e6 / a.speed);
            std::this_thread::sleep_until(start + std::chrono::duration_cast<Clock::duration>(due));
        }
        std::string payload = to_json(b);
        int rc = mosquitto_publish(client.get(), nullptr, cycles_topic.c_str(),
                                   static_cast<int>(payload.size()), payload.data(), 1, false);
        if (rc != MOSQ_ERR_SUCCESS) {
            mosquitto_loop_stop(client.get(), true);
            throw std::runtime_error(std::string("broker: ") + mosquitto_strerror(rc));
        }
        if (i % 600 == 0) std::cerr << "sensor-sim: batch " << i << "/" << all.size() << "\n";
    }
    std::size_t expected = all.size() + 1;
    auto deadline = Clock::now() + std::chrono::seconds(60);
    while (session.acked.load(std::memory_order_relaxed) < expected) {
        if (Clock::now() > deadline) {
            mosquitto_loop_stop(client.get(), true);
            throw std::runtime_error("broker acknowledged " + std::to_string(session.acked.load()) +
                                     " of " + std::to_string(expected) + " messages");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    mosquitto_disconnect(client.get());
    mosquitto_loop_stop(client.get(), false);
    std::cerr << "sensor-sim: " << expected << " messages acknowledged by the broker\n";
}

int run(const Args& a) {
    if (!valid_sensor(a.sensor)) {
        throw std::runtime_error("--sensor must be 1 to 32 lowercase letters, digits or '-'");
    }
    if (!(a.speed >= 0.0 && std::isfinite(a.speed))) {
        throw std::runtime_error("--speed must be 0 or positive");
    }
    std::string text = read_file(a.csv);
    Series series = value_or_fail(Series::from_csv(text), "--csv");
    Settings settings;
    settings.noise_hz = a.noise_mhz / 1000.0;
    settings.vrms = a.vrms;
    settings.vrms_noise = a.vrms_noise;
    if (a.voltage) settings.ramp = value_or_fail(Ramp::parse(*a.voltage), "'--voltage <VOLTAGE>'");
    for (const std::string& m : a.modes) {
        settings.modes.push_back(value_or_fail(Injected::parse(m), "'--mode <MODES>'"));
    }
    settings.seed = a.seed;
    std::vector<Cycle> measured = cycles(series, settings);
    if (a.batch_s < 1 || a.batch_s > 5) throw std::runtime_error("--batch-s must be 1 to 5");
    if (a.per_second) measured = per_second(measured);
    if (a.summary) measured = summary(measured, 10, 60);
    std::vector<Batch> all = batches(measured, a.batch_s);
    std::size_t bytes = 0;
    std::size_t total = 0;
    for (const Batch& b : all) {
        bytes += to_json(b).size();
        total += b.t_us.size();
    }
    const char* kind = a.per_second ? "1 s averages"
                       : a.summary  ? "entries (1 s averages and cycles)"
                                    : "cycles";
    std::cerr << "sensor-sim: SIMULATION " << a.sensor << " from " << a.csv << ": " << total << " "
              << kind << " in " << all.size() << " batches (" << bytes << " bytes of JSON), noise "
              << foreshock::display_number(a.noise_mhz) << " mHz, " << settings.modes.size()
              << " injected mode(s)\n";
    if (a.dry_run) {
        for (std::size_t i = 0; i < all.size() && i < 2; ++i) std::cout << to_json(all[i]) << "\n";
        return 0;
    }
    publish(a, all);
    return 0;
}

int cli(int argc, char** argv) {
    CLI::App app{
        "Virtual Foreshock sensor: turns a 1 s frequency series into simulated per-cycle "
        "measurements and publishes them as a sensor would (contract v1)"};
    Args a;
    app.add_option("--csv", a.csv, "CSV from fetch-energy-charts: unix_seconds,hz")->required();
    app.add_option("--sensor", a.sensor)->capture_default_str();
    app.add_option("--mqtt-host", a.mqtt_host)->capture_default_str();
    app.add_option("--mqtt-port", a.mqtt_port)->capture_default_str();
    app.add_option("--speed", a.speed, "replay speed; 0 sends as fast as the broker accepts")
        ->capture_default_str();
    app.add_option("--noise-mhz", a.noise_mhz,
                   "measurement noise per cycle, mHz (standard deviation)")
        ->capture_default_str();
    app.add_option("--vrms", a.vrms)->capture_default_str();
    app.add_option("--vrms-noise", a.vrms_noise)->capture_default_str();
    app.add_option("--voltage", a.voltage,
                   "ramp the voltage linearly from --vrms to VOLTS between the two times, then "
                   "hold: VOLTS:FROM_UNIX:TO_UNIX");
    app.add_option("--mode", a.modes, "inject a mode: HZ:DAMPING:AMPLITUDE_MHZ:FROM_UNIX:TO_UNIX")
        ->allow_extra_args(false);
    app.add_option("--lat", a.lat);
    app.add_option("--lon", a.lon);
    app.add_option("--seed", a.seed)->capture_default_str();
    auto* per_second_flag = app.add_flag(
        "--per-second", a.per_second,
        "publish one averaged value per second, like a 1 s public meter, instead of every cycle");
    app.add_flag("--summary", a.summary,
                 "send 1 s averages while the grid is calm and every cycle from 10 s before to 60 "
                 "s after a cycle 0.1 Hz off 50 Hz or outside 230 V +-10 %")
        ->excludes(per_second_flag);
    app.add_option("--batch-s", a.batch_s, "seconds of data per batch, 1 to 5")
        ->capture_default_str();
    app.add_option("--pairing-code", a.pairing_code,
                   "pairing code from foreshock-pair; sent as the password with the sensor id as "
                   "user");
    app.add_flag("--dry-run", a.dry_run, "print the first batches as JSON instead of publishing");
    CLI11_PARSE(app, argc, argv);
    return run(a);
}
}

int main(int argc, char** argv) {
    try {
        return cli(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
    } catch (...) {
        std::fputs("Error: unexpected failure\n", stderr);
    }
    return 1;
}
