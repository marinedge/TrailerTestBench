#pragma once

#include "imu_j1939.h"

#include <variant>

class ImuService {
public:
    using DecodedMessage = std::variant<std::monostate, imu::ProcessData, imu::AddressClaim,
                                        imu::ParameterAnswer>;

    static DecodedMessage decode(std::uint32_t canId, std::span<const std::uint8_t> canData);
};
