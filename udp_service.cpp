#include "udp_service.h"
#include "peak_message.h"
#include "imu_service.h"
#include "mcu_service.h"

#include <arpa/inet.h>
#include <unistd.h>

#include <cerrno>
#include <charconv>
#include <fstream>
#include <algorithm>
#include <string>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace {
struct Frame {
    std::uint32_t id;
    std::array<std::uint8_t, 8> bytes;
    std::size_t length;
};

std::optional<Frame> parseFrame(std::string_view packet)
{
    if (packet.size() == PeakMessage::packetSize) {
        try {
            const PeakMessage peak(std::span(reinterpret_cast<const std::uint8_t *>(packet.data()), packet.size()));
            if (!peak.j1939Identifier())
                return {};
            Frame frame{peak.canId(), {}, peak.dlc()};
            std::copy(peak.payload().begin(), peak.payload().end(), frame.bytes.begin());
            return frame;
        } catch (const std::invalid_argument &) {
            return {};
        }
    }
    if (packet.size() < 9 || packet.size() > 25 || packet.size() % 2 == 0 || packet[8] != '#')
        return {};

    std::uint32_t id{};
    const auto idEnd = packet.data() + 8;
    if (std::from_chars(packet.data(), idEnd, id, 16).ptr != idEnd || id > 0x1fffffff)
        return {};

    std::array<std::uint8_t, 8> bytes{};
    const auto length = (packet.size() - 9) / 2;
    for (std::size_t i = 0; i < length; ++i) {
        const auto start = packet.data() + 9 + 2 * i;
        if (std::from_chars(start, start + 2, bytes[i], 16).ptr != start + 2)
            return {};
    }
    return Frame{id, bytes, length};
}

UdpService::DecodedMessage decodeFrame(std::uint32_t id, std::span<const std::uint8_t> data)
{
    if (McuService::accepts(id)) {
        if (auto message = McuService::decode(id, data))
            return std::move(*message);
        return {};
    }
    if (static_cast<std::uint8_t>(id) == imu::defaultNode) {
        return std::visit([]<typename T0>(T0 &&message) -> UdpService::DecodedMessage {
            return std::forward<T0>(message);
        }, ImuService::decode(id, data));
    }
    return {};
}

struct Settings {
    std::array<unsigned, 4> periods{5, 20, 20, 50};
    unsigned short localPort = 20001;
    sockaddr_in gateway{};
    std::uint32_t vcuCanId = static_cast<std::uint32_t>(mcu::Message::VcuCommand);
    std::optional<std::set<std::uint32_t>> receivePgns;
};

