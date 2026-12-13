#include "mcu_j1939.h"

namespace mcu {
namespace {
struct Signal {
    std::string_view name;
    unsigned start;
    unsigned width;
    double offset = 0;
    double scale = 1;
    std::string_view unit = {};
    bool signedValue = false;
};

constexpr Signal commandSignals[] = {
    {"MCU Enable", 0, 1}, {"Fault Reset", 1, 1}, {"Control Mode", 2, 2},
    {"Live Counter", 4, 3}, {"shift_flag", 7, 1},
    {"Positive Demand Limit", 8, 12}, {"Negative Demand Limit Magnitude", 20, 12},
    {"Demand Torque", 32, 16, -5000, 1, "Nm"},
    {"Demand Speed", 48, 16, -15000, 1, "rpm"},
};

constexpr Signal status1Signals[] = {
    {"Motor Speed", 0, 16, -15000, 1, "rpm"},
    {"Motor Torque", 16, 16, -5000, 1, "Nm"},
    // Zero offset and a negative range imply signed 16-bit data.
    {"Damp Torque", 32, 16, 0, 1, "Nm", true},
    {"shift_flag_back", 48, 4}, {"Precharge Allow", 52, 1},
    {"Active Discharge Allow", 53, 1}, {"MCU Enable Feedback", 54, 1},
    {"Work Mode", 56, 4}, {"Live Counter", 60, 4},
};

constexpr Signal status2Signals[] = {
    {"Motor Temperature", 0, 8, -40, 1, "°C"},
    {"MCU Temperature", 8, 8, -40, 1, "°C"},
    {"Torque Limit (High)", 16, 16, 0, 1, "Nm"},
    {"Torque Limit (Low)", 32, 16, -5000, 1, "Nm"},
    // The listed reserved range overlaps the explicitly defined live counter.
    {"Fail Grade", 48, 4}, {"Live Counter", 60, 4},
};

constexpr Signal status3Signals[] = {
    {"Motor Phase Current", 0, 16, 0, 0.1, "Arms"},
    {"MCU Bus Current", 16, 16, -1000, 0.1, "Adc"},
    {"MCU Bus Voltage", 32, 16, 0, 0.1, "Vdc"},
    {"Motor Rotation Count", 48, 12, 0, 1, "rev"}, {"Live Counter", 60, 4},
};

constexpr Signal status4Signals[] = {{"Live Counter", 60, 4}};

struct FaultBit {
    unsigned bit;
    std::string_view name;
    int level;
};

constexpr FaultBit faultBits[] = {
    {0, "Motor overspeed shutdown", 4},
    {1, "Motor winding overtemperature shutdown", 4},
    {2, "Controller overtemperature shutdown", 4},
    {3, "Controller overcurrent shutdown", 4},
    {4, "Controller overvoltage shutdown", 4},
    {5, "Motor overspeed fault", 3},
    {6, "Motor stall fault", 2},
    {7, "Controller overcurrent fault", 3},
    {8, "Motor winding overtemperature fault", 3},
    {9, "Motor winding overtemperature warning", 2},
    {10, "Controller overtemperature fault", 3},
    {11, "Controller overtemperature warning", 2},
    {12, "Controller overvoltage fault", 3},
    {13, "Controller overvoltage warning", 2},
    {14, "Controller undervoltage fault", 3},
    {15, "Controller undervoltage warning", 2},
    {16, "CAN communication fault", 3},
    {17, "Low-voltage undervoltage", 3},
    {18, "Motor rotor position sensor fault", 4},
    {19, "Motor winding temperature sensor 1 fault", 2},
    {20, "Motor winding temperature sensor 2 fault", 2},
    {28, "Controller U-phase power module fault", 4},
    {29, "Controller V-phase power module fault", 4},
    {30, "Controller W-phase power module fault", 4},
    {31, "Controller RAM fault", 4},
    {32, "Controller EEPROM fault", 4},
    {33, "Motor winding short-circuit fault", 4},
    {34, "Motor winding open-circuit fault", 4},
    {35, "Active discharge fault", 4},
};

struct Definition {
    Message id;
    int periodMs;
    std::span<const Signal> signals;
};

constexpr Definition definitions[] = {
    {Message::VcuCommand, 5, commandSignals},
    {Message::Status1, 5, status1Signals},
    {Message::Status2, 20, status2Signals},
    {Message::Status3, 20, status3Signals},
    {Message::Status4, 50, status4Signals},
};
}

std::optional<Frame> encode(const VcuCommand &command)
{
    const auto mode = static_cast<int>(command.mode);
    // Section 3.1 defines limit scaling only for speed and torque control.
    const int limitScale = command.mode == ControlMode::Torque ? 4 : 1;
    const auto validLimit = [limitScale](int value) {
        return value >= 0 && value <= 4095 * limitScale && value % limitScale == 0;
    };
    if (mode < 1 || mode > 3 || command.liveCounter < 0 || command.liveCounter > 7 ||
        (command.enable && command.faultReset) ||
        !validLimit(command.demandLowPositiveLimit) || !validLimit(command.demandHighPositiveLimit) ||
        (command.mode == ControlMode::ActiveDischarge &&
            (command.demandLowPositiveLimit != 0 || command.demandHighPositiveLimit != 0)) ||
        command.demandTorqueNm < -5000 || command.demandTorqueNm > 5000 ||
        command.demandSpeedRpm < -15000 || command.demandSpeedRpm > 15000)
        return std::nullopt;

    const int values[] = {
        command.enable, command.faultReset, mode, command.liveCounter, command.shift,
        command.demandLowPositiveLimit / limitScale, command.demandHighPositiveLimit / limitScale,
        command.demandTorqueNm + 5000, command.demandSpeedRpm + 15000,
    };
    std::uint64_t packed = 0;
    for (std::size_t i = 0; i < std::size(commandSignals); ++i)
        packed |= static_cast<std::uint64_t>(values[i]) << commandSignals[i].start;

    Frame frame{Message::VcuCommand, {}};
    for (std::size_t i = 0; i < frame.data.size(); ++i)
        frame.data[i] = static_cast<std::uint8_t>(packed >> (8 * i));
    return frame;
}

std::optional<DecodedMessage> decode(std::uint32_t id, std::span<const std::uint8_t> data)
{
    if (data.size() != 8)
        return std::nullopt;
    for (const auto &definition : definitions) {
        if (id != static_cast<std::uint32_t>(definition.id))
            continue;

        std::uint64_t packed = 0;
        for (std::size_t i = 0; i < data.size(); ++i)
            packed |= static_cast<std::uint64_t>(data[i]) << (8 * i);
        const auto bits = [packed](unsigned start, unsigned width) {
            return static_cast<std::int32_t>((packed >> start) & ((1u << width) - 1u));
        };
        DecodedMessage result{definition.id, definition.periodMs, {}, {}};
        const auto mode = bits(2, 2);
        for (auto signal : definition.signals) {
            auto raw = bits(signal.start, signal.width);
            if (signal.signedValue && raw >= (1 << (signal.width - 1)))
                raw -= 1 << signal.width;
            if (definition.id == Message::VcuCommand && (signal.start == 8 || signal.start == 20)) {
                if (mode == 1)
                    signal.unit = "Nm";
                if (mode == 2) {
                    signal.unit = "rpm";
                    signal.scale = 4;
                }
            }
            result.signals.push_back({signal.name, raw, raw * signal.scale + signal.offset, signal.unit});
        }
        if (definition.id == Message::Status4) {
            const bool bothSensorsFailed = bits(19, 2) == 3;
            for (const auto &fault : faultBits) {
                if (bits(fault.bit, 1)) {
                    const int level = (fault.bit == 19 || fault.bit == 20) && !bothSensorsFailed
                        ? 1 : fault.level;
                    result.activeFaults.push_back({fault.name, level});
                }
            }
        }
        return result;
    }
    return std::nullopt;
}
}
