#include "group_volume.h"

#include <cmath>

namespace mr {

namespace {
double averageOf(const std::vector<VolumeMember>& members) {
    double sum = 0;
    int n = 0;
    for (const VolumeMember& m : members) {
        if (!m.supportsVolume) continue;
        sum += m.volume;
        n++;
    }
    return n == 0 ? 100.0 : sum / n;
}
}  // namespace

int groupVolume(const std::vector<VolumeMember>& members) { return (int)std::floor(averageOf(members) + 0.5); }

bool groupMuted(const std::vector<VolumeMember>& members) {
    int n = 0;
    for (const VolumeMember& m : members) {
        if (!m.supportsMute) continue;
        if (!m.muted) return false;
        n++;
    }
    return n > 0;
}

std::vector<int> applyGroupVolume(const std::vector<VolumeMember>& members, int requested) {
    if (requested < 0) requested = 0;
    if (requested > 100) requested = 100;
    std::vector<double> v(members.size());
    std::vector<bool> active(members.size(), false);
    int count = 0;
    for (size_t i = 0; i < members.size(); i++) {
        v[i] = members[i].volume;
        if (members[i].supportsVolume) {
            active[i] = true;
            count++;
        }
    }
    if (count > 0) {
        double delta = requested - averageOf(members);
        for (int round = 0; round < 64 && count > 0; round++) {
            double lost = 0;
            for (size_t i = 0; i < members.size(); i++) {
                if (!active[i]) continue;
                double proposed = v[i] + delta;
                double clamped = proposed < 0 ? 0 : proposed > 100 ? 100 : proposed;
                lost += proposed - clamped;
                v[i] = clamped;
                if (proposed != clamped) {
                    active[i] = false;  // at its limit: it takes no more
                    count--;
                }
            }
            if (std::fabs(lost) < 1e-9 || count == 0) break;
            delta = lost / count;  // what was lost goes equally to those that can still move
        }
    }
    std::vector<int> out(members.size());
    for (size_t i = 0; i < members.size(); i++) out[i] = members[i].supportsVolume ? (int)std::floor(v[i] + 0.5) : members[i].volume;
    return out;
}

}  // namespace mr
