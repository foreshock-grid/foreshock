#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "model.hpp"
#include "window.hpp"

namespace engine {

class Buffer {
  public:
    void extend(const std::vector<Sample>& fresh);
    void trim(std::int64_t keep_from_us);
    std::optional<std::int64_t> last_us() const;
    std::span<const Sample> samples() const { return samples_; }

  private:
    std::vector<Sample> samples_;
};

std::int64_t window_end(std::int64_t last_us);

struct Scored {
    std::string source;
    std::int64_t end_us = 0;
    Assessment assessment;
};

std::vector<Scored> confirm(std::span<const Scored* const> latest,
                            std::span<const std::string> round, std::int64_t within_us);

}
