#include "input_task.h"

#include <WiFi.h>
#include <cstring>
#include <functional>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <WiFiClientSecure.h>

#include "event_log.h"
#include "http.h"
#include "input.h"
#include "kit_guard.h"
#include "state.h"
#include "stream.h"

namespace input_task {

namespace {

SemaphoreHandle_t gMutex = nullptr;
volatile bool gWanted = false;
volatile uint32_t gGeneration = 0;  // grows with every play(): the task starts again
volatile bool gPaused = false;
volatile uint32_t gFinished = 0;
volatile uint64_t gFrames = 0;      // sample frames of the track that went into the ring
volatile int gRate = 0;
std::string gOverrideUrl, gOverrideTitle;  // a control point's address (guarded by gMutex)
Status gStatus;

void publish(const char* state, const std::string& error = std::string()) {
    kit::Guard g(gMutex);
    bool again = strcmp(state, "reconnecting") == 0 && gStatus.state != "reconnecting";
    gStatus.state = state;
    gStatus.error = error;
    gStatus.wanted = gWanted;
    if (again) {
        // an https connection needs a large block of the internal memory: the numbers show whether it was there
        // first the numbers, then the reason: the log lines are cut at about 110 characters and the reason of an https error is long
        event_log::add("input: reconnecting; heap %uK blk %uK; %s", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                       (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024), error.c_str());
    }
}

/// A task with a big stack that runs one function at a time for the input task, which waits for it. It is made when an AAC stream plays and ends with that stream: the AAC decoder
/// keeps about 25 KB of its working data on the stack (36 KB are given), and the internal memory is the scarce one (an https connection needs 40 to 50 KB of it), so the input task,
/// which exists always, must not carry that stack.
class BigStack {
public:
    ~BigStack() { stop(); }
    /// @return false if the task could not be made (not enough internal memory in one piece)
    bool run(const std::function<void()>& function) {
        if (task_ == nullptr && !start()) return false;
        function_ = &function;
        xSemaphoreGive(go_);
        xSemaphoreTake(done_, portMAX_DELAY);
        return true;
    }

private:
    static const uint32_t kStackBytes = 36 * 1024;
    bool start() {
        go_ = xSemaphoreCreateBinary();
        done_ = xSemaphoreCreateBinary();
        if (go_ != nullptr && done_ != nullptr && xTaskCreate(trampoline, "aac", kStackBytes, this, 3, &task_) == pdPASS) return true;
        task_ = nullptr;
        release();
        event_log::add("input: no memory for the AAC task; heap %uK blk %uK", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                       (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
        return false;
    }
    void stop() {
        if (task_ == nullptr) return;
        quit_ = true;
        xSemaphoreGive(go_);
        xSemaphoreTake(done_, portMAX_DELAY);  // the task has finished with the semaphores
        task_ = nullptr;
        release();
    }
    void release() {
        if (go_ != nullptr) vSemaphoreDelete(go_);
        if (done_ != nullptr) vSemaphoreDelete(done_);
        go_ = done_ = nullptr;
    }
    static void trampoline(void* self) { ((BigStack*)self)->loop(); }
    void loop() {
        while (true) {
            xSemaphoreTake(go_, portMAX_DELAY);
            if (quit_) break;
            (*function_)();
            xSemaphoreGive(done_);
        }
        xSemaphoreGive(done_);
        vTaskDelete(nullptr);
    }
    TaskHandle_t task_ = nullptr;
    SemaphoreHandle_t go_ = nullptr, done_ = nullptr;
    const std::function<void()>* function_ = nullptr;
    volatile bool quit_ = false;
};

bool stillWanted(uint32_t generation) { return gWanted && gGeneration == generation; }

/// Reads the response of one request. @return true if the stream was played to its end or stopped; false: an error to retry (the reason is published)
enum Outcome { Stopped, Ended, Failed, Redirect, Fatal };

Outcome playOnce(const mr::Url& url, uint32_t generation, std::string& redirectTo) {
    WiFiClient plain;
    WiFiClientSecure secure;
    Client* client = &plain;
    publish("connecting");
    if (url.secure) {
        if (state::settings().httpsInsecure) secure.setInsecure();  // the user asked not to check the certificate
        else secure.useBuiltinCACertBundle();                       // the roots of the Mozilla list
        secure.setHandshakeTimeout(10);
        secure.setTimeout(5);
        client = &secure;
        if (!secure.connect(url.host.c_str(), (uint16_t)url.port, 8000)) {
            char reason[100] = "";
            secure.lastError(reason, sizeof(reason));
            publish("reconnecting", "cannot connect to " + url.host + " over https" + (reason[0] ? std::string(": ") + reason : std::string()));
            return Failed;
        }
    } else {
        plain.setTimeout(3);
        if (!plain.connect(url.host.c_str(), (uint16_t)url.port, 5000)) {
            publish("reconnecting", "cannot connect to " + url.host + ":" + std::to_string(url.port));
            return Failed;
        }
        plain.setNoDelay(true);
    }
    std::string request = "GET " + url.path + " HTTP/1.1\r\nHost: " + url.host + ((url.port == 80 && !url.secure) || (url.port == 443 && url.secure) ? "" : ":" + std::to_string(url.port)) +
                          "\r\nUser-Agent: esp-multiroom-server/" FW_VERSION "\r\nIcy-MetaData: 1\r\nAccept: */*\r\nConnection: close\r\n\r\n";
    client->write((const uint8_t*)request.data(), request.size());

    mr::InputPipeline::Config pipelineConfig;
    pipelineConfig.pathHint = url.path;
    BigStack bigStack;  // made only if the stream is AAC
    mr::InputPipeline pipeline(pipelineConfig);
    pipeline.setHeavy([&bigStack](const std::function<void()>& function) { return bigStack.run(function); });
    bool formatSet = false;
    uint64_t bytes = 0;
    std::string lastTitle;
    pipeline.setSink([&](const uint8_t* p, size_t n) {
        if (!formatSet) {
            stream::setFormat(pipeline.format());
            formatSet = true;
            char text[64];
            snprintf(text, sizeof(text), "%d Hz, %d channels, %d bit", pipeline.format().sampleRate, pipeline.format().channels, pipeline.format().bitDepth);
            kit::Guard g(gMutex);
            gStatus.format = text;
            gStatus.station = pipeline.stationName();
            // the stack of the task that decodes (the input task, the AAC task for AAC) that was never touched until now: the first frame is decoded
            event_log::add("input: %s; stack never used %u KB; heap %uK blk %uK", text, (unsigned)(uxTaskGetStackHighWaterMark(nullptr) / 1024),
                           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
        }
        gRate = pipeline.format().sampleRate;
        while (n > 0 && stillWanted(generation) && !gPaused) {
            size_t written = stream::ring().write(p, n);  // the network waits when the players have not yet taken the audio
            p += written;
            n -= written;
            gFrames += written / 4;
            if (n > 0) vTaskDelay(pdMS_TO_TICKS(10));
        }
    });

    uint8_t buffer[2048];
    uint32_t lastData = millis();
    bool playing = false;
    bool pausedHere = false;
    // where the time goes while a stream plays, logged every 5 s: bytes read, the share of the time in the decoder and in waiting for data, how much audio is in the buffer
    uint64_t decodeUs = 0, waitUs = 0, windowStart = esp_timer_get_time(), windowBytes = 0;
    const uint64_t streamStart = windowStart;
    while (stillWanted(generation)) {
        uint64_t now = esp_timer_get_time();
        // every 5 s in the first minute of a stream and whenever the buffer is low, then every 30 s (the log keeps only the last 40 lines)
        bool low = pipeline.formatKnown() && (uint64_t)stream::ring().size() * 1000 / ((uint64_t)pipeline.format().sampleRate * 4) < 3000;
        uint64_t every = (low || now - streamStart < 60000000) ? 5000000 : 30000000;
        if (now - windowStart >= every && pipeline.formatKnown()) {
            uint64_t span = now - windowStart;
            size_t ringMs = (size_t)((uint64_t)stream::ring().size() * 1000 / ((uint64_t)pipeline.format().sampleRate * 4));
            event_log::add("input %s: %u KB/s in, decoding %u%%, waiting %u%%, buffer %u ms, rssi %d", pipeline.kindName(), (unsigned)(windowBytes * 1000000 / span / 1024),
                           (unsigned)(decodeUs * 100 / span), (unsigned)(waitUs * 100 / span), (unsigned)ringMs, (int)WiFi.RSSI());
            decodeUs = waitUs = windowBytes = 0;
            windowStart = now;
        }
        if (gPaused) {  // not read: the connection stays open and the server waits; the players were told that the stream ended
            if (!pausedHere) {
                pausedHere = true;
                stream::stop();
                publish("paused");
            }
            lastData = millis();
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        if (pausedHere) {
            pausedHere = false;
            publish("playing");
        }
        int available = client->available();
        if (available > 0) {
            int n = client->read(buffer, available < (int)sizeof(buffer) ? available : (int)sizeof(buffer));
            if (n > 0) {
                lastData = millis();
                bytes += (uint64_t)n;
                uint64_t t0 = esp_timer_get_time();
                pipeline.feed(buffer, (size_t)n);
                decodeUs += (uint64_t)(esp_timer_get_time() - t0);
                windowBytes += (uint64_t)n;
                if (!pipeline.ok()) {
                    publish("error", pipeline.error());
                    event_log::add("input: %s", pipeline.error().c_str());
                    client->stop();
                    return Fatal;
                }
                if (pipeline.redirect()) {
                    redirectTo = pipeline.location();
                    client->stop();
                    return Redirect;
                }
                if (pipeline.formatKnown() && !playing) {
                    playing = true;
                    publish("playing");
                }
                if (pipeline.takeTitleChanged()) {
                    kit::Guard g(gMutex);
                    gStatus.title = pipeline.title();
                    gStatus.streamTitle = true;
                    event_log::add("title: %s", pipeline.title().c_str());
                }
                kit::Guard g(gMutex);
                gStatus.bytes = bytes;
            }
            // While the buffer fills at the start of a stream (11 s of audio), this loop has data at once every time and nothing in it blocks: with the decoder it kept the core busy for
            // seconds, the idle task did not run and the task watchdog reset the chip (seen after about 9 s of a stream on the board). One tick, 1 ms, for every 2 KB is still 2 MB/s.
            vTaskDelay(1);
        } else {
            if (!client->connected()) break;
            if (pipeline.isPlaylist() && millis() - lastData > 1500) break;  // a playlist is short: nothing more is coming
            if (millis() - lastData > 15000) {
                publish("reconnecting", "no data for 15 seconds");
                client->stop();
                return Failed;
            }
            vTaskDelay(pdMS_TO_TICKS(5));
            waitUs += 5000;
        }
    }
    if (stillWanted(generation) && pipeline.ok()) pipeline.finish();  // the last FLAC frame
    client->stop();
    if (!stillWanted(generation)) return Stopped;
    if (pipeline.headReady() && pipeline.isPlaylist()) {
        mr::PlaylistResult list = pipeline.playlist();
        if (list.hls) {
            publish("error", "HLS streams (m3u8 with segments) are not supported");
            return Fatal;
        }
        if (list.urls.empty()) {
            publish("error", "the playlist names no stream");
            return Fatal;
        }
        redirectTo = url.resolve(list.urls[0]);
        event_log::add("playlist: %s", redirectTo.c_str());
        return Redirect;
    }
    if (!pipeline.headReady()) {
        publish("reconnecting", "the server closed the connection");
        return Failed;
    }
    long long length = pipeline.head().contentLength();
    if (length >= 0) return Ended;  // a file: it was read to its end
    publish("reconnecting", "the stream ended");
    return Failed;  // a live stream that closed: again
}

void task(void*) {
    uint32_t seen = 0;
    for (;;) {
        if (!gWanted || gGeneration == seen) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        uint32_t generation = seen = gGeneration;
        {
            kit::Guard g(gMutex);
            gStatus.title.clear();
            gStatus.streamTitle = false;
            gStatus.station.clear();
            gStatus.format.clear();
            gStatus.bytes = 0;
            gStatus.reconnects = 0;
            gStatus.title = gOverrideTitle;  // the title the control point gave; the stream's own title replaces it
            gStatus.streamTitle = false;
        }
        gFrames = 0;
        gRate = 0;
        std::string address;
        {
            kit::Guard g(gMutex);
            address = gOverrideUrl.empty() ? state::settings().inputUrl : gOverrideUrl;
        }
        bool fromControlPoint = !gOverrideUrl.empty();
        int failures = 0;
        mr::Url url;
        std::string why;
        if (!url.parse(address, &why)) {
            publish("error", why);
            gWanted = false;
            continue;
        }
        int redirects = 0;
        int backoff = 1;
        bool finishedAfter = false;
        while (stillWanted(generation)) {
            std::string redirectTo;
            Outcome o = playOnce(url, generation, redirectTo);
            if (o == Redirect) {
                std::string reason;
                if (++redirects > 6 || !url.parse(redirectTo, &reason)) {
                    publish("error", redirects > 4 ? std::string("too many redirects") : "the redirect is not usable: " + reason);
                    gWanted = false;
                }
                continue;
            }
            if (o == Fatal) {
                gWanted = false;
                break;
            }
            if (o == Ended) {
                publish("ended");
                finishedAfter = true;
                // the rest of the audio plays out, then the stream ends
                uint32_t waited = 0;
                while (stillWanted(generation) && stream::ring().size() > 0 && waited < 60000) {
                    vTaskDelay(pdMS_TO_TICKS(100));
                    waited += 100;
                }
                break;
            }
            if (o == Failed) {
                {
                    kit::Guard g(gMutex);
                    gStatus.reconnects++;
                }
                if (fromControlPoint && ++failures > 3) {  // a track that a control point chose: no endless retries
                    std::string last;
                    {
                        kit::Guard g(gMutex);
                        last = gStatus.error;
                    }
                    publish("error", last.empty() ? "the track cannot be read" : last);
                    gWanted = false;
                    break;
                }
                for (int i = 0; i < backoff * 10 && stillWanted(generation); i++) vTaskDelay(pdMS_TO_TICKS(100));
                backoff = backoff < 15 ? backoff * 2 : 15;
                continue;
            }
            break;  // stopped
        }
        if (!stillWanted(generation)) {
            stream::stop();
            publish("idle");
        } else if (gWanted) {
            stream::stop();  // ended
            gWanted = false;
            if (finishedAfter) gFinished++;
        }
    }
}

}  // namespace

void begin() {
    if (gMutex != nullptr) return;
    gMutex = xSemaphoreCreateMutex();
    gStatus.state = "idle";
    // the MP3 decoder keeps about 15 KB of its working data on the stack; the AAC decoder needs more and runs on a task of its own while an AAC stream plays (BigStack)
    xTaskCreate(task, "input", 24576, nullptr, 3, nullptr);
}

void play() {
    {
        kit::Guard g(gMutex);
        gOverrideUrl.clear();
        gOverrideTitle.clear();
    }
    gPaused = false;
    gWanted = true;
    gGeneration++;
    publish("connecting");
}

void playUrl(const std::string& url, const std::string& title) {
    {
        kit::Guard g(gMutex);
        gOverrideUrl = url;
        gOverrideTitle = title;
    }
    gPaused = false;
    gWanted = true;
    gGeneration++;
    publish("connecting");
}

void stop() {
    gPaused = false;
    gWanted = false;
    gGeneration++;
}

void pause() {
    if (gWanted) gPaused = true;
}

bool resume() {
    if (!gWanted || !gPaused) return false;
    gPaused = false;
    return true;
}

int positionSeconds() {
    int rate = gRate;
    if (rate <= 0) return 0;
    int64_t played = (int64_t)(gFrames / (uint64_t)rate) - stream::bufferedMs() / 1000;
    return played < 0 ? 0 : (int)played;
}

uint32_t finishedCount() { return gFinished; }

bool urlFromControlPoint() {
    kit::Guard g(gMutex);
    return !gOverrideUrl.empty();
}

Status status() {
    kit::Guard g(gMutex);
    Status s = gStatus;
    s.paused = gPaused;
    return s;
}

bool active() { return gWanted; }

}  // namespace input_task
