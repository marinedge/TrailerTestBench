#include "peak_message.h"

#include <algorithm>
#include <stdexcept>

namespace {
constexpr std::uint16_t classicMessage = 0x0080;
constexpr std::uint16_t remoteFlag = 0x01;
constexpr std::uint16_t extendedFlag = 0x02;
constexpr std::uint32_t extendedIdBit = 1u << 31;
constexpr std::uint32_t remoteIdBit = 1u << 30;
constexpr std::uint32_t reservedIdBit = 1u << 29;
constexpr std::uint32_t extendedIdMask = reservedIdBit - 1;
constexpr std::uint32_t standardIdMask = 0x7ff;
constexpr std::uint8_t pdu2Threshold = 240;

std::uint32_t readNetworkValue(std::span<const std::uint8_t> bytes)
{
    std::uint32_t value = 0;
    for (const auto byte : bytes)
        value = (value << 8) | byte;
    return value;
}
}

PeakMessage::PeakMessage(std::span<const std::uint8_t> packet)
{
    if (packet.size() != packetSize)
        throw std::invalid_argument("A classic PEAK packet must contain 36 bytes");
    std::copy(packet.begin(), packet.end(), packet_.begin());
    if (packetLength() != packetSize || messageType() != classicMessage || dlc() > maxDataSize)
        throw std::invalid_argument("Invalid classic PEAK packet header");
    if ((rawCanId() & reservedIdBit) ||
        (!isExtended() && canId() > standardIdMask) ||
        isExtended() != bool(flags() & extendedFlag) ||
        isRemoteRequest() != bool(flags() & remoteFlag))
        throw std::invalid_argument("Invalid CAN ID or inconsistent PEAK flags");
}

PeakMessage::PeakMessage(const J1939Identifier &id, std::span<const std::uint8_t> payload)
{
    if (id.priority > 7 || payload.size() > maxDataSize)
        throw std::invalid_argument("Invalid J1939 priority or classic CAN payload length");

    packet_[1] = packetSize;
    packet_[3] = classicMessage;
    packet_[21] = static_cast<std::uint8_t>(payload.size());
    packet_[23] = extendedFlag;
    packet_[24] = static_cast<std::uint8_t>((extendedIdBit >> 24) | (id.priority << 2) |
                                           (id.extendedDataPage << 1) | id.dataPage);
    packet_[25] = id.pduFormat;
    packet_[26] = id.pduSpecific;
    packet_[27] = id.sourceAddress;
    std::copy(payload.begin(), payload.end(), packet_.begin() + 28);
}

std::uint16_t PeakMessage::packetLength() const { return readNetworkValue(std::span(packet_).first<2>()); }
std::uint16_t PeakMessage::messageType() const { return readNetworkValue(std::span(packet_).subspan<2, 2>()); }
std::uint32_t PeakMessage::timestampLow() const { return readNetworkValue(std::span(packet_).subspan<12, 4>()); }
std::uint32_t PeakMessage::timestampHigh() const { return readNetworkValue(std::span(packet_).subspan<16, 4>()); }
std::uint16_t PeakMessage::flags() const { return readNetworkValue(std::span(packet_).subspan<22, 2>()); }
std::uint32_t PeakMessage::rawCanId() const { return readNetworkValue(std::span(packet_).subspan<24, 4>()); }
std::uint32_t PeakMessage::canId() const { return rawCanId() & extendedIdMask; }
bool PeakMessage::isExtended() const { return (rawCanId() & extendedIdBit) != 0; }
bool PeakMessage::isRemoteRequest() const { return (rawCanId() & remoteIdBit) != 0; }

std::optional<PeakMessage::J1939Identifier> PeakMessage::j1939Identifier() const
{
    if (!isExtended() || isRemoteRequest())
        return std::nullopt;
    const auto high = packet_[24];
    return J1939Identifier{static_cast<std::uint8_t>((high >> 2) & 7),
                           (high & 2) != 0, (high & 1) != 0,
                           packet_[25], packet_[26], packet_[27]};
}

std::uint32_t PeakMessage::J1939Identifier::pgn() const
{
    const auto pgn = (std::uint32_t(extendedDataPage) << 17) |
                     (std::uint32_t(dataPage) << 16) | (std::uint32_t(pduFormat) << 8);
    return pduFormat < pdu2Threshold ? pgn : pgn | pduSpecific;
}

std::optional<std::uint8_t> PeakMessage::J1939Identifier::destinationAddress() const
{
    if (pduFormat < pdu2Threshold)
        return pduSpecific;
    return std::nullopt;
}

PeakMessage::PeakMessage(std::uint32_t id, std::span<const std::uint8_t> payload)
    : PeakMessage(J1939Identifier{
        static_cast<std::uint8_t>(id >> 26), bool(id & (1u << 25)), bool(id & (1u << 24)),
        static_cast<std::uint8_t>(id >> 16), static_cast<std::uint8_t>(id >> 8),
        static_cast<std::uint8_t>(id)
    }, payload)
{
}

std::string PeakMessage::toPacket() const
{
    return {reinterpret_cast<const char *>(packet_.data()), packet_.size()};
}
