#include "imu_j1939.h"

#include <cmath>

namespace imu {
namespace {
struct Field {
    std::string_view name;
    Slot slot;
    std::string_view unit;
};

constexpr Field fields[] = {
    {"Acceleration X", Slot::Acceleration, "g"},
    {"Acceleration Y", Slot::Acceleration, "g"},
    {"Acceleration Z", Slot::Acceleration, "g"},
    {"Rotation Rate X", Slot::RotationRate, "°/s"},
    {"Rotation Rate Y", Slot::RotationRate, "°/s"},
    {"Rotation Rate Z", Slot::RotationRate, "°/s"},
    {"Rotational Acceleration X", Slot::RotationalAcceleration, "°/s²"},
    {"Rotational Acceleration Y", Slot::RotationalAcceleration, "°/s²"},
    {"Rotational Acceleration Z", Slot::RotationalAcceleration, "°/s²"},
    {}, {}, {}, // Mapping IDs 9–11 contain flags.
    {"Gravity Vector X", Slot::Gravity, "g"},
    {"Gravity Vector Y", Slot::Gravity, "g"},
    {"Gravity Vector Z", Slot::Gravity, "g"},
    {"Linear Acceleration X", Slot::LinearAcceleration, "g"},
    {"Linear Acceleration Y", Slot::LinearAcceleration, "g"},
    {"Linear Acceleration Z", Slot::LinearAcceleration, "g"},
    {"Roll", Slot::Angle, "°"}, {"Pitch", Slot::Angle, "°"}, {"Yaw", Slot::Angle, "°"},
    {"Quaternion X", Slot::Quaternion, ""}, {"Quaternion Y", Slot::Quaternion, ""},
    {"Quaternion Z", Slot::Quaternion, ""}, {"Quaternion W", Slot::Quaternion, ""},
    {"Sensor Temperature", Slot::Temperature, "°C"},
    {"Mainboard Temperature", Slot::Temperature, "°C"},
};

constexpr std::uint32_t maxCanId = 0x1fffffff;

std::uint32_t pgnOf(std::uint32_t id)
{
    const auto pgn = (id >> 8) & 0x3ffff;
    return (pgn & 0xff00) < 0xf000 ? pgn & 0x3ff00 : pgn;
}

AxisFlags axisFlags(std::uint8_t flags)
{
    return {(flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0};
}

std::optional<Frame> parameterCommand(
    std::uint8_t command, std::uint8_t argument, std::span<const std::uint8_t> data,
    std::uint8_t master, std::uint8_t node)
{
    if (master >= 254 || node >= 254 || master == node)
        return std::nullopt;
    // Section 7 uses priority 0 for commands. Unused bytes are zero-filled.
    Frame frame{0x00ef0000u | (std::uint32_t(node) << 8) | master, {command, argument}};
    frame.data.insert(frame.data.end(), data.begin(), data.end());
    frame.data.resize(8);
    return frame;
}
}

std::optional<ProcessData> decodeProcessData(
    std::uint32_t id, std::span<const std::uint8_t> data,
    const Configuration &configuration, std::uint8_t node)
{
    if (id > maxCanId || node >= 254 || static_cast<std::uint8_t>(id) != node || data.size() > 8)
        return std::nullopt;

    for (std::size_t pdo = 0; pdo < configuration.pdos.size(); ++pdo) {
        const auto &definition = configuration.pdos[pdo];
        if (definition.pgn != pgnOf(id))
            continue;
        ProcessData result{pdo, node, {}, {}, {}, {}, {}};
        std::uint8_t gravity = 0;
        for (std::size_t slot = 0; slot < definition.mapping.size(); ++slot) {
            if (definition.mapping[slot] == 11) {
                if (data.size() < 2 * slot + 2)
                    return std::nullopt;
                gravity = data[2 * slot + 1];
            }
        }
        const bool unsignedAngle = configuration.angleFormat >= AngleFormat::INX;
        for (std::size_t slot = 0; slot < definition.mapping.size(); ++slot) {
            const auto mapping = definition.mapping[slot];
            const auto byte = 2 * slot;
            if (mapping == 27)
                continue;
            if (mapping >= std::size(fields) || byte >= data.size())
                return std::nullopt;
            switch (mapping) {
            case 9:
                result.accelerationFlags = axisFlags(data[byte]);
                continue;
            case 10:
                result.rotationRateFlags = axisFlags(data[byte]);
                continue;
            case 11:
                result.angleFlags = axisFlags(data[byte]);
                result.gravityFlags = axisFlags(gravity);
                continue;
            }
            if (byte + 1 >= data.size())
                return std::nullopt;
            const auto &field = fields[mapping];
            const auto &scale = configuration.scaling[static_cast<std::size_t>(field.slot)];
            if (!std::isfinite(scale.factor) || scale.factor == 0 || !std::isfinite(scale.offset))
                return std::nullopt;
            const bool angle = field.slot == Slot::Angle;
            std::int32_t raw = data[byte] | (std::int32_t(data[byte + 1]) << 8);
            if (!(angle && unsignedAngle) && raw >= 0x8000)
                raw -= 0x10000;
            const bool reliable = !angle || (gravity & (1u << (mapping - 18))) == 0;
            result.measurements.push_back(
                {field.name, raw, (raw - scale.offset) / scale.factor, field.unit, reliable});
        }
        return result;
    }
    return std::nullopt;
}

std::optional<AddressClaim> decodeAddressClaim(std::uint32_t id, std::span<const std::uint8_t> data)
{
    if (id > maxCanId || ((id >> 8) & 0x3ffff) != 0xeeff || data.size() != 8 ||
        static_cast<std::uint8_t>(id) == 255)
        return std::nullopt;
    std::uint64_t name = 0;
    for (std::size_t i = 0; i < data.size(); ++i)
        name |= std::uint64_t(data[i]) << (8 * i);
    return AddressClaim{static_cast<std::uint8_t>(id), name};
}

std::optional<ParameterAnswer> decodeParameterAnswer(
    std::uint32_t id, std::span<const std::uint8_t> data, std::uint8_t master, std::uint8_t node)
{
    if (master >= 254 || node >= 254 || master == node ||
        id != (0x1cef0000u | (std::uint32_t(master) << 8) | node) ||
        data.empty() || data.size() > 8 || data[0] < 0xd0 || data[0] > 0xd6)
        return std::nullopt;
    ParameterAnswer answer{node, master, static_cast<AnswerCode>(data[0]), {}, {}};
    if (data.size() >= 2) {
        answer.index = data[1];
        answer.data.assign(data.begin() + 2, data.end());
    }
    return answer;
}

std::optional<Frame> request(std::uint32_t pgn, std::uint8_t master, std::uint8_t destination)
{
    if (master >= 254 || destination == 254 || master == destination ||
        pgn > 0x3ffff || ((pgn & 0xff00) < 0xf000 && (pgn & 0xff) != 0))
        return std::nullopt;
    return Frame{0x1cea0000u | (std::uint32_t(destination) << 8) | master,
                 {static_cast<std::uint8_t>(pgn), static_cast<std::uint8_t>(pgn >> 8),
                  static_cast<std::uint8_t>(pgn >> 16)}};
}

std::optional<Frame> enterParameterMode(std::uint8_t master, std::uint8_t node)
{
    return parameterCommand(0xeb, 0x55, {}, master, node);
}

std::optional<Frame> leaveParameterMode(std::uint8_t master, std::uint8_t node)
{
    return parameterCommand(0xeb, 0, {}, master, node);
}

std::optional<Frame> readParameter(std::uint8_t index, std::uint8_t master, std::uint8_t node)
{
    return parameterCommand(0xe0, index, {}, master, node);
}

std::optional<Frame> writeParameter(
    std::uint8_t index, std::span<const std::uint8_t> data, std::uint8_t master, std::uint8_t node)
{
    if (data.empty() || data.size() > 6)
        return std::nullopt;
    return parameterCommand(0xe1, index, data, master, node);
}
}
