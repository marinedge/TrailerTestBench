#include "receive_log.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <system_error>
#include <unistd.h>

std::string describeDecoded(const UdpService::DecodedMessage &decoded)
{
    std::ostringstream text;
    if (const auto *process = std::get_if<imu::ProcessData>(&decoded)) {
        text << "  IMU PDO " << process->pdo;
        auto flags = [&](const char *name, const std::optional<imu::AxisFlags> &axes) {
            if (axes)
                text << "  " << name << " flags XYZ=" << axes->x << axes->y << axes->z;
        };
        flags("Acceleration", process->accelerationFlags);
        flags("Rotation rate", process->rotationRateFlags);
        flags("Angle", process->angleFlags);
        flags("Gravity", process->gravityFlags);
        for (const auto &value : process->measurements) {
            text << "  " << value.name << '=' << value.physical << ' ' << value.unit;
            if (!value.reliable)
                text << " (unreliable)";
        }
    } else if (const auto *claim = std::get_if<imu::AddressClaim>(&decoded)) {
        text << "  IMU address claim, NAME 0x" << std::hex << claim->name;
    } else if (const auto *answer = std::get_if<imu::ParameterAnswer>(&decoded)) {
        text << "  IMU parameter reply, code 0x" << std::hex << static_cast<unsigned>(answer->code);
        if (answer->index)
            text << ", index 0x" << static_cast<unsigned>(*answer->index);
        text << ", data=" << std::setfill('0');
        for (auto byte : answer->data)
            text << std::setw(2) << unsigned(byte);
    } else if (const auto *message = std::get_if<mcu::DecodedMessage>(&decoded)) {
        text << "  MCU";
        for (const auto &signal : message->signals)
            text << "  " << signal.name << '=' << signal.physical << ' ' << signal.unit;
        for (const auto &fault : message->activeFaults)
            text << "  " << fault.name << " (level " << fault.level << ')';
    }
    return text.str();
}


void logReceived(const UdpService::ReceivedFrame &frame, std::string_view details)
{
    using namespace std::chrono;
    const auto secondsPart = floor<seconds>(frame.timestamp);
    const auto time = system_clock::to_time_t(secondsPart);
    std::tm utc{};
    gmtime_r(&time, &utc);
    std::ostringstream stamp;
    stamp << std::put_time(&utc, "%Y-%m-%dT%H-%M-%S") << '.'
          << std::setfill('0') << std::setw(6)
          << duration_cast<microseconds>(frame.timestamp - secondsPart).count() << 'Z';

    std::ostringstream id;
    id << std::uppercase << std::hex << std::setfill('0') << std::setw(8) << frame.id.value();
    const auto directory = std::filesystem::path("logs") / id.str();
    std::filesystem::create_directories(directory);
    auto path = (directory / (stamp.str() + "-XXXXXX.log")).string();
    auto iso = stamp.str();
    iso[13] = iso[16] = ':';
    std::ostringstream record;
    record << "Received UTC: " << iso << "\nCAN ID: 0x" << id.str()
           << "\nPGN: 0x" << std::uppercase << std::hex << std::setfill('0')
           << std::setw(5) << frame.pgn << "\nData:";
    for (auto byte : std::span(frame.bytes).first(frame.length))
        record << ' ' << std::setw(2) << unsigned(byte);
    record << "\nDecoded:" << (details.empty() ? " Unknown ID or invalid payload" : details) << '\n';
    const auto content = record.str();

    // Exclusive creation preserves distinct frames even when timestamps coincide.
    const int fd = mkstemps(path.data(), 4);
    if (fd < 0)
        throw std::system_error(errno, std::generic_category(), path);
    const auto written = ::write(fd, content.data(), content.size());
    const int error = written < 0 ? errno : (static_cast<std::size_t>(written) != content.size() ? EIO : 0);
    if (::close(fd) < 0 || error)
        throw std::system_error(error ? error : errno, std::generic_category(), path);
}
