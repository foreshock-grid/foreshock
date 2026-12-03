#include "foreshock/number.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <string_view>
#include <system_error>

namespace foreshock {
namespace {

struct Decimal {
    std::array<char, 24> digits{};
    int length = 0;
    int point = 0;
    bool negative = false;
};

template <typename T>
Decimal decompose(T x) {
    Decimal d;
    d.negative = std::signbit(x);
    std::array<char, 48> buffer{};
    auto [end, ec] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), std::fabs(x),
                                   std::chars_format::scientific);
    if (ec != std::errc{}) return d;
    std::string_view text(buffer.data(), static_cast<std::size_t>(end - buffer.data()));
    std::size_t e = text.find('e');
    for (std::size_t i = 0; i < e; ++i) {
        if (text[i] != '.' && d.length < static_cast<int>(d.digits.size())) {
            d.digits.at(static_cast<std::size_t>(d.length++)) = text[i];
        }
    }
    int exponent = 0;
    std::string_view exp_text = text.substr(e + 1);
    if (!exp_text.empty() && exp_text.front() == '+') exp_text.remove_prefix(1);
    std::from_chars(exp_text.data(), exp_text.data() + exp_text.size(), exponent);
    while (d.length > 1 && d.digits.at(static_cast<std::size_t>(d.length - 1)) == '0') --d.length;
    d.point = exponent + 1;
    return d;
}

void put_digits(std::string& out, const Decimal& d, int from, int to) {
    for (int i = from; i < to; ++i) out.push_back(d.digits.at(static_cast<std::size_t>(i)));
}

void append_exponent(std::string& out, int exponent) {
    out.push_back('e');
    out.push_back(exponent < 0 ? '-' : '+');
    out += std::to_string(std::abs(exponent));
}

template <typename T>
void append_json_impl(std::string& out, T x, int max_point, int min_point) {
    if (!std::isfinite(x)) {
        out += "null";
        return;
    }
    if (x == T{0}) {
        out += std::signbit(x) ? "-0.0" : "0.0";
        return;
    }
    Decimal d = decompose(x);
    if (d.negative) out.push_back('-');
    if (d.point >= d.length && d.point <= max_point) {
        put_digits(out, d, 0, d.length);
        out.append(static_cast<std::size_t>(d.point - d.length), '0');
        out += ".0";
    } else if (d.point > 0 && d.point <= max_point) {
        put_digits(out, d, 0, d.point);
        out.push_back('.');
        put_digits(out, d, d.point, d.length);
    } else if (d.point > min_point && d.point <= 0) {
        out += "0.";
        out.append(static_cast<std::size_t>(-d.point), '0');
        put_digits(out, d, 0, d.length);
    } else {
        put_digits(out, d, 0, 1);
        if (d.length > 1) {
            out.push_back('.');
            put_digits(out, d, 1, d.length);
        }
        append_exponent(out, d.point - 1);
    }
}

}

void append_json(std::string& out, double x) { append_json_impl(out, x, 16, -5); }

void append_json(std::string& out, float x) { append_json_impl(out, x, 13, -6); }

void append_display(std::string& out, double x) {
    if (std::isnan(x)) {
        out += "NaN";
        return;
    }
    if (std::isinf(x)) {
        out += x < 0 ? "-inf" : "inf";
        return;
    }
    if (x == 0.0) {
        out += std::signbit(x) ? "-0" : "0";
        return;
    }
    Decimal d = decompose(x);
    if (d.negative) out.push_back('-');
    if (d.point >= d.length) {
        put_digits(out, d, 0, d.length);
        out.append(static_cast<std::size_t>(d.point - d.length), '0');
    } else if (d.point > 0) {
        put_digits(out, d, 0, d.point);
        out.push_back('.');
        put_digits(out, d, d.point, d.length);
    } else {
        out += "0.";
        out.append(static_cast<std::size_t>(-d.point), '0');
        put_digits(out, d, 0, d.length);
    }
}

std::string json_number(double x) {
    std::string s;
    append_json(s, x);
    return s;
}

std::string json_number(float x) {
    std::string s;
    append_json(s, x);
    return s;
}

std::string display_number(double x) {
    std::string s;
    append_display(s, x);
    return s;
}

}
