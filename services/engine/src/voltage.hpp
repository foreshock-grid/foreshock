#pragma once

#include <optional>
#include <span>

#include "model.hpp"

namespace engine {

class Voltage : public Model {
  public:
    double nominal_v = 230.0;
    double limit = 0.10;
    double block_s = 60.0;

    std::optional<double> worst_block(std::span<const double> vrms, double rate_hz) const;
    std::string_view name() const override;
    Assessment assess(const Window& w) const override;
};

}
