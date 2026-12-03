#include "sim.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "foreshock/number.hpp"
#include "foreshock/parse.hpp"

namespace sensor_sim {
namespace {

std::int64_t div_euclid(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if (a % b < 0) q = b > 0 ? q - 1 : q + 1;
    return q;
}

std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        std::size_t at = s.find(sep, start);
        if (at == std::string_view::npos) {
            parts.push_back(s.substr(start));
            return parts;
        }
        parts.push_back(s.substr(start, at - start));
        start = at + 1;
    }
}

std::optional<std::vector<double>> fill(const std::vector<std::optional<double>>& v) {
    std::vector<std::pair<std::size_t, double>> known;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (const auto& value = v[i]; value.has_value()) known.emplace_back(i, value.value());
    }
    if (known.empty()) return std::nullopt;
    auto first = known.front();
    auto last = known.back();
    std::vector<double> out(v.size(), 0.0);
    for (std::size_t k = 0; k < first.first; ++k) out[k] = first.second;
    for (std::size_t w = 0; w + 1 < known.size(); ++w) {
        auto [i, a] = known[w];
        auto [j, b] = known[w + 1];
        for (std::size_t k = i; k <= j; ++k) {
            out[k] = a + (b - a) * static_cast<double>(k - i) / static_cast<double>(j - i);
        }
    }
    for (std::size_t k = last.first; k < out.size(); ++k) out[k] = last.second;
    return out;
}

Parsed<std::vector<double>> numbers(std::string_view s, std::size_t count, const char* expected) {
    auto parts = split(s, ':');
    if (parts.size() != count) return std::string(expected);
    std::vector<double> values;
    for (std::string_view p : parts) {
        auto v = foreshock::parse_double(p);
        if (!v) return std::string(p) + ": invalid float literal";
        values.push_back(*v);
    }
    return values;
}

struct Resonator {
    Injected mode;
    double x0 = 0.0;
    double x1 = 0.0;
    std::optional<double> last_t;

    double step(double t, Rng& rng) {
        if (!last_t) {
            last_t = t;
            return 0.0;
        }
        double dt = t - *last_t;
        last_t = t;
        const Injected& m = mode;
        double w = 2.0 * std::numbers::pi * m.hz;
        double r = std::exp(-m.damping * w * dt);
        double th = w * std::sqrt(1.0 - m.damping * m.damping) * dt;
        double a1 = 2.0 * r * std::cos(th);
        double a2 = -r * r;
        double one_minus = 1.0 - a2;
        double var = (1.0 - a2) / ((1.0 + a2) * (one_minus * one_minus - a1 * a1));
        double drive = std::isfinite(var) && var > 0.0
                           ? m.amplitude_hz * std::sqrt(2.0) / std::sqrt(var)
                           : 0.0;
        bool active = t >= m.from && t <= m.to;
        double x = a1 * x0 + a2 * x1 + (active ? drive * rng.gauss() : 0.0);
        x1 = x0;
        x0 = x;
        return x;
    }
};

}

Parsed<Series> Series::from_csv(std::string_view text) {
    std::vector<std::pair<double, std::optional<double>>> rows;
    std::size_t i = 0;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        std::string_view raw =
            text.substr(pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos);
        pos = nl == std::string_view::npos ? text.size() : nl + 1;
        std::string_view line = foreshock::trim(raw);
        std::size_t n = i++;
        std::string where = "line " + std::to_string(n + 1);
        if (line.empty() || (n == 0 && !(line.front() >= '0' && line.front() <= '9'))) continue;
        std::size_t comma = line.find(',');
        if (comma == std::string_view::npos) return where + ": expected unix_seconds,hz";
        auto t = foreshock::parse_double(foreshock::trim(line.substr(0, comma)));
        if (!t) return where + ": invalid float literal";
        std::string_view f = foreshock::trim(line.substr(comma + 1));
        std::optional<double> value;
        if (!f.empty()) {
            value = foreshock::parse_double(f);
            if (!value) return where + ": invalid float literal";
        }
        rows.emplace_back(*t, value);
    }
    if (rows.size() < 2) return std::string("need at least two samples");
    double t0 = rows[0].first;
    double step = rows[1].first - t0;
    if (std::isnan(step) || step <= 0.0) return std::string("timestamps must increase");
    std::vector<std::optional<double>> hz;
    hz.reserve(rows.size());
    for (std::size_t k = 0; k < rows.size(); ++k) {
        double t = rows[k].first;
        if (std::fabs(t - (t0 + static_cast<double>(k) * step)) > 1e-6) {
            return "samples must be evenly spaced: gap at " + foreshock::display_number(t);
        }
        hz.push_back(rows[k].second);
    }
    auto filled = fill(hz);
    if (!filled) return std::string("no frequency values");
    return Series{t0, step, std::move(*filled)};
}

