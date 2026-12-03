#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ingest {

inline constexpr std::size_t MAX_PACKET = 1U << 20;

struct Message {
    std::string topic;
    std::string payload;
    std::uint8_t qos = 0;
    std::uint16_t id = 0;
};

class Subscriber {
  public:
    Subscriber() = default;
    ~Subscriber();
    Subscriber(const Subscriber&) = delete;
    Subscriber& operator=(const Subscriber&) = delete;

    bool connect(const std::string& host, std::uint16_t port, std::string_view client_id,
                 std::uint16_t keepalive_s, bool clean_session);
    bool subscribe(std::span<const std::string> filters, std::uint8_t qos);
    bool poll(std::chrono::milliseconds timeout, std::optional<Message>& message);
    bool ack(const Message& m);
    void disconnect();
    bool is_connected() const { return fd_ >= 0; }
    const std::string& error() const { return error_; }

  private:
    using Clock = std::chrono::steady_clock;

    bool fail(std::string message);
    bool send_all(std::span<const std::uint8_t> bytes);
    bool read_more(int timeout_ms);
    std::optional<std::size_t> complete_packet(std::size_t& header_len, std::size_t& body_len);
    bool handle(std::uint8_t type_flags, std::span<const std::uint8_t> body,
                std::optional<Message>& message);
    bool keep_alive();

    int fd_ = -1;
    std::vector<std::uint8_t> in_;
    std::string error_;
    std::uint16_t keepalive_s_ = 15;
    std::uint16_t next_id_ = 1;
    Clock::time_point last_sent_{};
    Clock::time_point last_received_{};
    bool connack_ = false;
};

void put_remaining_length(std::vector<std::uint8_t>& out, std::size_t n);
std::optional<std::size_t> read_remaining_length(std::span<const std::uint8_t> bytes,
                                                 std::size_t& used);

}
