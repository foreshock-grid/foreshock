#include "band_power.hpp"

#include <cmath>
#include <numbers>

#include "foreshock/number.hpp"
#include "num.hpp"
#include "prony.hpp"

namespace engine {

std::vector<double> detrend_hann(std::span<const double> x) {
    const double pi = std::numbers::pi;
    double n = static_cast<double>(x.size());
    double mean_t = (n - 1.0) / 2.0;
    double mean_x = sum(x) / n;
    double sxy = 0.0;
    double sxx = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        double d = static_cast<double>(i) - mean_t;
        sxy += d * (x[i] - mean_x);
        sxx += d * d;
    }
    double slope = sxx > 0.0 ? sxy / sxx : 0.0;
    std::vector<double> out;
    out.reserve(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        double hann = 0.5 - 0.5 * std::cos(2.0 * pi * static_cast<double>(i) / (n - 1.0));
        out.push_back((x[i] - mean_x - slope * (static_cast<double>(i) - mean_t)) * hann);
    }
    return out;
}

double power_at(std::span<const double> x, double f, double rate_hz) {
    double w = 2.0 * std::numbers::pi * f / rate_hz;
    double c = std::cos(w);
    double s = std::sin(w);
    double re = 1.0;
    double im = 0.0;
    double acc_re = 0.0;
    double acc_im = 0.0;
    for (double v : x) {
        acc_re += v * re;
        acc_im -= v * im;
        double next_re = re * c - im * s;
        double next_im = re * s + im * c;
        re = next_re;
        im = next_im;
    }
    return acc_re * acc_re + acc_im * acc_im;
}

std::string_view BandPower::name() const { return "band-power"; }

Assessment BandPower::assess(const Window& w) const {
    std::size_t factor = std::max<std::size_t>(to_usize(std::floor(w.rate_hz / fit_rate_hz)), 1);
    double rate = w.rate_hz / static_cast<double>(factor);
    std::vector<double> x = detrend_hann(decimate(w.hz, factor));
    double span = static_cast<double>(w.window_s);
    std::uint32_t first = to_u32(std::ceil(range.first * span - 1e-9));
    std::uint32_t last = to_u32(std::floor(range.second * span + 1e-9));
    double total = 0.0;
    double inside = 0.0;
    double peak_f = 0.0;
    double peak_p = 0.0;
    for (std::uint64_t k = first; k <= last; ++k) {
        double f = static_cast<double>(k) / span;
        double p = power_at(x, f, rate);
        total += p;
        if (band.first <= f && f <= band.second) inside += p;
        if (p > peak_p) {
            peak_f = f;
            peak_p = p;
        }
    }
    double share = total > 0.0 ? inside / total : 0.0;
    std::string reason =
        fixed(100.0 * share, 0) + " % of " + foreshock::display_number(range.first) + "–" +
        foreshock::display_number(range.second) + " Hz power is in " +
        foreshock::display_number(band.first) + "–" + foreshock::display_number(band.second) +
        " Hz; strongest component " + fixed(peak_f, 3) + " Hz";
    return Assessment{static_cast<float>(100.0 * share), std::move(reason), {}};
}

}
