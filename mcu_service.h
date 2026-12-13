#pragma once

#include "mcu_j1939.h"

class McuService {
public:
    static bool accepts(std::uint32_t canId);
    static std::optional<mcu::DecodedMessage> decode(
        std::uint32_t canId, std::span<const std::uint8_t> canData);
};
