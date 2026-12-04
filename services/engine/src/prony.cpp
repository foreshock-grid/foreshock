#include "prony.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "band_power.hpp"
#include "foreshock/number.hpp"
#include "num.hpp"

namespace engine {
namespace {

Complex add(Complex a, Complex b) { return {a.re + b.re, a.im + b.im}; }

Complex sub(Complex a, Complex b) { return {a.re - b.re, a.im - b.im}; }

Complex mul(Complex a, Complex b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }

Complex div(Complex a, Complex b) {
    double d = b.re * b.re + b.im * b.im;
    return {(a.re * b.re + a.im * b.im) / d, (a.im * b.re - a.re * b.im) / d};
}

double abs(Complex a) { return std::hypot(a.re, a.im); }

std::vector<double> detrend(std::span<const double> x) {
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
        out.push_back(x[i] - mean_x - slope * (static_cast<double>(i) - mean_t));
    }
    return out;
}

}

std::vector<double> decimate(std::span<const double> x, std::size_t factor) {
    if (factor <= 1) return {x.begin(), x.end()};
    std::vector<double> out;
    out.reserve(x.size() / factor);
    for (std::size_t start = 0; start + factor <= x.size(); start += factor) {
        out.push_back(sum(x.subspan(start, factor)) / static_cast<double>(factor));
    }
    return out;
}

std::optional<std::vector<double>> ar_fit(std::span<const double> y, std::size_t p) {
    if (p == 0 || y.size() <= 2 * p) return std::nullopt;
    const std::size_t stride = p + 1;
    std::vector<double> a(p * stride, 0.0);
    auto at = [&a, stride](std::size_t i, std::size_t j) -> double& { return a[i * stride + j]; };
    for (std::size_t n = p; n < y.size(); ++n) {
        for (std::size_t i = 0; i < p; ++i) {
            double yi = y[n - 1 - i];
            for (std::size_t j = 0; j < p; ++j) at(i, j) += yi * y[n - 1 - j];
            at(i, p) += yi * y[n];
        }
    }
    std::vector<double> pivot(stride);
    for (std::size_t col = 0; col < p; ++col) {
        std::size_t piv = col;
        for (std::size_t r = col + 1; r < p; ++r) {
            if (total_cmp(std::fabs(at(r, col)), std::fabs(at(piv, col))) >= 0) piv = r;
        }
        if (std::fabs(at(piv, col)) < 1e-300) return std::nullopt;
        if (piv != col) {
            std::swap_ranges(a.begin() + static_cast<std::ptrdiff_t>(col * stride),
                             a.begin() + static_cast<std::ptrdiff_t>((col + 1) * stride),
                             a.begin() + static_cast<std::ptrdiff_t>(piv * stride));
        }
        std::copy_n(a.begin() + static_cast<std::ptrdiff_t>(col * stride), stride, pivot.begin());
        for (std::size_t r = 0; r < p; ++r) {
            if (r == col) continue;
            double k = at(r, col) / pivot[col];
            for (std::size_t c = col; c < stride; ++c) at(r, c) -= k * pivot[c];
        }
    }
    std::vector<double> out;
    out.reserve(p);
    for (std::size_t i = 0; i < p; ++i) out.push_back(at(i, p) / at(i, i));
    return out;
}

std::vector<Complex> roots(std::span<const double> coef) {
    const double pi = std::numbers::pi;
    std::size_t n = coef.size() - 1;
    double largest = 0.0;
    for (double c : coef.subspan(1)) largest = std::fmax(largest, std::fabs(c));
    double radius = 1.0 + largest;
    std::vector<Complex> z;
    z.reserve(n);
    for (std::size_t k = 0; k < n; ++k) {
        double th = 2.0 * pi * static_cast<double>(k) / static_cast<double>(n) + 0.4;
        z.push_back({0.9 * radius * std::cos(th), 0.9 * radius * std::sin(th)});
    }
    auto eval = [coef](Complex x) {
        Complex acc{0.0, 0.0};
        for (double c : coef) acc = add(mul(acc, x), Complex{c, 0.0});
        return acc;
    };
    for (int iter = 0; iter < 500; ++iter) {
        double moved = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            Complex den{1.0, 0.0};
            for (std::size_t j = 0; j < n; ++j) {
                if (i != j) den = mul(den, sub(z[i], z[j]));
            }
            Complex step = div(eval(z[i]), den);
            z[i] = sub(z[i], step);
            moved = std::fmax(moved, abs(step));
        }
        if (moved < 1e-13) break;
    }
    return z;
}

