#pragma once

#include "band_power.hpp"
#include "model.hpp"
#include "prony.hpp"
#include "voltage.hpp"

namespace engine {

class Risk : public Model {
  public:
    Prony damping;
    BandPower band;
    Voltage voltage;
    float damping_weight = 0.7F;

    Assessment combine(Assessment damping_part, const Assessment& band_part) const;
    Assessment with_voltage(Assessment oscillation, const Assessment& voltage_part) const;
    std::string_view name() const override;
    Assessment assess(const Window& w) const override;
};

}
