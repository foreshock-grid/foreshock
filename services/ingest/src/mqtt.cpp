#include "mqtt.hpp"

#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <memory>

namespace ingest {
namespace {

constexpr std::uint8_t CONNECT = 1;
constexpr std::uint8_t CONNACK = 2;
constexpr std::uint8_t PUBLISH = 3;
constexpr std::uint8_t PUBACK = 4;
constexpr std::uint8_t SUBSCRIBE = 8;
constexpr std::uint8_t SUBACK = 9;
constexpr std::uint8_t PINGREQ = 12;
constexpr std::uint8_t PINGRESP = 13;
constexpr std::uint8_t DISCONNECT = 14;

void put_u16(std::vector<std::uint8_t>& out, std::size_t v) {
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(v & 0xFFU));
}

void put_string(std::vector<std::uint8_t>& out, std::string_view s) {
    put_u16(out, s.size());
    out.insert(out.end(), s.begin(), s.end());
}

std::vector<std::uint8_t> packet(std::uint8_t first, const std::vector<std::uint8_t>& body) {
    std::vector<std::uint8_t> out;
    out.reserve(body.size() + 5);
    out.push_back(first);
    put_remaining_length(out, body.size());
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

std::uint16_t get_u16(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint16_t>((b[at] << 8U) | b[at + 1]);
}

struct AddrInfoDelete {
    void operator()(addrinfo* a) const { freeaddrinfo(a); }
};

std::string connack_reason(std::uint8_t code) {
    switch (code) {
        case 1:
            return "unacceptable protocol version";
        case 2:
            return "client identifier rejected";
        case 3:
            return "server unavailable";
        case 4:
            return "bad user name or password";
        case 5:
            return "not authorised";
        default:
            return "connection refused (" + std::to_string(code) + ")";
    }
}

}

void put_remaining_length(std::vector<std::uint8_t>& out, std::size_t n) {
    do {
        auto byte = static_cast<std::uint8_t>(n % 128);
        n /= 128;
        if (n > 0) byte = static_cast<std::uint8_t>(byte | 0x80U);
        out.push_back(byte);
    } while (n > 0);
}

std::optional<std::size_t> read_remaining_length(std::span<const std::uint8_t> bytes,
                                                 std::size_t& used) {
    std::size_t value = 0;
    std::size_t multiplier = 1;
    for (std::size_t i = 0; i < 4; ++i) {
        if (i >= bytes.size()) {
            used = 0;
            return std::nullopt;
        }
        value += (bytes[i] & 0x7FU) * multiplier;
        if ((bytes[i] & 0x80U) == 0) {
            used = i + 1;
            return value;
        }
        multiplier *= 128;
    }
    used = 5;
    return std::nullopt;
}

Subscriber::~Subscriber() { disconnect(); }

bool Subscriber::fail(std::string message) {
    error_ = std::move(message);
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    in_.clear();
    return false;
}

bool Subscriber::send_all(std::span<const std::uint8_t> bytes) {
    while (!bytes.empty()) {
        ssize_t n = ::send(fd_, bytes.data(), bytes.size(), MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            pollfd p{fd_, POLLOUT, 0};
            if (::poll(&p, 1, 10'000) <= 0) return fail("send timed out");
            continue;
        }
        if (n <= 0) return fail(std::string("send: ") + std::strerror(errno));
        bytes = bytes.subspan(static_cast<std::size_t>(n));
    }
    last_sent_ = Clock::now();
    return true;
}

bool Subscriber::connect(const std::string& host, std::uint16_t port, std::string_view client_id,
                         std::uint16_t keepalive_s, bool clean_session) {
    disconnect();
    error_.clear();
    keepalive_s_ = keepalive_s;
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    std::string service = std::to_string(port);
    int rc = ::getaddrinfo(host.c_str(), service.c_str(), &hints, &found);
    if (rc != 0) return fail(std::string("resolve ") + host + ": " + gai_strerror(rc));
    std::unique_ptr<addrinfo, AddrInfoDelete> list(found);
    std::string last_error = "no address";
    for (addrinfo* a = list.get(); a != nullptr; a = a->ai_next) {
        int fd =
            ::socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC | SOCK_NONBLOCK, a->ai_protocol);
        if (fd < 0) continue;
        if (::connect(fd, a->ai_addr, a->ai_addrlen) == 0 || errno == EINPROGRESS) {
            pollfd p{fd, POLLOUT, 0};
            int err = 0;
            socklen_t len = sizeof err;
            if (::poll(&p, 1, 10'000) == 1 &&
                ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) {
                fd_ = fd;
                break;
            }
            last_error = err != 0 ? std::strerror(err) : "connect timed out";
        } else {
            last_error = std::strerror(errno);
        }
        ::close(fd);
    }
    if (fd_ < 0) return fail("connect " + host + ":" + service + ": " + last_error);

    std::vector<std::uint8_t> body;
    put_string(body, "MQTT");
    body.push_back(4);
    body.push_back(clean_session ? 0x02 : 0x00);
    put_u16(body, keepalive_s);
    put_string(body, client_id);
    if (!send_all(packet(CONNECT << 4U, body))) return false;
    connack_ = false;
    last_received_ = Clock::now();
    auto deadline = Clock::now() + std::chrono::seconds(10);
    while (!connack_) {
        if (Clock::now() > deadline) return fail("no CONNACK from the broker");
        std::optional<Message> ignored;
        if (!poll(std::chrono::milliseconds(200), ignored)) return false;
    }
    return true;
}

bool Subscriber::subscribe(std::span<const std::string> filters, std::uint8_t qos) {
    std::vector<std::uint8_t> body;
    put_u16(body, next_id_);
    next_id_ = static_cast<std::uint16_t>(next_id_ == 0xFFFF ? 1 : next_id_ + 1);
    for (const std::string& f : filters) {
        put_string(body, f);
        body.push_back(qos);
    }
    return send_all(packet(static_cast<std::uint8_t>((SUBSCRIBE << 4U) | 0x02U), body));
}

bool Subscriber::ack(const Message& m) {
    if (m.qos == 0 || fd_ < 0) return true;
    std::vector<std::uint8_t> body;
    put_u16(body, m.id);
    return send_all(packet(PUBACK << 4U, body));
}

void Subscriber::disconnect() {
    if (fd_ >= 0) {
        const std::array<std::uint8_t, 2> bye{DISCONNECT << 4U, 0};
        ::send(fd_, bye.data(), bye.size(), MSG_NOSIGNAL);
        ::close(fd_);
        fd_ = -1;
    }
    in_.clear();
}

bool Subscriber::keep_alive() {
    auto now = Clock::now();
    auto keepalive = std::chrono::seconds(keepalive_s_);
    if (keepalive_s_ > 0 && now - last_received_ > keepalive * 2) {
        return fail("no packet from the broker for " + std::to_string(keepalive_s_ * 2) + " s");
    }
    if (keepalive_s_ > 0 && now - last_sent_ >= keepalive) {
        const std::array<std::uint8_t, 2> ping{PINGREQ << 4U, 0};
        return send_all(ping);
    }
    return true;
}

bool Subscriber::read_more(int timeout_ms) {
    pollfd p{fd_, POLLIN, 0};
    int ready = ::poll(&p, 1, timeout_ms);
    if (ready < 0 && errno == EINTR) return true;
    if (ready < 0) return fail(std::string("poll: ") + std::strerror(errno));
    if (ready == 0) return true;
    std::array<std::uint8_t, 65536> chunk{};
    ssize_t n = ::recv(fd_, chunk.data(), chunk.size(), 0);
    if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) return true;
    if (n == 0) return fail("connection closed by the broker");
    if (n < 0) return fail(std::string("recv: ") + std::strerror(errno));
    in_.insert(in_.end(), chunk.begin(), chunk.begin() + n);
    last_received_ = Clock::now();
    return true;
}

std::optional<std::size_t> Subscriber::complete_packet(std::size_t& header_len,
                                                       std::size_t& body_len) {
    if (in_.size() < 2) return std::nullopt;
    std::size_t used = 0;
    auto length = read_remaining_length(std::span(in_).subspan(1), used);
    if (!length) {
        if (used == 5) body_len = MAX_PACKET + 1;
        return std::nullopt;
    }
    header_len = 1 + used;
    body_len = *length;
    if (in_.size() < header_len + body_len) return std::nullopt;
    return header_len + body_len;
}

bool Subscriber::poll(std::chrono::milliseconds timeout, std::optional<Message>& message) {
    message.reset();
    if (fd_ < 0) return fail(error_.empty() ? "not connected" : error_);
    auto deadline = Clock::now() + timeout;
    while (true) {
        std::size_t header_len = 0;
        std::size_t body_len = 0;
        auto total = complete_packet(header_len, body_len);
        if (body_len > MAX_PACKET) return fail("packet larger than 1 MiB");
        if (total) {
            std::uint8_t first = in_[0];
            std::vector<std::uint8_t> body(in_.begin() + static_cast<std::ptrdiff_t>(header_len),
                                           in_.begin() + static_cast<std::ptrdiff_t>(*total));
            in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(*total));
            bool was_connected = connack_;
            if (!handle(first, body, message)) return false;
            if (message || connack_ != was_connected) return true;
            continue;
        }
        if (!keep_alive()) return false;
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
        if (left.count() <= 0) return true;
        int wait = static_cast<int>(std::min<std::int64_t>(left.count(), 1000));
        if (!read_more(wait)) return false;
    }
}

bool Subscriber::handle(std::uint8_t first, std::span<const std::uint8_t> body,
                        std::optional<Message>& message) {
    std::uint8_t type = first >> 4U;
    switch (type) {
        case CONNACK:
            if (body.size() != 2) return fail("malformed CONNACK");
            if (body[1] != 0)
                return fail("broker refused the connection: " + connack_reason(body[1]));
            connack_ = true;
            return true;
        case PUBLISH: {
            auto qos = static_cast<std::uint8_t>((first >> 1U) & 0x03U);
            if (qos > 1) return fail("unexpected QoS 2 message");
            if (body.size() < 2) return fail("malformed PUBLISH");
            std::size_t topic_len = get_u16(body, 0);
            std::size_t at = 2 + topic_len;
            if (body.size() < at + (qos > 0 ? 2U : 0U)) return fail("malformed PUBLISH");
            Message m;
            m.topic.assign(body.begin() + 2, body.begin() + static_cast<std::ptrdiff_t>(at));
            m.qos = qos;
            if (qos > 0) {
                m.id = get_u16(body, at);
                at += 2;
            }
            m.payload.assign(body.begin() + static_cast<std::ptrdiff_t>(at), body.end());
            message = std::move(m);
            return true;
        }
        case SUBACK:
            for (std::size_t i = 2; i < body.size(); ++i) {
                if (body[i] == 0x80) return fail("broker refused the subscription");
            }
            return true;
        case PINGRESP:
        case PUBACK:
            return true;
        default:
            return fail("unexpected packet type " + std::to_string(type));
    }
}

}
