#include "num.hpp"

#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>

namespace engine {
namespace {

template <typename T>
T saturate(double x) {
    if (std::isnan(x)) return 0;
    constexpr double lo = static_cast<double>(std::numeric_limits<T>::min());
    constexpr double hi = static_cast<double>(std::numeric_limits<T>::max());
    if (x <= lo) return std::numeric_limits<T>::min();
    if (x >= hi) return std::numeric_limits<T>::max();
    return static_cast<T>(x);
}

}

int total_cmp(double a, double b) {
    auto key = [](double v) {
        auto i = std::bit_cast<std::int64_t>(v);
        return i ^ static_cast<std::int64_t>(static_cast<std::uint64_t>(i >> 63) >> 1);
    };
    std::int64_t x = key(a);
    std::int64_t y = key(b);
    return x < y ? -1 : (x > y ? 1 : 0);
}

int total_cmp(float a, float b) {
    auto key = [](float v) {
        auto i = std::bit_cast<std::int32_t>(v);
        return i ^ static_cast<std::int32_t>(static_cast<std::uint32_t>(i >> 31) >> 1);
    };
    std::int32_t x = key(a);
    std::int32_t y = key(b);
    return x < y ? -1 : (x > y ? 1 : 0);
}

double sum(std::span<const double> x) {
    double s = -0.0;
    for (double v : x) s += v;
    return s;
}

std::int64_t to_i64(double x) { return saturate<std::int64_t>(x); }

std::uint64_t to_usize(double x) { return saturate<std::uint64_t>(x); }

std::uint32_t to_u32(double x) { return saturate<std::uint32_t>(x); }

std::int64_t div_euclid(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if (a % b < 0) return b > 0 ? q - 1 : q + 1;
    return q;
}

std::int64_t rem_euclid(std::int64_t a, std::int64_t b) {
    std::int64_t r = a % b;
    return r < 0 ? r + std::abs(b) : r;
}

std::int64_t wrapping_add(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) + static_cast<std::uint64_t>(b));
}

std::int64_t wrapping_sub(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) - static_cast<std::uint64_t>(b));
}

std::string fixed(double x, int precision, int width, bool plus) {
    std::string text;
    if (std::isnan(x)) {
        text = "NaN";
    } else if (std::isinf(x)) {
        text = x < 0 ? "-inf" : (plus ? "+inf" : "inf");
    } else {
        int n = std::snprintf(nullptr, 0, plus ? "%+.*f" : "%.*f", precision, x);
        text.resize(static_cast<std::size_t>(n) + 1);
        std::snprintf(text.data(), text.size(), plus ? "%+.*f" : "%.*f", precision, x);
        text.resize(static_cast<std::size_t>(n));
    }
    if (static_cast<int>(text.size()) < width) {
        text.insert(0, static_cast<std::size_t>(width) - text.size(), ' ');
    }
    return text;
}

}
