// How busy the two cores are: the time that the idle task of each core ran is counted (a hook of the idle task), the rest is work. Read every few seconds; the Status tab shows it and the log
// has it every 10 s while the load is high, with the tasks that had most of the time (sampled at every tick). A core that is above about 85 % has no time left for what comes next (the web page, the Wi-Fi, a player that joins).
#pragma once

namespace cpu_load {

/// Registers the hooks; call once from setup().
void begin();
/// The load of core 0 or 1 in percent over the last full window (about 5 s); -1 before the first window.
int percent(int core);
/// Call from a task now and then (the loop): closes a window when it is over and logs a busy core.
void update();

}  // namespace cpu_load