double Series::end() const { return t0 + static_cast<double>(hz.size() - 1) * step; }

double Series::at(double t) const {
    double x = std::clamp((t - t0) / step, 0.0, static_cast<double>(hz.size() - 1));
    std::size_t i = std::min(static_cast<std::size_t>(std::floor(x)), hz.size() - 2);
    double a = x - static_cast<double>(i);
    auto get = [this](std::ptrdiff_t k) {
        return hz[static_cast<std::size_t>(
            std::clamp(k, std::ptrdiff_t{0}, static_cast<std::ptrdiff_t>(hz.size()) - 1))];
    };
    auto si = static_cast<std::ptrdiff_t>(i);
    double p0 = get(si - 1);
    double p1 = get(si);
    double p2 = get(si + 1);
    double p3 = get(si + 2);
    return p1 + 0.5 * a *
                    (p2 - p0 +
                     a * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3 + a * (3.0 * (p1 - p2) + p3 - p0)));
}

Parsed<Injected> Injected::parse(std::string_view s) {
    auto n = numbers(s, 5, "expected HZ:DAMPING:AMPLITUDE_MHZ:FROM_UNIX:TO_UNIX");
    if (auto* e = std::get_if<std::string>(&n)) return *e;
    const auto& v = std::get<std::vector<double>>(n);
    Injected m{v[0], v[1], v[2] / 1000.0, v[3], v[4]};
    if (!(m.hz > 0.0 && m.hz < 5.0))
        return std::string("mode frequency must be between 0 and 5 Hz");
    if (!(m.damping >= 0.0 && m.damping < 1.0)) {
        return std::string("damping must be at least 0 and below 1");
    }
    if (std::isnan(m.amplitude_hz) || m.amplitude_hz < 0.0 || std::isnan(m.to) || m.to <= m.from) {
        return std::string("amplitude must be non-negative and TO after FROM");
    }
    return m;
}

Parsed<Ramp> Ramp::parse(std::string_view s) {
    auto n = numbers(s, 3, "expected VOLTS:FROM_UNIX:TO_UNIX");
    if (auto* e = std::get_if<std::string>(&n)) return *e;
    const auto& v = std::get<std::vector<double>>(n);
    Ramp r{v[0], v[1], v[2]};
    if (!(r.to_v > 0.0 && r.to_v < 1000.0)) {
        return std::string("voltage must be between 0 and 1000 V");
    }
    if (std::isnan(r.to) || r.to <= r.from) return std::string("TO must be after FROM");
    return r;
}

double Ramp::level(double base, double t) const {
    double f = std::clamp((t - from) / (to - from), 0.0, 1.0);
    return base + f * (to_v - base);
}

Rng::Rng(std::uint64_t seed) : state_(seed ^ 0x9e3779b97f4a7c15ULL) {}

double Rng::uniform() {
    state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
    return (static_cast<double>(state_ >> 11) + 0.5) / static_cast<double>(1ULL << 53);
}

double Rng::gauss() {
    double a = uniform();
    double b = uniform();
    return std::sqrt(-2.0 * std::log(a)) * std::cos(2.0 * std::numbers::pi * b);
}

std::vector<Cycle> cycles(const Series& series, const Settings& s) {
    Rng rng(s.seed);
    std::vector<Resonator> res;
    res.reserve(s.modes.size());
    for (const Injected& mode : s.modes) res.push_back(Resonator{mode, 0.0, 0.0, std::nullopt});
    double end = series.end();
    double t = series.t0;
    std::vector<Cycle> out;
    out.reserve(static_cast<std::size_t>((end - t) * 50.0) + 1);
    double extra = 0.0;
    while (t < end) {
        double f = series.at(t) + extra;
        double mid = series.at(t + 0.5 / f) + extra;
        double period = 1.0 / mid;
        if (t + period > end) break;
        t += period;
        extra = -0.0;
        for (Resonator& r : res) extra += r.step(t, rng);
        Cycle c;
        c.t_us = static_cast<std::int64_t>(std::round(t * 1e6));
        c.hz = 1.0 / period + s.noise_hz * rng.gauss();
        double base = s.ramp ? s.ramp->level(s.vrms, t) : s.vrms;
        c.vrms = static_cast<float>(base + s.vrms_noise * rng.gauss());
        c.q = 0;
        out.push_back(c);
    }
    std::vector<Cycle> kept;
    kept.reserve(out.size());
    for (const Cycle& c : out) {
        if (kept.empty() || c.t_us > kept.back().t_us) kept.push_back(c);
    }
    return kept;
}

