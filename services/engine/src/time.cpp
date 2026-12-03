#include "time.hpp"

#include <cinttypes>
#include <cstdio>

#include "num.hpp"

namespace engine {

std::string utc(std::int64_t t_us) {
    std::int64_t secs = div_euclid(t_us, 1'000'000);
    std::int64_t days = div_euclid(secs, 86'400);
    std::int64_t rem = rem_euclid(secs, 86'400);
    std::int64_t z = days + 719'468;
    std::int64_t era = div_euclid(z, 146'097);
    std::int64_t doe = z - era * 146'097;
    std::int64_t yoe = (doe - doe / 1460 + doe / 36'524 - doe / 146'096) / 365;
    std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    std::int64_t mp = (5 * doy + 2) / 153;
    std::int64_t d = doy - (153 * mp + 2) / 5 + 1;
    std::int64_t m = mp < 10 ? mp + 3 : mp - 9;
    std::int64_t y = yoe + era * 400 + (m <= 2 ? 1 : 0);
    char buffer[160];
    std::snprintf(buffer, sizeof buffer,
                  "%04" PRId64 "-%02" PRId64 "-%02" PRId64 " %02" PRId64 ":%02" PRId64 ":%02" PRId64
                  "Z",
                  y, m, d, rem / 3600, rem % 3600 / 60, rem % 60);
    return buffer;
}

}
