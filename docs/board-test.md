# The first test on the boards

What to flash, what to expect and what to write down. Everything below was tested on the computer only (host tests, the firmware builds in CI); nothing has run on a board yet.

## What to flash

| Device | Repository, branch | Why |
|---|---|---|
| Server (`yb-esp32-s3-dac`) | `esp-multiroom-server`, `feat/group-role` | FLAC to the players, buffer, group role, visualizer role, log lines |
| Speaker | `esp-speaker`, `feat/layers` | takes a new server in place of a silent connection or of the phone that only watches |
| Visualizer | `esp-musicvisualizer`, `feat/layers` | the same takeover rule; one USB flash is needed once (partition table) if it still has an old firmware |

The server and the products use the core `esp-sendspin-core` at the commit that is named in `platformio.ini` (`feat/visualizer-server` of the core); there is no tag yet.
Start with the server alone, then the speaker, then the visualizer: a problem is easier to place that way.

## 1. Start (server alone)

* Log, in this order: `local output: ready`, `audio buffer: 2048 KB`, the players `joined the group`, `dlna: announced`. No reboot loop.
* Status tab: the numbers of the heap (`heap`) and the PSRAM (`psram`). **Write them down** (before play, during play): the https radio needs a large block of the internal memory, and the log line
  `input: reconnecting (...); internal heap free N KB, largest block M KB` names both when the radio has to reconnect.
* Play a radio stream (the address of the owner, `autoplay` or DLNA/YAACC). Expect `stream start 48000 Hz ...` after about two seconds (250 ms of prefill and the buffer of 1.5 s).

* Stations (Stream tab): save the address of the radio under a name, reload the page, restart the device: the station is still there. *Play* on it starts the stream; the station that plays is marked with a triangle.
* Search stations (Stream tab, a browser with internet): search for a station you know, *Play* one of the results. If the search says it cannot reach the directory, note the text in brackets (the directory may not allow requests from a page on another address; then the search has to move into the device).

## 2. The speaker (FLAC and takeover)

