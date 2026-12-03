#include "window.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "num.hpp"

namespace engine {
namespace {

using Point = std::pair<std::int64_t, double>;

std::int64_t grid_at(std::size_t n, double step, std::int64_t end_us, std::size_t k) {
    return end_us - to_i64(std::round(static_cast<double>(n - 1 - k) * step));
}

std::variant<std::vector<double>, Skip> interpolate(std::span<const Point> points, std::size_t n,
                                                    double step, std::int64_t end_us,
                                                    std::int64_t max_gap_us) {
    std::vector<double> out;
    std::optional<std::size_t> start;
    for (std::size_t k = 0; k < n; ++k) {
        std::int64_t t = grid_at(n, step, end_us, k);
        if (!start) {
            auto it = std::partition_point(points.begin(), points.end(),
                                           [t](const Point& p) { return p.first <= t; });
            start = std::max<std::size_t>(static_cast<std::size_t>(it - points.begin()), 1) - 1;
        }
        std::size_t& j = *start;
        while (j + 1 < points.size() && points[j + 1].first <= t) ++j;
        if (j >= points.size()) return Skip{SkipKind::Uncovered, 0};
        auto [t0, v0] = points[j];
        if (out.capacity() == 0) out.reserve(n);
        if (t0 == t) {
            out.push_back(v0);
            continue;
        }
        if (j + 1 >= points.size()) return Skip{SkipKind::Uncovered, 0};
        auto [t1, v1] = points[j + 1];
        if (t0 > t) return Skip{SkipKind::Uncovered, 0};
        if (t1 - t0 > max_gap_us) return Skip{SkipKind::Gap, t0};
        double a = static_cast<double>(t - t0) / static_cast<double>(t1 - t0);
        out.push_back(v0 + a * (v1 - v0));
    }
    return out;
}

}

std::string Skip::to_string() const {
    if (kind == SkipKind::Uncovered) return "samples do not cover both ends of the window";
    return "gap in the samples after t_us " + std::to_string(after_us);
}

std::size_t Cutter::points() const {
    return static_cast<std::size_t>(to_usize(std::round(static_cast<double>(window_s) * rate_hz)));
}

std::vector<std::int64_t> Cutter::grid(std::int64_t end_us) const {
    std::size_t n = points();
    double step = 1e6 / rate_hz;
    std::vector<std::int64_t> out;
    out.reserve(n);
    for (std::size_t k = 0; k < n; ++k) out.push_back(grid_at(n, step, end_us, k));
    return out;
}

std::variant<Window, Skip> Cutter::cut(std::string_view source, std::span<const Sample> samples,
                                       std::int64_t end_us) const {
    std::vector<Point> hz;
    std::vector<Point> vrms;
    for (const Sample& s : samples) {
        if (s.hz) hz.emplace_back(s.t_us, *s.hz);
    }
    for (const Sample& s : samples) {
        if (s.vrms) vrms.emplace_back(s.t_us, static_cast<double>(*s.vrms));
    }
    std::size_t n = points();
    double step = 1e6 / rate_hz;
    auto h = interpolate(hz, n, step, end_us, max_gap_us);
    if (auto* skip = std::get_if<Skip>(&h)) return *skip;
    Window w{std::string(source),       end_us,      window_s, rate_hz,
             std::move(std::get<0>(h)), std::nullopt};
    auto v = interpolate(vrms, n, step, end_us, max_gap_us);
    if (auto* values = std::get_if<std::vector<double>>(&v)) w.vrms = std::move(*values);
    return w;
}

}
