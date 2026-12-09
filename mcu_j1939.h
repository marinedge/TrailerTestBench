#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace mcu {

enum class Message : std::uint32_t {
    VcuCommand = 0x0CFF08EF,
    Status1 = 0x0CFF0008,
    Status2 = 0x0CFF0108,
    Status3 = 0x0CFF0208,
    Status4 = 0x0CFF0308,
};

struct Frame {
    Message id;
    std::array<std::uint8_t, 8> data;
};

enum class ControlMode { Speed = 1, Torque = 2, ActiveDischarge = 3 };

struct VcuCommand {
    bool enable = false;
    bool faultReset = false;
    ControlMode mode = ControlMode::Speed;
    int liveCounter = 0;
    bool shift = false;
    // Positive magnitudes in Nm for speed mode or rpm for torque mode.
    int positiveLimit = 0;
    int negativeLimitMagnitude = 0;
    int demandTorqueNm = 0;
    int demandSpeedRpm = 0;
};

struct SignalValue {
    std::string_view name;
    std::int32_t raw;
    double physical;
    std::string_view unit;
};

struct Fault {
    std::string_view name;
    int level;
};

struct DecodedMessage {
    Message id;
    int periodMs;
    std::vector<SignalValue> signals;
    std::vector<Fault> activeFaults;
};

// Rejects invalid fields and limits that cannot be represented exactly.
std::optional<Frame> encode(const VcuCommand &command);

// Accepts the five full CAN IDs from section 3 with exactly eight data bytes.
std::optional<DecodedMessage> decode(std::uint32_t id, std::span<const std::uint8_t> data);

}
