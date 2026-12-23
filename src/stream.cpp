#include "stream.h"

#include <esp_heap_caps.h>
#include <esp_timer.h>

#include "event_log.h"
#include "kit_guard.h"
#include "state.h"

namespace stream {

namespace {

mr::ByteRing* gRing = nullptr;
mr::StreamEngine* gEngine = nullptr;
SemaphoreHandle_t gMutex = nullptr;
sp::PcmFormat gFormat;
bool gHasFormat = false;

// The mutex of the tap (the task of the engine and the links of the visualizers meet there).
class VizMutex : public mr::FeedLock {
public:
    VizMutex() : handle_(xSemaphoreCreateMutex()) {}
    void lock() override { xSemaphoreTake(handle_, portMAX_DELAY); }
    void unlock() override { xSemaphoreGive(handle_); }

private:
    SemaphoreHandle_t handle_;
};

// The memory of the analysis, in PSRAM (about 50 KB): asked for when the first display wants frames, not before. No PSRAM: no analysis (the heap is too small for it).
class VizMemory : public mr::VizMemory {
public:
    void* get(size_t bytes) override {
        if (area_ != nullptr && bytes <= bytes_) return area_;
        void* grown = heap_caps_realloc(area_, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (grown == nullptr) return nullptr;
        area_ = grown;
        bytes_ = bytes;
        return area_;
    }

private:
    void* area_ = nullptr;
    size_t bytes_ = 0;
};

mr::VizTap* gViz = nullptr;

const size_t kRingBytes = 2 * 1024 * 1024;       // about 11 s of 48 kHz stereo 16 bit, in PSRAM
const size_t kRingBytesNoPsram = 64 * 1024;      // 0.4 s, in the heap

void task(void*) {
    uint32_t seenStalls = 0;
    uint32_t lowestFree = 0xFFFFFFFF, seenDropped = 0;
    uint64_t busyUs = 0, longestUs = 0, windowStart = esp_timer_get_time();
    for (;;) {
        uint32_t stalls;
        {
            kit::Guard g(gMutex);
            uint64_t t0 = esp_timer_get_time();
            gEngine->tick(t0);
            uint64_t took = (uint64_t)(esp_timer_get_time() - t0);
            busyUs += took;
            if (took > longestUs) longestUs = took;
            stalls = gEngine->stalls();
        }
        // the work of this task (the analysis of the visualizer, the FLAC encoders, the copies to the players) in the last 10 s, logged when it is large
        uint64_t now = esp_timer_get_time();
        if (now - windowStart >= 10000000) {
            unsigned share = (unsigned)(busyUs * 100 / (now - windowStart));
            if (share >= 30 || longestUs > 100000) event_log::add("stream task: busy %u%% of the time, longest step %u ms", share, (unsigned)(longestUs / 1000));
            busyUs = longestUs = 0;
            windowStart = now;
            uint32_t dropped = gViz->dropped();
            if (dropped != seenDropped) {  // the analysis for the displays could not keep up: the displays get fewer frames, the audio is not touched
                event_log::add("viz: the analysis is behind, %u chunks dropped (%u in all)", (unsigned)(dropped - seenDropped), (unsigned)dropped);
                seenDropped = dropped;
            }
        }
        if (stalls != seenStalls) {  // the source did not deliver in time: the players are cleared and the stream starts again
            seenStalls = stalls;
            event_log::add("stream: the audio came too late (%u times), the players start again", (unsigned)stalls);
        }
        // this task starts the streams, and the start of the speaker (the switch of the rate, the DAC over I2C) is the deepest thing it does: say when the stack gets low
        uint32_t stackFree = uxTaskGetStackHighWaterMark(nullptr);
        if (stackFree + 256 <= lowestFree) {
            lowestFree = stackFree;
            if (stackFree < 2048) event_log::add("stream task: stack never used %u bytes", (unsigned)stackFree);
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

// The analysis for the displays on a task of its own, with a priority below the input (3), the links (4) and the stream (5): when the device is busy the displays get fewer frames,
// the audio is not delayed. (The loop task of the web page has priority 1 too: they share the time.)
void vizTask(void*) {
    uint32_t lowestFree = 0xFFFFFFFF;
    for (;;) {
        bool worked = gViz->pump();
        uint32_t stackFree = uxTaskGetStackHighWaterMark(nullptr);
        if (stackFree + 256 <= lowestFree) {
            lowestFree = stackFree;
            if (stackFree < 2048) event_log::add("viz task: stack never used %u bytes", (unsigned)stackFree);
        }
        vTaskDelay(worked ? 1 : 5);
    }
}

}  // namespace

void begin() {
    if (gEngine != nullptr) return;
    gMutex = xSemaphoreCreateMutex();
    size_t bytes = kRingBytes;
    uint8_t* memory = (uint8_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (memory == nullptr) {
        bytes = kRingBytesNoPsram;
        memory = (uint8_t*)heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
    }
    if (memory == nullptr) {
        event_log::add("no memory for the audio buffer");
        return;
    }
    gRing = new mr::ByteRing(bytes, memory);
    mr::StreamEngine::Config config;
    // the buffer at the players: a chunk goes out that long before it plays and the first sound is that long after the start; a stall of the Wi-Fi shorter than that is not heard
    config.leadMicros = (int64_t)state::settings().bufferMs * 1000;
    config.sendAheadMicros = config.leadMicros;
    gEngine = new mr::StreamEngine(*gRing, config);
    gViz = new mr::VizTap(*new VizMutex(), *new VizMemory());
    gViz->enableQueue(6);  // chunks of 20 ms; the worker analyses them
    gEngine->addMember(gViz);
    event_log::add("audio buffer: %u KB", (unsigned)(bytes / 1024));
    xTaskCreate(vizTask, "viz", 3584, nullptr, 1, nullptr);
    xTaskCreate(task, "stream", 4608, nullptr, 5, nullptr);  // 4096 was the size before the start of the speaker (DAC over I2C) ran in this task
}

mr::ByteRing& ring() { return *gRing; }

mr::VizTap& viz() { return *gViz; }

bool vizReady() { return gViz != nullptr; }

void addMember(mr::ChunkMember* member) {
    if (gEngine == nullptr) return;
    kit::Guard g(gMutex);
    gEngine->addMember(member);
}

void joinMember(mr::ChunkMember* member) {
    if (gEngine == nullptr) return;
    kit::Guard g(gMutex);
    gEngine->joinMember(member);
}

void setFormat(const sp::PcmFormat& format) {
    if (gEngine == nullptr) return;
    kit::Guard g(gMutex);
    gFormat = format;
    gHasFormat = true;
    gEngine->setFormat(format);
}

void stop() {
    if (gEngine == nullptr) return;
    kit::Guard g(gMutex);
    gEngine->stop();
}

bool currentFormat(sp::PcmFormat& out) {
    if (!running() || !gHasFormat) return false;
    out = gFormat;
    return true;
}

bool running() { return gEngine != nullptr && gEngine->running(); }
uint32_t stalls() { return gEngine != nullptr ? gEngine->stalls() : 0; }
uint64_t chunksSent() { return gEngine != nullptr ? gEngine->chunksSent() : 0; }

int bufferedMs() {
    if (gRing == nullptr || !gHasFormat || gFormat.frameBytes() <= 0 || gFormat.sampleRate <= 0) return 0;
    return (int)((uint64_t)gRing->size() / (uint64_t)gFormat.frameBytes() * 1000 / (uint64_t)gFormat.sampleRate);
}

}  // namespace stream
