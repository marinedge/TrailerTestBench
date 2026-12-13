#include "mcu_status_generator.h"
#include "mcu_j1939.h"

PeakMessage McuStatusGenerator::next(const std::size_t index)
{
    constexpr mcu::Message ids[]{mcu::Message::Status1, mcu::Message::Status2,
                                 mcu::Message::Status3, mcu::Message::Status4};
    auto &counter = counters_.at(index);
    const auto id = ids[index];
    std::array<std::uint8_t, 8> data{};
    auto sample = [this](const int low, const int high) {
        return std::uniform_int_distribution<int>(low, high)(random_);
    };
    auto word = [&](const int offset, const std::uint16_t value) {
        data[offset] = value & 0xff;
        data[offset + 1] = value >> 8;
    };
    switch (id) {
    case mcu::Message::Status1:
        word(0, sample(12000, 18000));
        word(2, sample(4500, 5500));
        word(4, sample(-100, 100));
        data[6] = sample(0, 1) << 6;
        data[7] = sample(1, 2);
        break;
    case mcu::Message::Status2:
        data[0] = sample(60, 130);
        data[1] = sample(60, 120);
        word(2, sample(500, 1500));
        word(4, sample(3500, 4500));
        break;
    case mcu::Message::Status3:
        word(0, sample(0, 3000));
        word(2, sample(9000, 12000));
        word(4, sample(3000, 4500));
        word(6, sample(0, 4095));
        break;
    case mcu::Message::Status4:
        if (sample(1, 100) == 1)
            data[0] = 1 << sample(0, 3);
        break;
    default:
        break;
    }
    data[7] |= counter << 4;
    counter = (counter + 1) % 16;
    return {static_cast<std::uint32_t>(id), data};
}
