#include <CLI/CLI.hpp>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <iostream>
#include <map>
#include <string>
#include <thread>

#include "message.hpp"
#include "mqtt.hpp"
#include "power.hpp"
#include "store.hpp"

namespace {

using namespace ingest;

volatile std::sig_atomic_t stop_requested = 0;

void on_signal(int) { stop_requested = 1; }

struct Args {
    std::string mqtt_host = "localhost";
    std::uint16_t mqtt_port = 1883;
    std::string client_id = "foreshock-ingest";
    std::string db = "host=localhost user=foreshock password=foreshock-dev dbname=foreshock";
};

enum class Outcome : std::uint8_t { Stored, Dropped };

std::int64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

Outcome drop_message(const std::string& topic, const Invalid& e) {
    std::cerr << "dropped " << topic << ": " << e.message() << "\n";
    return Outcome::Dropped;
}

class Ingest {
  public:
    explicit Ingest(Store store) : store_(std::move(store)) {}

    Outcome handle(const Message& m) {
        auto topic = parse_topic(m.topic);
        if (auto* e = std::get_if<Invalid>(&topic)) return drop_message(m.topic, *e);
        const Topic& t = std::get<Topic>(topic);
        std::string sensor(t.sensor);
        if (t.kind == TopicKind::Cycles) {
            auto parsed = Cycles::parse(m.payload);
            if (auto* e = std::get_if<Invalid>(&parsed)) return drop_message(m.topic, *e);
            const Cycles& c = std::get<Cycles>(parsed);
            if (auto e = c.check_clock(now_us())) return drop_message(m.topic, *e);
            std::uint32_t lost = seq_[sensor].lost_before(c.seq);
            if (lost > 0) {
                std::cerr << sensor << ": " << lost << " batch(es) lost before seq " << c.seq
                          << "\n";
            }
            Watch& watch = power_[sensor];
            if (!watch.is_seeded()) {
                auto last_us = store_.last_sample_us(sensor);
                watch.seed(last_us, store_.last_seq(sensor));
            }
            auto events = watch.feed(c);
            for (const PowerEvent& e : events) {
                char seconds[64];
                std::snprintf(seconds, sizeof seconds, "%.1f",
                              static_cast<double>(e.ends_us - e.starts_us) / 1e6);
                std::cerr << sensor << ": " << as_str(e.kind) << " " << seconds << " s";
                if (e.cause) std::cerr << " (" << as_str(*e.cause) << ")";
                std::cerr << "\n";
            }
            store_.write_cycles(sensor, c, events, watch.last_seq());
        } else {
            auto parsed = Status::parse(m.payload);
            if (auto* e = std::get_if<Invalid>(&parsed)) return drop_message(m.topic, *e);
            const Status& s = std::get<Status>(parsed);
            store_.write_status(sensor, s);
            std::cerr << sensor << ": status fw " << s.fw << "\n";
        }
        return Outcome::Stored;
    }

    bool database_closed() const { return store_.is_closed(); }

  private:
    Store store_;
    std::map<std::string, SeqTracker> seq_;
    std::map<std::string, Watch> power_;
};

int run(const Args& a) {
    Ingest ingest(Store::connect(a.db));
    const std::array<std::string, 2> filters{std::string(TOPIC_PREFIX) + "+/cycles",
                                             std::string(TOPIC_PREFIX) + "+/status"};
    std::cerr << "ingest: mqtt " << a.mqtt_host << ":" << a.mqtt_port << "\n";
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    Subscriber mqtt;
    std::uint64_t stored = 0;
    auto retry = [&mqtt]() {
        std::cerr << "mqtt: " << mqtt.error() << "; retrying\n";
        std::this_thread::sleep_for(std::chrono::seconds(1));
    };
    while (stop_requested == 0) {
        if (!mqtt.is_connected()) {
            if (!mqtt.connect(a.mqtt_host, a.mqtt_port, a.client_id, 15, false) ||
                !mqtt.subscribe(filters, 1)) {
                retry();
                continue;
            }
            std::cerr << "ingest: connected, subscribed to " << filters[0] << ", " << filters[1]
                      << "\n";
        }
        std::optional<Message> message;
        if (!mqtt.poll(std::chrono::milliseconds(500), message)) {
            retry();
            continue;
        }
        if (!message) continue;
        try {
            if (ingest.handle(*message) == Outcome::Stored) ++stored;
        } catch (const std::exception& e) {
            std::cerr << "Error: database write failed, message left unacknowledged: " << e.what()
                      << "\n";
            return 1;
        }
        if (!mqtt.ack(*message)) {
            retry();
            continue;
        }
        if (ingest.database_closed()) {
            std::cerr << "Error: database connection closed\n";
            return 1;
        }
    }
    mqtt.disconnect();
    std::cerr << "ingest: stopped after " << stored << " stored message(s)\n";
    return 0;
}

int cli(int argc, char** argv) {
    CLI::App app{"Store sensor cycles from MQTT in the Foreshock database"};
    Args a;
    app.add_option("--mqtt-host", a.mqtt_host)
        ->envname("FORESHOCK_MQTT_HOST")
        ->capture_default_str();
    app.add_option("--mqtt-port", a.mqtt_port)
        ->envname("FORESHOCK_MQTT_PORT")
        ->capture_default_str();
    app.add_option("--client-id", a.client_id)
        ->envname("FORESHOCK_MQTT_CLIENT_ID")
        ->capture_default_str();
    app.add_option("--db", a.db)->envname("FORESHOCK_DB");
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
