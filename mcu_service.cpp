#include "mcu_service.h"

bool McuService::accepts(std::uint32_t canId)
{
    switch (static_cast<mcu::Message>(canId)) {
    case mcu::Message::VcuCommand:
    case mcu::Message::Status1:
    case mcu::Message::Status2:
    case mcu::Message::Status3:
    case mcu::Message::Status4:
        return true;
    }
    return false;
}

std::optional<mcu::DecodedMessage> McuService::decode(
    std::uint32_t canId, std::span<const std::uint8_t> canData)
{
    return mcu::decode(canId, canData);
}
