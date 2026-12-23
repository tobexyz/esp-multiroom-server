// Which task had the CPU: the firmware notes the task that runs on a core every few milliseconds and calls sample(); this counts them per task and says, now and then, who was busiest. It takes no lock and
// allocates nothing (one table per core; the firmware samples from a task, never from an interrupt: code that an interrupt calls has to be in IRAM).
#pragma once
#include <cstddef>
#include <cstdint>

namespace mr {

class CpuProfile {
public:
    static constexpr int kSlots = 24;
    static constexpr int kNameBytes = 16;

    /// One sample: the task `id` (its handle) is running. The name is kept at the first sample of an id.
    void sample(const void* id, const char* name);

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
