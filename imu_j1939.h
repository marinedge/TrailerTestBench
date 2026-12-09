#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace imu {

constexpr std::uint8_t defaultNode = 0x80;

enum class AngleFormat { EulerIntrinsic, EulerZXZ, INX, INY, INZ };
enum class Slot : std::size_t {
    Acceleration, RotationRate, RotationalAcceleration, Gravity, LinearAcceleration,
    Angle, Quaternion, Temperature, Count
};

struct Scaling {
    double factor;
    double offset = 0;
};

struct Pdo {
    std::uint32_t pgn;
    std::array<std::uint8_t, 4> mapping;
};

struct Configuration {
    std::array<Pdo, 8> pdos{{
        {0xff00, {0, 1, 2, 9}}, {0xff01, {3, 4, 5, 10}},
        {0xff02, {6, 7, 8, 27}}, {0xff03, {12, 13, 14, 27}},
        {0xff04, {15, 16, 17, 27}}, {0xff05, {18, 19, 20, 11}},
        {0xff06, {21, 22, 23, 24}}, {0xff07, {25, 26, 27, 27}},
    }};
    std::array<Scaling, static_cast<std::size_t>(Slot::Count)> scaling{{
        {1000}, {100}, {1}, {1000}, {1000}, {100}, {1000}, {10},
    }};
    AngleFormat angleFormat = AngleFormat::INX;
};

struct Measurement {
    std::string_view name;
    std::int32_t raw;
    double physical;
    std::string_view unit;
    bool reliable;
};

struct AxisFlags {
    bool x;
    bool y;
    bool z;
};

struct ProcessData {
    std::size_t pdo;
    std::uint8_t source;
    std::vector<Measurement> measurements;
    std::optional<AxisFlags> accelerationFlags, rotationRateFlags, angleFlags, gravityFlags;
};

struct Frame {
    std::uint32_t id;
    std::vector<std::uint8_t> data;
};

struct AddressClaim {
    std::uint8_t source;
    std::uint64_t name;
};

enum class AnswerCode : std::uint8_t {
    Ok = 0xd0, NoAccess, OutOfLimits, InsufficientData, IndexOutOfRange,
    InvalidParameter, UnknownCommand,
};

struct ParameterAnswer {
    std::uint8_t source;
    std::uint8_t destination;
    AnswerCode code;
    std::optional<std::uint8_t> index;
    std::vector<std::uint8_t> data;
};

std::optional<ProcessData> decodeProcessData(
    std::uint32_t id, std::span<const std::uint8_t> data,
    const Configuration &configuration = {}, std::uint8_t node = defaultNode);
std::optional<AddressClaim> decodeAddressClaim(std::uint32_t id, std::span<const std::uint8_t> data);
std::optional<ParameterAnswer> decodeParameterAnswer(
    std::uint32_t id, std::span<const std::uint8_t> data, std::uint8_t master,
    std::uint8_t node = defaultNode);

std::optional<Frame> request(
    std::uint32_t pgn, std::uint8_t master, std::uint8_t destination = defaultNode);
std::optional<Frame> enterParameterMode(std::uint8_t master, std::uint8_t node = defaultNode);
std::optional<Frame> leaveParameterMode(std::uint8_t master, std::uint8_t node = defaultNode);
std::optional<Frame> readParameter(
    std::uint8_t index, std::uint8_t master, std::uint8_t node = defaultNode);
// Provide the parameter bytes in little-endian order using the size from section 8.
std::optional<Frame> writeParameter(
    std::uint8_t index, std::span<const std::uint8_t> data, std::uint8_t master,
    std::uint8_t node = defaultNode);

}
