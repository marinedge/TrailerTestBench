#include "imu_service.h"

#include <utility>

ImuService::DecodedMessage ImuService::decode(std::uint32_t canId,
                                             std::span<const std::uint8_t> canData)
{
    if (auto message = imu::decodeProcessData(canId, canData))
        return std::move(*message);
    if (auto message = imu::decodeAddressClaim(canId, canData))
        return *message;
    const auto destination = static_cast<std::uint8_t>(canId >> 8);
    if (auto message = imu::decodeParameterAnswer(canId, canData, destination))
        return std::move(*message);
    return {};
}
