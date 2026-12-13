#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

class PeakMessage {
public:
    static constexpr std::size_t packetSize = 36;
    static constexpr std::size_t maxDataSize = 8;
    using Packet = std::array<std::uint8_t, packetSize>;

    struct J1939Identifier {
        std::uint8_t priority;
        bool extendedDataPage;  // Reserved bit in classic J1939.
        bool dataPage;
        std::uint8_t pduFormat;
        std::uint8_t pduSpecific;
        std::uint8_t sourceAddress;

        std::uint32_t pgn() const;
        std::optional<std::uint8_t> destinationAddress() const;
    };

    PeakMessage(std::uint32_t canId, std::span<const std::uint8_t> payload);
    std::string toPacket() const;
    explicit PeakMessage(std::span<const std::uint8_t> packet);
    PeakMessage(const J1939Identifier &id, std::span<const std::uint8_t> payload);

    std::uint16_t packetLength() const;
    std::uint16_t messageType() const;
    std::span<const std::uint8_t, 8> tag() const { return std::span(packet_).subspan<4, 8>(); }
    std::uint32_t timestampLow() const;
    std::uint32_t timestampHigh() const;
    std::uint8_t channel() const { return packet_[20]; }
    std::uint8_t dlc() const { return packet_[21]; }
    std::uint16_t flags() const;
    std::uint32_t rawCanId() const;
    std::uint32_t canId() const;
    bool isExtended() const;
    bool isRemoteRequest() const;
    std::optional<J1939Identifier> j1939Identifier() const;
    std::span<const std::uint8_t, maxDataSize> canData() const
    {
        return std::span(packet_).subspan<28, maxDataSize>();
    }
    std::span<const std::uint8_t> payload() const
    {
        return canData().first(isRemoteRequest() ? 0 : dlc());
    }
    const Packet &bytes() const { return packet_; }

private:
    Packet packet_{};
};
