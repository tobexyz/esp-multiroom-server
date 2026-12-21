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

const size_t kRingBytes = 2 * 1024 * 1024;       // about 11 s of 48 kHz stereo 16 bit, in PSRAM
const size_t kRingBytesNoPsram = 64 * 1024;      // 0.4 s, in the heap

void task(void*) {
    uint32_t seenStalls = 0;
    for (;;) {
        uint32_t stalls;
        {
            kit::Guard g(gMutex);
            gEngine->tick(esp_timer_get_time());
            stalls = gEngine->stalls();
        }
        if (stalls != seenStalls) {  // the source did not deliver in time: the players are cleared and the stream starts again
            seenStalls = stalls;
            event_log::add("stream: the audio came too late (%u times), the players start again", (unsigned)stalls);
        }
        vTaskDelay(pdMS_TO_TICKS(5));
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
    event_log::add("audio buffer: %u KB", (unsigned)(bytes / 1024));
    xTaskCreate(task, "stream", 4096, nullptr, 5, nullptr);
}

mr::ByteRing& ring() { return *gRing; }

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