Settings loadSettings()
{
    std::ifstream file(UDP_SETTINGS_PATH);
    if (!file)
        throw std::runtime_error("Cannot open settings/settings.json");
    Settings settings;
    settings.gateway.sin_family = AF_INET;
    const auto invalid = std::runtime_error("Invalid settings/settings.json. Check udpHost, udpPort, localPort, vcuCanId and receivePgns.");
    auto take = [&](char token) {
        if ((file >> std::ws).peek() != token)
            return false;
        file.get();
        return true;
    };
    auto quoted = [&]() {
        std::string text;
        if (!take('"') || !std::getline(file, text, '"') || file.eof() ||
            text.find_first_of("\r\n\t\\") != std::string::npos)
            throw invalid;
        return text;
    };
    auto number = [&](std::uint32_t maximum) {
        std::string text;
        int base = 10;
        if ((file >> std::ws).peek() == '"') {
            text = quoted();
            if (text.starts_with("0x") || text.starts_with("0X"))
                text.erase(0, 2);
            base = 16;
        } else {
            while (file.peek() >= '0' && file.peek() <= '9')
                text += static_cast<char>(file.get());
            if (text.size() > 1 && text.front() == '0')
                throw invalid;
        }
        std::uint32_t value{};
        const auto end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, value, base);
        if (result.ec != std::errc{} || result.ptr != end || value > maximum)
            throw invalid;
        return value;
    };
    std::set<std::string> keys;
    if (!take('{'))
        throw invalid;
    do {
        const auto key = quoted();
        if (!keys.insert(key).second || !take(':'))
            throw invalid;
        if (key == "udpHost") {
            if (inet_pton(AF_INET, quoted().c_str(), &settings.gateway.sin_addr) != 1)
                throw invalid;
        } else if (key == "udpPort") {
            settings.gateway.sin_port = htons(number(65535));
        } else if (key == "localPort") {
            settings.localPort = number(65535);
            if (!settings.localPort)
                throw invalid;
        } else if (key == "vcuCanId") {
            settings.vcuCanId = number(0x1fffffff);
        } else if (key == "mcuStatusPeriodsMs") {
            for (unsigned i = 0; i < settings.periods.size(); ++i) {
                if (!take(i ? ',' : '[') || !(settings.periods[i] = number(2147483647)))
                    throw std::runtime_error("Expected four positive mcuStatusPeriodsMs values");
            }
            if (!take(']'))
                throw invalid;
        } else if (key == "receivePgns") {
            auto &pgns = settings.receivePgns.emplace();
            if (!take('['))
                throw invalid;
            if (!take(']')) {
                do {
                    const auto pgn = number(0x3ffff);
                    if ((pgn & 0xff00) < 0xf000 && (pgn & 0xff))
                        throw std::runtime_error("PDU1 receive PGNs must have a zero destination byte");
                    pgns.insert(pgn);
                } while (take(','));
                if (!take(']'))
                    throw invalid;
            }
        } else {
            throw invalid;
        }
    } while (take(','));
    if (!take('}') || !(file >> std::ws).eof() || !keys.contains("udpHost") || !settings.gateway.sin_port)
        throw invalid;
    return settings;
}
}
UdpService::~UdpService() { close(); }

void UdpService::open()
{
    if (socket_ >= 0)
        return;

    auto settings = loadSettings();
    const auto socket = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (socket < 0)
        throw std::system_error(errno, std::generic_category(), "Creating UDP socket");
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(settings.localPort);
    if (bind(socket, reinterpret_cast<const sockaddr *>(&local), sizeof(local)) < 0) {
        const auto error = errno;
        ::close(socket);
        throw std::system_error(error, std::generic_category(), "Binding UDP socket");
    }
    localPort_ = settings.localPort;
    gateway_ = settings.gateway;
    periods_ = settings.periods;
    vcuCanId_ = settings.vcuCanId;
    receivePgns_ = std::move(settings.receivePgns);
    socket_ = socket;
}

void UdpService::close()
{
    if (socket_ >= 0) {
        ::close(socket_);
        socket_ = -1;
    }
}

std::size_t UdpService::send(std::string_view packet) const
{
    const auto count = sendto(socket_, packet.data(), packet.size(), 0,
                              reinterpret_cast<const sockaddr *>(&gateway_), sizeof(gateway_));
    if (count < 0)
        throw std::system_error(errno, std::generic_category(), "Sending UDP packet");
    return count;
}

ssize_t UdpService::receive(char *data, std::size_t capacity, sockaddr_in &sender,
                            ReceivedFrame &received) const
{
    received = {};
    socklen_t senderSize = sizeof(sender);
    const auto count = recvfrom(socket_, data, capacity, MSG_TRUNC,
                                reinterpret_cast<sockaddr *>(&sender), &senderSize);
    if (count < 0)
        return count;
    if (static_cast<std::size_t>(count) > capacity)
        return receivePgns_ ? filtered : static_cast<ssize_t>(capacity);
    received.timestamp = std::chrono::system_clock::now();
    const auto frame = parseFrame(std::string_view(data, count));
    if (!frame)
        return receivePgns_ ? filtered : count;
    const auto group = (frame->id >> 8) & 0x3ffff;
    const auto pgn = (group & 0xff00) < 0xf000 ? group & 0x3ff00 : group;
    if (receivePgns_ && !receivePgns_->contains(pgn))
        return filtered;
    received.id = frame->id;
    received.pgn = pgn;
    received.bytes = frame->bytes;
    received.length = frame->length;
    received.decoded = decodeFrame(frame->id, std::span(frame->bytes).first(frame->length));
    return count;
}