* The player list says `streaming FLAC, N chunks` for the speaker. On the **speaker's page**: the rate of data (`rx ... KB`), `queued ... ms`, `underruns`, `late frames`, `FLAC chunks that did not decode` (must stay 0).
* Compare with the switch **FLAC to players that take it** off (Stream tab; applies from the next start of a stream: stop and play again): the same music as PCM. If the music is stable with PCM and not with FLAC, the encoder
  or the decoder is the cause; if it is the same, the cause is the Wi-Fi (rssi on the speaker's page) or the buffer.
* Restart the server while the speaker is connected: the speaker must take the server again within about 10 seconds (it gives up a silent connection after 8 s; it used to need 45 s). Log of the speaker: `replaced by a new connection (...)`.
* With the YAACC phone connected to the speaker (state *active*, session *unpaired*, no playback): the server must still get in. Same log line.

## 3. The visualizer

* Server log: `<id>: visualizer`, no more `no WebSocket` at every try; Stream tab: `streaming visualizer, N frames`, `dropped` stays near 0.
* The LEDs follow the music: loudness, spectrum, the flash on a beat (peak). They stop when the music stops and start when it plays again (stream/end and a new stream/start).
* If the strip is late or early against the speaker: that is the latency of the display, which the server does not correct yet (write the difference down).

## 4. What to write down when something is wrong

* The log of the server (all of it, the newest line first as the page shows it) and the log of the device that has the problem.
* The Stream tab line of each player (`state`, `chunks`, `late`, `dropped`, `refused`).
* `heap` and `psram` of the server before and during play.
* The CPU load is not shown anywhere yet. A symptom of too much load on the server: `late` grows on all players at once, or the log says `stream: the audio came too late`. Switch off, one at a time: FLAC, the visualizer (untick it), the local output.

## No sound after switching to an https station (seen on the owner's board)

* The log line is now `input: reconnecting; heap 120K blk 45K; <reason>` (the numbers first: the old line was cut before them) and every player link logs `heap ... blk ... stk ...` when it is
  ready and when its connection ends. Write down `blk` (the largest free block of the internal heap) with 0, 1, 3 and all players ticked: an https connection needs about 40 to 50 KB and
  the players take theirs (a task with a 12 KB stack and a socket each; the links are never freed). If `blk` falls with every player and the https station then fails, that is the cause.
* Compare with an **http** station (no TLS): it should play with all players ticked. Untick all players and start the https station: if that plays, it is the memory, not the station.
* `stk` is the stack of the link task that was never used: the link stack is 12 KB since the first measurement (7 KB were used); if it stays above 6K it can go lower.

## Internal memory (first measurement, 2026-12-22, three players, firmware before this change)

* Free internal memory: 79 KB right after the start, 83 KB when the players were ready, **42 KB when the stream started, 17 KB (largest block 5 KB) when a third player was ready: the web page and the audio then hung.** The buffers of
  the stream are 3840 bytes each (a chunk of 20 ms), just below the 4096 bytes from which Arduino puts a block in the PSRAM, so they sat in the internal memory (about 23 KB for each FLAC player).
* First fix: `heap_caps_malloc_extmem_enable(1024)` at the start of `setup()` (a global limit, `MR_BULK_LIMIT`) put blocks above 1 KB in the PSRAM and gave 75 to 86 KB free, but the owner's board was **less stable with it than with 4096** (sound stopping, restarts; the cause is not known). Now the default is 4096 again and only the buffers of the stream to a player (copy, samples, frame: 3 x 3.8 KB each) are put in the PSRAM by making them 4100 bytes (`PlayerFeed::kBulkBytes`); the encoder's work buffers stay in the internal memory. Expect about 12 KB more free internal memory per FLAC player than the 4096 firmware had, not 40 KB. **Check:** the Status tab shows *Free memory* and *largest block*;
  write them down at the start, with the stream running and with three players ready. They should stay above about 60 KB and 30 KB. Also listen for a change in sound (PSRAM is slower; the FLAC encoder
  and the chunks are the parts that moved): `late` and `underruns` must not grow. If something is wrong with the new limit, the CI artifact has a second firmware, `yb-esp32-s3-dac-bulk1024/firmware.bin`, with the global limit of 1024 (the first version of this fix): flash it and compare.
* **A switch of the sample rate of the speaker** (`switch to 44100 Hz: ok (N ms)` in the log) took **40 seconds** on the first run with the new limit, with the audio late and the stream restarting every 4 s afterwards. It should take about 100 ms. When it takes more than 500 ms the log has a second line `audio rate 44100: lock .. ms, bus .. ms, DAC .. ms, controls .. ms`: send both. The time is in the lock of the audio task, in the I2S bus, or in the DAC over I2C. **Cause found (2026-12-22):** the second run showed `lock 2171 ms, bus 0 ms, DAC 186 ms`: the audio task holds the lock for a whole block and takes it again at once, so the task that changes the rate (a lower priority) got it only by chance. Fixed in the kit (the audio task waits a tick while a change is waiting); the line should now show `lock` below 20 ms, or not appear.

## The default firmware under load (2026-12-22, three players, FLAC on): the CPU is the limit

* `web loop: waited up to 2 to 6 s for the CPU in 10 s` (the web page and everything on the loop task starve), `stream task: busy 36 to 58 %` (the longest step 14 to 72 ms, a step should be a few ms),
  the decoder at about 1 times real time with 85 to 90 % of the wall time in it (it ran 4 times real time when nothing else was going on): the two cores are full. **Lowest free internal memory since the
  start: 304 bytes** (a restart `CRASH (exception or abort)` follows): when the tasks are starved the Wi-Fi and TCP buffers pile up in the internal memory until it is gone. A `restart by the program` after `wifi: disconnected, reason 8` is a restart that was asked for
  (the web page, or the BOOT button): the Wi-Fi leaves the access point when the chip restarts. The only `ESP.restart()` calls are in the kit (`restartSoon()` after a setting or an update, and BOOT held for 10 s); nothing restarts itself on a lost connection.
* The analysis for the displays is the first suspect for the stream task (its work area is in the PSRAM, which is slower than the internal memory). **New switch: "Visualizer for displays"** (Stream tab,
  `visualizer` in the settings, on by default). **Test matrix** (reconnect the displays or restart after changing it; look at `web loop`, `stream task`, `lowest since start` after 3 minutes of play):
  FLAC on/visualizer on (as before), FLAC on/visualizer off, FLAC off/visualizer on, FLAC off/visualizer off.

## The 1024 firmware is not an option (2026-12-22, three players, FLAC off)

* With the global limit of 1024 the input read **15 KB/s of MP3 (0.6 times real time) with 86 to 89 % of its time in the decoder**, the stream ran dry 3 s after it started, the web page hung and the task watchdog
  reset the device (`core 1 runs link`). The default firmware decoded at 4 times real time. The limit makes **everything** that malloc gives out above 1 KB slower, the packets of the Wi-Fi and TCP too.
  The second firmware is removed from the CI. The Status tab now also shows the **lowest free internal memory since the start** (`lowest since start`): look at it after a few minutes of play.
* The stacks are the biggest users of the internal memory (about 100 KB): input 24 KB, links 10 KB each (was 16, then 12; 7 KB used), a task of 12 KB for each controller connection (was 16 KB; the line
  `controller ended` says how much of it was never used), stream 6 KB, players 6 KB.

## The restart while the phone plays (2026-12-22, 9 min uptime, lowest free internal memory since start 176 bytes)

* `reset: CRASH (exception or abort)` 3.5 s after `android_...: ready (YAACC); heap 53K`, with no `OUT OF MEMORY` line (so not a failed `new` of this firmware) and the lowest free internal memory since the start at **176 bytes**: the memory
  runs out for a moment and something else aborts. The log now starts, after a restart, with `alloc failed: N bytes, caps 0x.., by <function> (N failed so far)`: the last allocation that failed in the whole device (the Wi-Fi,
  the TCP stack and the libraries too) and who asked for it. **Send that line.**
* What was seen before it: the players were added, removed and reconnected several times in the minute before (`left the group`, `joined the group`); each new player id makes a task that is never freed.

## First boot-to-music log (2026-12-22, default firmware, three players): the players drop together

* Both players (the phone and the speaker) log `connection ended (the player closed the connection)` **at the same second**, five times in 100 s (30, 49, 64, 79, 97 s), and are ready again 3 to 4 s later;
  the stream restarts each time. The input shows `0 KB/s in, waiting 98%` for about 5 s around the same moments, so the source stalls too: something stops the **whole network traffic of the server**
  every 15 to 20 s. Candidates: the Wi-Fi of the server (a drop, a move to the other access point, the reason code says which: the log now has `wifi: disconnected, reason N, rssi N`, `wifi: connected,
  channel N`), the media server, the players' own Wi-Fi. The input lines now end with `rssi`. **Send the `wifi:` lines.**
* The free internal memory is 12 to 20 KB right when a player connects or ends (`heap 15K blk 4K` at 33 s, `heap 12K blk 1K` at 98 s) and the restart (`CRASH (exception or abort)`, no `OUT OF MEMORY`
  line, so not a failed `new`) came 5 s after `heap 16K blk 3K`: the Wi-Fi and TCP stack abort when they cannot get memory. The 1024 firmware kept 76 KB free in the one run that was made with it: **run
  it with the same song and three players** and compare the lowest `heap` values in the log.

## First readings of the `input ...` lines and a second crash (2026-12-22, default firmware, three players)

* `input mp3: 59 KB/s in, decoding 58%, ...` while the buffer fills: the decoder is about 4 times faster than real time, so the CPU is not the limit. When the buffer is full (11.9 s) the input waits for room
  and the *decoding* share is high only because the wait is counted in it. **The source stalled:** `0 KB/s in, waiting 98%` for 5 to 10 s (the buffer ran from 8.2 s down to 13 ms and the stream restarted).
  Two suspects: the media server (it sends in bursts) and the device dropping packets when its internal memory is low (it fell to 14 to 23 KB at the moments when the speaker became ready; the Wi-Fi and
  the TCP stack need internal memory for the packets). Test: the 1024 firmware (internal memory 76 to 100 KB) with the same song and the same media server; if the stalls stay, it is the source.
* `reset: CRASH (exception or abort)` came 2 s after `heap 23K blk 7K`. A failed allocation ends in abort(); the firmware now logs `OUT OF MEMORY: new N bytes; heap .. blk ..` before it (it stays in the
  `was:` lines after the restart). Send that line if it appears.

## "The audio came too late" every 4 s (seen 2026-12-22 on the 1024 firmware, 44.1 kHz stream from a DLNA media server)

* The engine ran dry: the input supplied less audio than it played. Every 5 s while a stream plays the log now has `input mp3: 180 KB/s in, decoding 45%, waiting 30%, buffer 900 ms` (the kind of stream, the bytes read,
  the share of the time in the decoder and in waiting for data, the audio in the buffer). **Reading it:** *waiting* high and *buffer* low = the network or the media server is too slow;
  *decoding* near 100 % = the CPU is the limit (the decoder, or other tasks taking the core); both low and the buffer low = the input is blocked somewhere else. Send two or three of these lines, with the
  default firmware and with the 1024 one.

## https stations fail after some minutes (seen 2026-12-22, uptime 10 min: free 45 KB, largest block 7 KB)

* The free internal memory is not the whole story: the **largest block** was 7 KB (30 to 50 KB when idle at the start), so the TLS connection fails (`UNKNOWN ERROR CODE (0080)`) although 45 KB are free. The
  memory is cut into pieces over time. Suspects: a task with a 16 KB stack is made and freed for every connection of a controller (the log line `controller ended` now has `blk` and `stk`), the
  small blocks of the web server and the log, the players that reconnect.
* **Try the second firmware (`yb-esp32-s3-dac-bulk1024`) again**: the comparison of the first two was done while the rate switch and the watchdog were still broken, so it said little. It puts every block
  above 1 KB in the PSRAM, which should leave much less to cut up. Look at *largest block* after 10 minutes of the same use (DLNA polls, a controller connected).

## The device restarts (seen after the first switch of the rate, both firmwares)

* After a restart the top of the log (the page shows the newest line first, so look at the bottom of the lines of the first second) now has `reset: <reason>` and 8 lines `was: ...`, which are the last
  lines that the run before the restart logged. `reset:` says *CRASH (exception or abort)*, *interrupt watchdog*, *task watchdog*, *BROWNOUT* (the supply voltage fell: a weak USB port or cable, the DAC
  and the amplifier start) or *restart by the program*. **Send those lines.** A crash with `was: ... switch to 44100 Hz` points at the stack of the stream task (6 KB now, it was 4 KB; the log says
  `stream task: stack never used N bytes` when fewer than 2 KB are left), a BROWNOUT at the power.
* **Seen (2026-12-22): `reset: CRASH (task watchdog)`**, about 9 s after a stream had started (the last lines before it were only DLNA polls): something kept the idle task from running for 5 s. The firmware now also logs `watchdog: core 0 runs X; core 1 runs Y;` after such a reset: the task on a core with a busy loop (or the heaviest load) is named there. **Send that line.**
* The serial monitor (115200) prints the panic message with the address of the crash, if one is connected during it.

## AAC internet radio (new, not tried on a board)

* Play an AAC stream (for example a station that the search finds as *AAC* with the filter on) and a HE-AAC one (*AAC+*). Expect the log line `input: 48000 Hz, 2 channels, 16 bit; stack never used N KB`.
  **Write down N** for LC and for HE-AAC: the AAC task (`BigStack` in `src/input_task.cpp`) has 36 KB and exists only while an AAC stream plays; below about 4 KB it is too small (a crash with *Stack canary* in
  the log or a reboot would mean that), above 16 KB it can be made smaller. With little internal memory the log says `input: no memory for the AAC task` and the stream fails with a message instead of crashing.
* `heap` and `psram` before and while an AAC stream plays (the decoder is created once per connection: after a few reconnects the internal heap must come back to the same number).
* HE-AAC v2 stations play in mono (no parametric stereo); say which stations you tried and whether the sound is right.
* A stream of more than 6 channels or LATM must say so on the Stream tab (*error*), not stay silent.
* The CPU: `late` of the players must not grow while the AAC stream plays (HE-AAC is the heavy case).

## Expected numbers (estimates from the host, to be checked)

* FLAC of music: about 60 % of PCM bytes; of silence almost nothing. The encoder costs about 1.5 to 3 ms of a core per chunk of 20 ms and player; the analysis of the visualizer the same, at most.
* Memory: about 12 KB of the internal heap for the encoder of each FLAC player (made once), about 50 KB of PSRAM for the analysis (only while a display streams).

## The CPU readout was wrong, and the tasks that use the cores (round 12)

The first CPU-load readout (79 % / 99 % with one player) cannot be trusted: the idle hook answered "true", which makes the idle task call it once per tick and sleep in between, so the one-millisecond
gaps were counted as work. The hook now answers false (the idle task spins, every gap over 100 us is work), and the log line is now two lines while a core is above 70 %:
`cpu: core 1 83%: audio 40%, loopTask 20%, IDLE1 17%, ...`. The names come from a sample of the running task at every tick (tested in `test_cpu_profile.cpp`). Please send those lines while one
player and then two players play: they say which task takes the time, and whether the stuck speaker (the server's input buffer went empty, so the players had to start again) is a CPU shortage.

The build `302be8f` did not start on the board: it panicked at once with "Cache disabled but cached memory region accessed" (serial output of the first seconds, in the tick interrupt of core 1). The cause
was the hook that the tick interrupt called to note the running task: the tick interrupt also runs while the flash is written, and the hook was in flash. Putting it in IRAM (`40fd0ac`) was a guess that the
serial output could not confirm, so the interrupt hook is gone: two small tasks now note, every 1 to 3 ms, which task runs on the other core (`cpuprof0`, `cpuprof1`). Nothing of this runs in an interrupt.
If the board still does not start, the serial output (`pio device monitor`) with the `Backtrace:` line is what is needed; the firmware of commit `5ef2df1` is the last one that is known to start.

## Round 13: the link task takes most of a core (one player, FLAC on)

The log with the working `cpu:` lines (one player, FLAC on, nothing else) says `cpu: core 1 83%: link 76%, IDLE1 19%` and `core 0 68%: IDLE0 36%, link 18%, input 17%, wifi 11%`: the task of the link
to the player (about 85 % of a core in all) takes the most, far more than the encoding of FLAC should (on the computer the encoder needs 0.28 % of the real time for 48 kHz stereo). Two changes: (1) while the
player's buffer is full the link offered the same chunk every 2 ms and copied it out of the queue again each time (3.8 KB, in PSRAM); it is copied once now (`copies` in the stats, tested); (2) a log line
`link busy N% of the time (chunks N%, rest N%), N loops/s` every 10 s while the link is above 30 %: it says whether the time goes into the chunks (copy, FLAC, encryption, send) or elsewhere.
On the speaker the same round showed `queued 0 ms` for 20 s with 129 KB/s arriving (less than real time for FLAC at 192 KB/s PCM): the server did not deliver in time, the speaker had no fault.


## Round 14: the link took 16 ms for each chunk of 20 ms, and why

The `link busy` line of the last build said: 99 % busy, 97 % of it in the chunks, 6 loops per second (8 chunks in a loop: just the real time). So the link was at the limit with one player. The
instruction count of the chain on the computer (callgrind, the same path as the link: FLAC encode, frame, encrypt, tag) put the **Poly1305 tag** first: the core computed it with 17 limbs of 8 bits (the code
of TweetNaCl), 289 multiplications for each 16 bytes, about 100 instructions for each byte of audio: more than the FLAC encoder, the encryption and the framing together. The core has the version with 5 limbs of
26 bits now (12 times fewer instructions for the tag; tested against the RFC vector and against the old code for every length and for messages of all bits set; the server pins the core commit `3acd473`).
What is left per chunk, in instructions on the computer: the encryption (ChaCha, ~70 000), the tag (~30 000) and, with FLAC on, the encoder (~400 000: it tries four stereo codings with five predictors each).
If the link is still above 60 % with FLAC on, the encoder gets cheaper next (the choice of the coding from a few samples, the work done once for each signal) or FLAC becomes off by default.

## Round 15: the FLAC encoder is the largest part of the link now

With the fast tag the link line of one speaker reads `link 78% (copy 1, flac 56, write 7, sign 9, rest 5) 120/s`: the speaker plays without a drop (queue steady at 1450 ms for 130 minutes), but the FLAC
encoder takes more than half of the time of the link. The core has a cheaper encoder (pinned now, commit in `platformio.ini`): about half the instructions on the computer (385 000 instead of 740 000 for a
chunk of 20 ms), the sizes stay within 3 % of the old search (a test). Still one encoder for each player: two players with FLAC need the work twice. If that is too much, the switch *FLAC to the players* on
the Stream tab turns it off (PCM costs the link about a fifth).

## Round 16: the crash with two players (speaker and phone)

`alloc failed: 92 bytes, caps 0x804 (internal), by heap_caps_malloc (468 failed so far)` and then `reset: CRASH`: the internal memory ran out for some seconds (the same as the 176, 392 and 432 bytes
"lowest since start" before), with the speaker (FLAC) and the phone (PCM) playing; both `link` lines said `write 40..60 %`, the socket was busy for half of the time. Each chunk went through four
new buffers of about 3.9 KB (the body, the plain text, the cipher text, the frame), all alive while the socket was busy: about 16 KB of the internal memory for each link, and an allocation
of less than 4096 bytes is never taken from the PSRAM. Now each link keeps its buffers (the session: plain and cipher, the socket hooks: the frame; each reserved at 4100 bytes, so that they are in the
PSRAM) and the body is built in place: no new buffer for a chunk, and fewer copies. The log has a line `heap: the lowest free internal memory so far is N bytes` when it falls below 16 KB, so that the
lines before it say what happened.

## Round 17: speaker, display and phone: the crash comes with the connection of the phone

Three players at once (speaker with FLAC, music visualizer, the phone), the stream running: the log has `heap: the lowest free internal memory so far is 1896, 468, 280 bytes` each time the phone's
controller connects (about every 2 minutes: `controller ended (no traffic)` and `controller from ...`), free memory 41 KB with a largest block of 7 KB, then `alloc failed: 92 bytes (184 failed so far)`
and `reset: CRASH`. Three things changed: (1) the controllers are served by one task made at the start (it made a task with a stack of 12 KB for each connection and freed it: the memory was cut into
pieces, a block of 12 KB was hard to find; now one controller at a time, the next waits), (2) the work buffers of the FLAC encoder are in the PSRAM (11.5 KB less for each player with FLAC), (3) a line
`stacks never used (bytes): loopTask N stream N ...` at 100 s and every 10 minutes after: what no task uses can be taken from the stacks next. The stream start takes about 50 KB of the internal memory
(93 KB free before, 41 KB after the start in this log): the next step is to find out where, with `heap` numbers in the start lines.

## Round 18: without the visualizer the server has room; the visualizer costs most of it

Speaker (FLAC) and phone, no display: both cores at 83 to 87 % with 14 to 17 % idle, the input buffer at 4.6 s, `web loop` waits of 300 to 900 ms, 58 KB of free internal memory, lowest since start 5036 bytes.
With the display the same server ran at 98 to 100 %, the web loop waited 2 to 4 s, 36 to 41 KB of free memory, lowest 368 bytes, and the analysis dropped two thirds of its chunks. So the display costs
about 15 % of each core and 20 KB of the internal memory. The analysis (callgrind, per frame of 20 ms): the transform about 400 000 instructions, the filters and sums 110 000. And in the loops over
the samples and over the window the position in the ring was found with a 64 bit modulo for each sample: on the chip that is a call of a library function (about 100 to 200 cycles), 960 times for a
chunk and 2048 times for a window, perhaps 3 ms of each frame. Now one division for a chunk and one for a window (tests: the values do not depend on how the audio is cut into chunks; a young stream is
analysed like a stream with silent frames before it). The display's own *Updates per second* (10 to 50 on its page) halves the work at 25.

## Round 19: 23 minutes with the display, then the server hangs

With c3ee76e (speaker with FLAC, phone and display): the log of the run before shows, at 1412 s, `web loop: waited up to 54927 ms for the CPU`, `alloc failed: 1626 bytes, caps 0x80c, by heap_caps_malloc (177 failed
so far)` (1626 bytes with the DMA flag is a buffer of the Wi-Fi driver), the input reconnecting, all the players dropped and `wifi: disconnected`, then `restart by the program` (the restart of the web
page: the operator restarted it). So after 23 minutes the internal memory ran out for good, the Wi-Fi could not get its buffers and the server stood still. In the new run the first minutes look the same
as before: 17 KB free and a block of 7 KB right after the start of the stream, lowest 380 to 1500 bytes. The numbers of the unused stacks (bytes): loopTask 3144, stream 4068, viz 4628, players 3932, dlna 5268,
controller 5900, input 3452, link 3248, audio 1744. So these stacks are smaller now: stream 4608, viz 3584, players 4608, dlna 5632, controller 9216 (11 KB in all, each keeps more than 2 KB). The `input:`
line has the heap numbers, to see how much of the 50 KB that the start of a stream takes is the input (the other candidates: the three links, the display, the DAC of the board).
What costs memory that the operator can switch off: the display (*Visualizer for displays*: a link task of 10 KB, a session, a connection: about 20 KB), the DAC of the board (*Local output*).

## Round 20: the speaker of the board can be left out at the start

*Local output* switched off in the settings: the output is not set up at the start any more (no I2S channel with its 6 buffers, no audio task, no DAC setup: about 10 KB of the internal memory, my
estimate), the log says `local output: switched off, not set up`. Switched on again later, it needs a restart: the group page says `restart needed`. Switched on at the start, nothing changes.