std::vector<Mode> modes(std::span<const double> y_in, double rate_hz, std::size_t order,
                        std::pair<double, double> band) {
    const double pi = std::numbers::pi;
    std::vector<double> y = detrend(y_in);
    auto a = ar_fit(y, order);
    if (!a) return {};
    std::vector<double> coef{1.0};
    coef.reserve(a->size() + 1);
    for (double v : *a) coef.push_back(-v);
    std::vector<double> tapered = detrend_hann(y);
    double gain = static_cast<double>(tapered.size()) / 2.0 / 2.0;
    std::vector<Mode> out;
    for (Complex z : roots(coef)) {
        if (!(z.im > 0.0 && abs(z) > 0.0)) continue;
        double re = std::log(abs(z)) * rate_hz;
        double im = std::atan2(z.im, z.re) * rate_hz;
        double hz = im / (2.0 * pi);
        if (!(band.first <= hz && hz <= band.second)) continue;
        double damping = -re / std::hypot(re, im);
        double amplitude = std::sqrt(power_at(tapered, hz, rate_hz)) / gain;
        out.push_back({hz, damping, amplitude});
    }
    std::stable_sort(out.begin(), out.end(), [](const Mode& m, const Mode& n) {
        return total_cmp(n.amplitude, m.amplitude) < 0;
    });
    return out;
}

double band_kurtosis(std::span<const double> y_in, double hz, double rate_hz, double half_width_hz,
                     double on_fraction) {
    const double pi = std::numbers::pi;
    std::vector<double> y = detrend(y_in);
    auto len = std::max<std::size_t>(to_usize(std::round(rate_hz / half_width_hz)), 1);
    if (y.size() < 2 * len) return std::nan("");
    double w = 2.0 * pi * hz / rate_hz;
    std::vector<double> re(y.size() + 1, 0.0);
    std::vector<double> im(y.size() + 1, 0.0);
    for (std::size_t n = 0; n < y.size(); ++n) {
        double ph = w * static_cast<double>(n);
        re[n + 1] = re[n] + y[n] * std::cos(ph);
        im[n + 1] = im[n] - y[n] * std::sin(ph);
    }
    std::vector<double> b;
    std::vector<double> e;
    b.reserve(y.size() - len + 1);
    e.reserve(y.size() - len + 1);
    double l = static_cast<double>(len);
    for (std::size_t n = 0; n + len <= y.size(); ++n) {
        double a_re = (re[n + len] - re[n]) / l;
        double a_im = (im[n + len] - im[n]) / l;
        double ph = w * (static_cast<double>(n) + (l - 1.0) / 2.0);
        b.push_back(2.0 * (a_re * std::cos(ph) - a_im * std::sin(ph)));
        e.push_back(std::hypot(a_re, a_im));
    }
    double floor = on_fraction * *std::max_element(e.begin(), e.end());
    double m2 = 0.0;
    double m4 = 0.0;
    std::size_t on = 0;
    for (std::size_t n = 0; n < b.size(); ++n) {
        if (e[n] <= floor) continue;
        double d = b[n] * b[n];
        m2 += d;
        m4 += d * d;
        ++on;
    }
    if (on < 2 * len) return std::nan("");
    if (!(m2 > 0.0)) return std::nan("");
    return static_cast<double>(on) * m4 / (m2 * m2);
}

std::size_t Prony::order(double rate_hz) const {
    return std::max<std::size_t>(to_usize(std::round(order_per_hz * rate_hz)), 4);
}

std::string_view Prony::name() const { return "prony"; }

Assessment Prony::assess(const Window& w) const {
    std::size_t factor = std::max<std::size_t>(to_usize(std::floor(w.rate_hz / fit_rate_hz)), 1);
    double rate = w.rate_hz / static_cast<double>(factor);
    std::pair<double, double> b{band.first, std::fmin(band.second, 0.45 * rate)};
    std::vector<double> y = decimate(w.hz, factor);
    std::vector<Mode> found;
    for (const Mode& m : modes(y, rate, order(rate), b)) {
        if (m.damping <= max_damping) found.push_back(m);
    }
    if (found.empty()) {
        std::string reason = "no oscillation mode below " + fixed(100.0 * max_damping, 0) +
                             " % damping in " + foreshock::display_number(b.first) + "–" +
                             foreshock::display_number(b.second) + " Hz";
        return Assessment{0.0F, std::move(reason), std::move(found)};
    }
    Mode top = found.front();
    double score = std::clamp(100.0 * (1.0 - top.damping / alert_damping), 0.0, 100.0);
    std::string reason = "strongest mode " + fixed(top.hz, 3) + " Hz with " +
                         fixed(100.0 * top.damping, 1) + " % damping (alert below " +
                         fixed(100.0 * alert_damping, 0) + " %), amplitude " +
                         fixed(1000.0 * top.amplitude, 1) + " mHz";
    double k = band_kurtosis(y, top.hz, rate, kurtosis_half_width_hz, kurtosis_on_fraction);
    if (k < forced_kurtosis) {
        reason +=
            ", looks forced (kurtosis " + fixed(k, 2) + " while present, a steady sine gives 1.5)";
    }
    return Assessment{static_cast<float>(score), std::move(reason), std::move(found)};
}

}
