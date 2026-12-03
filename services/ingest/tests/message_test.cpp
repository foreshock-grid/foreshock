#include "message.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <numeric>

namespace {

using namespace ingest;

constexpr std::string_view GOOD =
    R"({"seq":7,"t_us":[100,20100],"hz":[50.0,49.99],"vrms":[230.0,230.1],"q":[0,1]})";

Invalid kind(Invalid::Kind k, std::int64_t v = 0) { return Invalid{k, v, {}}; }

template <typename T>
std::optional<Invalid> error_of(const Checked<T>& c) {
    if (const auto* e = std::get_if<Invalid>(&c)) return *e;
    return std::nullopt;
}

TEST(Message, Topics) {
    EXPECT_EQ(std::get<Topic>(parse_topic("foreshock/v1/fs-001/cycles")),
              (Topic{TopicKind::Cycles, "fs-001"}));
    EXPECT_EQ(std::get<Topic>(parse_topic("foreshock/v1/fs-001/status")),
              (Topic{TopicKind::Status, "fs-001"}));
    for (const char* bad :
         {"foreshock/v2/fs-001/cycles", "foreshock/v1/FS-001/cycles", "foreshock/v1/-x/cycles",
          "foreshock/v1//cycles", "foreshock/v1/fs-001/other", "foreshock/v1/fs-001/cycles/x",
          "foreshock/v1/fs-001"}) {
        EXPECT_EQ(error_of(parse_topic(bad)), kind(Invalid::Kind::Topic)) << bad;
    }
}

TEST(Message, ValidBatchParses) {
    auto c = std::get<Cycles>(Cycles::parse(GOOD));
    EXPECT_EQ(c.seq, 7U);
    EXPECT_EQ(c.size(), 2U);
    EXPECT_EQ(c.q, (std::vector<std::uint8_t>{0, 1}));
    EXPECT_EQ(c.vrms[1], 230.1F);
}

TEST(Message, InvalidBatchesAreRejected) {
    EXPECT_EQ(error_of(Cycles::parse(R"({"seq":1,"t_us":[],"hz":[],"vrms":[],"q":[]})")),
              kind(Invalid::Kind::Empty));
    EXPECT_EQ(
        error_of(Cycles::parse(R"({"seq":1,"t_us":[1,2],"hz":[50],"vrms":[230,230],"q":[0,0]})")),
        kind(Invalid::Kind::LengthMismatch));
    EXPECT_EQ(error_of(Cycles::parse(
                  R"({"seq":1,"t_us":[5,5],"hz":[50,50],"vrms":[230,230],"q":[0,0]})")),
              kind(Invalid::Kind::TimeNotIncreasing, 1));
    for (const char* json :
         {R"({"seq":1,"t_us":[1],"hz":[50],"vrms":[230],"q":[0],"x":1})",
          R"({"seq":1,"t_us":[1],"hz":[50],"vrms":[230],"q":[300]})",
          R"({"seq":1,"t_us":[1],"hz":[50],"vrms":[230]})",
          R"({"seq":-1,"t_us":[1],"hz":[50],"vrms":[230],"q":[0]})",
          R"({"seq":1,"t_us":[1.5],"hz":[50],"vrms":[230],"q":[0]})",
          R"({"seq":1,"seq":2,"t_us":[1],"hz":[50],"vrms":[230],"q":[0]})",
          R"({"seq":1,"t_us":[1],"hz":["50"],"vrms":[230],"q":[0]})", R"([1,2])", R"({"seq":)"}) {
        auto e = error_of(Cycles::parse(json));
        if (!e) {
            ADD_FAILURE() << "accepted " << json;
            continue;
        }
        EXPECT_EQ(e->kind, Invalid::Kind::Json) << json;
    }
}

TEST(Message, OversizedBatchIsRejected) {
    std::size_t n = MAX_CYCLES + 1;
    Cycles c;
    c.t_us.resize(n);
    std::iota(c.t_us.begin(), c.t_us.end(), 0);
    c.hz.assign(n, 50.0);
    c.vrms.assign(n, 230.0F);
    c.q.assign(n, 0);
    EXPECT_EQ(c.validate(), kind(Invalid::Kind::TooLong, static_cast<std::int64_t>(n)));
}

TEST(Message, NonFiniteValuesAreRejected) {
    Cycles c{0, {1, 2}, {50.0, std::numeric_limits<double>::quiet_NaN()}, {230.0F, 230.0F}, {0, 0}};
    EXPECT_EQ(c.validate(), kind(Invalid::Kind::NotFinite, 1));
    EXPECT_EQ(error_of(Cycles::parse(R"({"seq":1,"t_us":[1],"hz":[50],"vrms":[1e300],"q":[0]})")),
              kind(Invalid::Kind::NotFinite, 0));
}

TEST(Message, BatchesAheadOfTheClockAreRejected) {
    Cycles c{0, {1'000'000, 61'000'000}, {50.0, 50.0}, {230.0F, 230.0F}, {0, 0}};
    EXPECT_EQ(c.check_clock(1'000'000), std::nullopt);
    EXPECT_EQ(c.check_clock(0), kind(Invalid::Kind::Ahead, 61'000'000));
    EXPECT_EQ(c.check_clock(std::numeric_limits<std::int64_t>::max()), std::nullopt);
    auto ahead = c.check_clock(0);
    if (ahead) {
        EXPECT_EQ(ahead->message(),
                  "last t_us is 61.0 s ahead of this box's clock, more than 60 s");
    } else {
        ADD_FAILURE() << "batch ahead of the clock accepted";
    }
}

TEST(Message, StatusPositionIsChecked) {
    auto s = std::get<Status>(Status::parse(R"({"fw":"0.1.0","lat":38.7,"lon":-9.1})"));
    EXPECT_EQ(s.lat, 38.7);
    EXPECT_FALSE(error_of(Status::parse(R"({"fw":"0.1.0"})")));
    EXPECT_FALSE(error_of(Status::parse(R"({"fw":"0.1.0","lat":null,"extra":1})")));
    EXPECT_EQ(error_of(Status::parse(R"({"fw":"0.1.0","lat":91,"lon":0})")),
              kind(Invalid::Kind::Position));
    auto missing_fw = error_of(Status::parse(R"({"lat":1})"));
    EXPECT_TRUE(missing_fw && missing_fw->kind == Invalid::Kind::Json);
}

TEST(Message, SequenceGapsCountLostBatches) {
    SeqTracker t;
    EXPECT_EQ(t.lost_before(10), 0U);
    EXPECT_EQ(t.lost_before(11), 0U);
    EXPECT_EQ(t.lost_before(14), 2U);
    EXPECT_EQ(t.lost_before(0), 0U);
    EXPECT_EQ(t.lost_before(1), 0U);
    SeqTracker w;
    w.lost_before(std::numeric_limits<std::uint32_t>::max());
    EXPECT_EQ(w.lost_before(0), 0U);
    EXPECT_EQ(w.lost_before(0), 0U);
    EXPECT_EQ(w.lost_before(3), 2U);
}

}
