// Which task had the CPU: the firmware notes the task that runs at every tick and calls sample(); this counts them per task and says, now and then, who was busiest. It takes no lock and
// allocates nothing, so it can be called from the tick interrupt of one core (one table per core).
#pragma once
#include <cstddef>
#include <cstdint>

// sample() runs in the tick interrupt, which also runs while the flash is being written (the cache is off then): on the chip it must be in IRAM, on the computer the mark is empty.
#if defined(__has_include)
#if __has_include("esp_attr.h")
#include "esp_attr.h"
#define MR_ISR_CODE IRAM_ATTR
#endif
#endif
#ifndef MR_ISR_CODE
#define MR_ISR_CODE
#endif

namespace mr {

class CpuProfile {
public:
    static constexpr int kSlots = 24;
    static constexpr int kNameBytes = 16;

    /// One sample: the task `id` (its handle) is running. The name is kept at the first sample of an id.
    void MR_ISR_CODE sample(const void* id, const char* name);

    /// Writes "name N%, name N%" for the (at most) n tasks with the most samples since the last call, each at least minPercent, busiest first, and starts counting again. An entry that does not fit
    /// whole is left out. Returns the number of samples that were taken.
    uint32_t takeTop(char* out, size_t cap, int n, int minPercent);

private:
    struct Slot {
        const void* id = nullptr;
        char name[kNameBytes] = {0};
        volatile uint32_t count = 0;
    };
    Slot slots_[kSlots];
    volatile uint32_t other_ = 0;
    volatile int used_ = 0;
};

}  // namespace mr
