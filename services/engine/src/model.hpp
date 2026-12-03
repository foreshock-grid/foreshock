#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "window.hpp"

namespace engine {

struct Mode {
    double hz = 0.0;
    double damping = 0.0;
    double amplitude = 0.0;
    bool operator==(const Mode&) const = default;
};

struct Assessment {
    float score = 0.0F;
    std::string reason;
    std::vector<Mode> modes;
    bool operator==(const Assessment&) const = default;
};

class Model {
  public:
    Model() = default;
    Model(const Model&) = default;
    Model(Model&&) = default;
    Model& operator=(const Model&) = default;
    Model& operator=(Model&&) = default;
    virtual ~Model() = default;
    virtual std::string_view name() const = 0;
    virtual Assessment assess(const Window& w) const = 0;
};

}
