#include "follow.hpp"

#include <algorithm>
#include <cstdlib>

#include "num.hpp"

namespace engine {

void Buffer::extend(const std::vector<Sample>& fresh) {
    std::optional<std::int64_t> last = last_us();
    for (const Sample& s : fresh) {
        if (!last || s.t_us > *last) samples_.push_back(s);
    }
}

void Buffer::trim(std::int64_t keep_from_us) {
    auto it =
        std::partition_point(samples_.begin(), samples_.end(),
                             [keep_from_us](const Sample& s) { return s.t_us < keep_from_us; });
    samples_.erase(samples_.begin(), it);
}

std::optional<std::int64_t> Buffer::last_us() const {
    if (samples_.empty()) return std::nullopt;
    return samples_.back().t_us;
}

std::int64_t window_end(std::int64_t last_us) { return last_us - rem_euclid(last_us, 1'000'000); }

std::vector<Scored> confirm(std::span<const Scored* const> latest,
                            std::span<const std::string> round, std::int64_t within_us) {
    std::vector<Scored> out;
    for (const Scored* s : latest) {
        if (std::find(round.begin(), round.end(), s->source) == round.end()) continue;
        const Assessment& own = s->assessment;
        const Scored* other = nullptr;
        for (const Scored* o : latest) {
            if (o->source == s->source || std::abs(o->end_us - s->end_us) > within_us) continue;
            if (other == nullptr || total_cmp(other->assessment.score, o->assessment.score) <= 0) {
                other = o;
            }
        }
        float score = own.score;
        std::string reason;
        if (other == nullptr) {
            reason = "no other sensor scored in the last minute, not confirmed: " + own.reason;
        } else if (other->assessment.score >= own.score) {
            reason = "confirmed by " + other->source + " (" + fixed(other->assessment.score, 0) +
                     "): " + own.reason;
        } else {
            score = other->assessment.score;
            reason = "held to " + fixed(other->assessment.score, 0) + " by " + other->source +
                     ", the highest other sensor; own score " + fixed(own.score, 0) + ": " +
                     own.reason;
        }
        out.push_back(
            Scored{s->source, s->end_us, Assessment{score, std::move(reason), own.modes}});
    }
    return out;
}

}
