#pragma once

#include "peak_message.h"
#include <random>

class McuStatusGenerator {
public:
    // Indices 0 through 3 correspond to Status 1 through 4 in settings order.
    PeakMessage next(std::size_t index);
    void reset() { counters_.fill(0); }

private:
    std::array<unsigned, 4> counters_{};
    std::mt19937 random_{std::random_device{}()};
};
