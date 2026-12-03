#pragma once

#include <cstdint>
#include <cstdlib>
#include <span>
#include <string>

namespace engine {

int total_cmp(double a, double b);
int total_cmp(float a, float b);
double sum(std::span<const double> x);
std::int64_t to_i64(double x);
std::uint64_t to_usize(double x);
std::uint32_t to_u32(double x);
std::int64_t div_euclid(std::int64_t a, std::int64_t b);
std::int64_t rem_euclid(std::int64_t a, std::int64_t b);
std::int64_t wrapping_add(std::int64_t a, std::int64_t b);
std::int64_t wrapping_sub(std::int64_t a, std::int64_t b);
std::string fixed(double x, int precision, int width = 0, bool plus = false);

}
