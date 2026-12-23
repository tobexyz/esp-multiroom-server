#include "cpu_profile.h"

#include <cstdio>
#include <cstring>

namespace mr {

void MR_ISR_CODE CpuProfile::sample(const void* id, const char* name) {
    int n = used_;
    for (int i = 0; i < n; i++) {
        if (slots_[i].id == id) {
            slots_[i].count = slots_[i].count + 1;
            return;
        }
    }
    if (n >= kSlots) {
        other_ = other_ + 1;
        return;
    }
    Slot& s = slots_[n];
    s.id = id;
    const char* from = name != nullptr ? name : "?";
    int k = 0;
    for (; k < kNameBytes - 1 && from[k] != 0; k++) s.name[k] = from[k];
    s.name[k] = 0;
    s.count = 1;
    used_ = n + 1;
}

uint32_t CpuProfile::takeTop(char* out, size_t cap, int n, int minPercent) {
    if (cap == 0) return 0;
    out[0] = 0;
    int used = used_;
    uint32_t counts[kSlots + 1];
    uint32_t total = 0;
    for (int i = 0; i < used; i++) {
        counts[i] = slots_[i].count;
        slots_[i].count = 0;
        total += counts[i];
    }
    counts[used] = other_;  // the table was full: these samples belong to no slot
    other_ = 0;
    total += counts[used];
    if (total == 0) return 0;
    bool taken[kSlots + 1] = {false};
    size_t len = 0;
    for (int listed = 0; listed < n; listed++) {
        int best = -1;
        for (int i = 0; i <= used; i++)
            if (!taken[i] && counts[i] > 0 && (best < 0 || counts[i] > counts[best])) best = i;
        if (best < 0) break;
        taken[best] = true;
        int percent = (int)((uint64_t)counts[best] * 100 / total);
        if (percent < minPercent) break;
        char entry[40];
        const char* name = best == used ? "other" : slots_[best].name;
        int w = snprintf(entry, sizeof(entry), "%s%s %d%%", len > 0 ? ", " : "", name, percent);
        if (w < 0 || len + (size_t)w + 1 > cap) break;
        memcpy(out + len, entry, (size_t)w + 1);
        len += (size_t)w;
    }
    return total;
}

}  // namespace mr