std::vector<Cycle> per_second(std::span<const Cycle> cycles) {
    std::vector<Cycle> out;
    double sum_hz = 0.0;
    double sum_v = 0.0;
    std::size_t count = 0;
    std::optional<std::int64_t> current;
    auto flush = [&](std::int64_t second) {
        if (count > 0) {
            out.push_back(Cycle{second * 1'000'000, sum_hz / static_cast<double>(count),
                                static_cast<float>(sum_v / static_cast<double>(count)), AVERAGED});
        }
    };
    for (const Cycle& c : cycles) {
        std::int64_t second = div_euclid(c.t_us, 1'000'000);
        if (current != second) {
            if (current) flush(*current);
            current = second;
            sum_hz = 0.0;
            sum_v = 0.0;
            count = 0;
        }
        sum_hz += c.hz;
        sum_v += static_cast<double>(c.vrms);
        ++count;
    }
    if (current) flush(*current);
    return out;
}

bool triggers(const Cycle& c) {
    return std::fabs(c.hz - NOMINAL_HZ) >= TRIGGER_HZ ||
           !(c.vrms >= TRIGGER_VRMS_LOW && c.vrms <= TRIGGER_VRMS_HIGH);
}

std::vector<Cycle> summary(std::span<const Cycle> cycles, std::int64_t before_s,
                           std::int64_t after_s) {
    auto second = [](const Cycle& c) { return div_euclid(c.t_us, 1'000'000); };
    std::vector<std::pair<std::int64_t, std::int64_t>> full;
    for (const Cycle& c : cycles) {
        if (!triggers(c)) continue;
        std::int64_t from = second(c) - before_s;
        std::int64_t to = second(c) + after_s;
        if (!full.empty() && from <= full.back().second + 1) {
            full.back().second = std::max(full.back().second, to);
        } else {
            full.emplace_back(from, to);
        }
    }
    auto detailed = [&full](std::int64_t s) {
        auto it = std::partition_point(full.begin(), full.end(),
                                       [s](const auto& r) { return r.second < s; });
        return it != full.end() && it->first <= s;
    };
    std::vector<Cycle> out;
    std::size_t i = 0;
    while (i < cycles.size()) {
        std::int64_t s = second(cycles[i]);
        std::size_t j = i;
        while (j < cycles.size() && second(cycles[j]) == s) ++j;
        auto group = cycles.subspan(i, j - i);
        if (detailed(s)) {
            out.insert(out.end(), group.begin(), group.end());
        } else {
            for (Cycle c : per_second(group)) {
                c.t_us += 500'000;
                out.push_back(c);
            }
        }
        i = j;
    }
    return out;
}

std::vector<Batch> batches(std::span<const Cycle> cycles, std::int64_t batch_s) {
    std::vector<Batch> out;
    std::optional<std::int64_t> current;
    for (const Cycle& c : cycles) {
        std::int64_t slot = div_euclid(c.t_us, 1'000'000 * std::max<std::int64_t>(batch_s, 1));
        bool full = !out.empty() && out.back().t_us.size() >= MAX_BATCH;
        if (current != slot || full) {
            current = slot;
            Batch b;
            b.seq = static_cast<std::uint32_t>(out.size());
            out.push_back(std::move(b));
        }
        Batch& b = out.back();
        b.t_us.push_back(c.t_us);
        b.hz.push_back(c.hz);
        b.vrms.push_back(c.vrms);
        b.q.push_back(c.q);
    }
    return out;
}

std::string to_json(const Batch& b) {
    std::string out;
    out.reserve(b.t_us.size() * 40 + 64);
    out += "{\"seq\":";
    out += std::to_string(b.seq);
    out += ",\"t_us\":[";
    for (std::size_t i = 0; i < b.t_us.size(); ++i) {
        if (i > 0) out.push_back(',');
        out += std::to_string(b.t_us[i]);
    }
    out += "],\"hz\":[";
    for (std::size_t i = 0; i < b.hz.size(); ++i) {
        if (i > 0) out.push_back(',');
        foreshock::append_json(out, b.hz[i]);
    }
    out += "],\"vrms\":[";
    for (std::size_t i = 0; i < b.vrms.size(); ++i) {
        if (i > 0) out.push_back(',');
        foreshock::append_json(out, b.vrms[i]);
    }
    out += "],\"q\":[";
    for (std::size_t i = 0; i < b.q.size(); ++i) {
        if (i > 0) out.push_back(',');
        out += std::to_string(b.q[i]);
    }
    out += "]}";
    return out;
}

bool valid_sensor(std::string_view id) {
    return !id.empty() && id.size() <= 32 && std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
}

}
