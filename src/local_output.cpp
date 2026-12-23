#include "local_output.h"

#include "local_output_state.h"

#include "audio_out.h"
#include "event_log.h"
#include "speaker_sink.h"
#include "state.h"
#include "stream.h"
#include "stream_engine.h"

namespace local_output {

namespace {

SpeakerSink* gSink = nullptr;
bool gStartedAtBoot = false;

class Member : public mr::ChunkMember {
public:
    bool onStart(const sp::PcmFormat& format) override {
        if (gSink == nullptr || !enabled()) return false;
        bool ok = gSink->start(format);  // refuses what the DAC can not play; switches the rate
        if (ok) gSink->setClock(true, 0);  // the clock of the server is this device's clock
        return ok;
    }
    void onChunk(int64_t timestampMicros, const uint8_t* pcm, size_t len) override {
        if (gSink != nullptr) gSink->chunk(timestampMicros, pcm, len);
    }
    void onClear() override {
        if (gSink != nullptr) gSink->clear(false, 0);
    }
    void onEnd() override {
        if (gSink != nullptr) gSink->end();
    }
};

Member gMember;

}  // namespace

bool startedAtBoot() { return gStartedAtBoot; }

void begin() {
    // switched off in the settings: nothing is set up (the I2S channel with its buffers, the task of the audio and the DAC take about 10 KB of the internal memory); switched on later, it
    // needs a restart, and the page says so
    if (!mr::localOutputStartsAtBoot(state::settings().localOutput)) {
        event_log::add("local output: switched off, not set up (switch it on and restart to use it)");
        return;
    }
    gStartedAtBoot = true;
    audio_out::begin();
    gSink = new SpeakerSink();
    if (!gSink->ok()) {
        event_log::add("local output: no memory for the buffer");
        return;
    }
    audio_out::setSource(gSink);
    gSink->setClock(true, 0);
    applySettings();
    stream::addMember(&gMember);
    event_log::add("local output: %s", audio_out::ready() ? "ready" : (audio_out::error().length() ? audio_out::error().c_str() : "the DAC is not ready"));
}

void applySettings() {
    if (gSink == nullptr) return;
    gSink->setOutputDelayMs(state::settings().outputDelayMs);
    stream::joinMember(&gMember);  // the speaker was ticked while a stream runs: it takes part from now on (nothing happens if it already does)
}

bool enabled() { return gSink != nullptr && audio_out::ready() && state::settings().localOutput; }

bool volumeMember(mr::VolumeMember& m) {
    if (!enabled()) return false;
    mr::Settings s = state::settings();
    m.volume = s.volume;
    m.muted = s.muted;
    m.supportsVolume = true;
    m.supportsMute = true;
    return true;
}

Status status() {
    Status out;
    if (gSink == nullptr) return out;
    SpeakerSink::Snapshot snap = gSink->snapshot();
    out.playing = snap.playing;
    out.queuedMs = snap.queuedMs;
    out.errorUs = snap.stats.errorMicros;
    out.softInserted = snap.stats.softInserted;
    out.softDropped = snap.stats.softDropped;
    out.resyncs = snap.stats.resyncs;
    out.underruns = snap.stats.underruns;
    out.lateDropped = snap.stats.lateDropped;
    return out;
}

}  // namespace local_output
