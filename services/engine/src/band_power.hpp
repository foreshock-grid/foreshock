#pragma once

#include <span>
#include <utility>
#include <vector>

#include "model.hpp"

namespace engine {

std::vector<double> detrend_hann(std::span<const double> x);
double power_at(std::span<const double> x, double f, double rate_hz);

class BandPower : public Model {
  public:
    std::pair<double, double> range{0.05, 0.5};
    std::pair<double, double> band{0.15, 0.25};
    double fit_rate_hz = 5.0;

    std::string_view name() const override;
    Assessment assess(const Window& w) const override;
};

}
