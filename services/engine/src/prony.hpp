#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "model.hpp"

namespace engine {

struct Complex {
    double re = 0.0;
    double im = 0.0;
};

std::vector<double> decimate(std::span<const double> x, std::size_t factor);
std::optional<std::vector<double>> ar_fit(std::span<const double> y, std::size_t p);
std::vector<Complex> roots(std::span<const double> coef);
std::vector<Mode> modes(std::span<const double> y, double rate_hz, std::size_t order,
                        std::pair<double, double> band);
double band_kurtosis(std::span<const double> y, double hz, double rate_hz, double half_width_hz,
                     double on_fraction);

class Prony : public Model {
  public:
    double order_per_hz = 12.0;
    double fit_rate_hz = 2.0;
    std::pair<double, double> band{0.1, 1.0};
    double alert_damping = 0.05;
    double max_damping = 0.15;
    double kurtosis_half_width_hz = 0.05;
    double kurtosis_on_fraction = 0.3;
    double forced_kurtosis = 1.8;

    std::size_t order(double rate_hz) const;
    std::string_view name() const override;
    Assessment assess(const Window& w) const override;
};

}
