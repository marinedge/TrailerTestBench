#pragma once

#include "imu_j1939.h"
#include "mcu_j1939.h"

#include <netinet/in.h>

#include <cstddef>
#include <chrono>
#include <string_view>
#include <variant>
#include <set>
#include <optional>

class UdpService {
public:
    static constexpr std::size_t maxPayload = 65507;
    using DecodedMessage = std::variant<std::monostate, imu::ProcessData, imu::AddressClaim,
                                        imu::ParameterAnswer, mcu::DecodedMessage>;

    struct ReceivedFrame {
        std::chrono::system_clock::time_point timestamp;
        std::optional<std::uint32_t> id;
        std::uint32_t pgn{};
        std::array<std::uint8_t, 8> bytes{};
        std::size_t length{};
        DecodedMessage decoded;
    };

    UdpService() = default;
    ~UdpService();
    UdpService(const UdpService &) = delete;
    UdpService &operator=(const UdpService &) = delete;

    void open();
    const auto &mcuStatusPeriodsMs() const { return periods_; }
    unsigned short localPort() const { return localPort_; }
    void close();
    int descriptor() const { return socket_; }
    std::uint32_t vcuCanId() const { return vcuCanId_; }
    static constexpr ssize_t filtered = -2;
    const sockaddr_in &gateway() const { return gateway_; }
    std::size_t send(std::string_view packet) const;
    ssize_t receive(char *data, std::size_t capacity, sockaddr_in &sender,
                    ReceivedFrame &received) const;

private:
    std::array<unsigned, 4> periods_{};
    unsigned short localPort_{};
    int socket_ = -1;
    sockaddr_in gateway_{};
    std::uint32_t vcuCanId_ = static_cast<std::uint32_t>(mcu::Message::VcuCommand);
    std::optional<std::set<std::uint32_t>> receivePgns_;
};
