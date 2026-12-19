#include "input_task.h"

#include <WiFi.h>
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
Status gStatus;

void publish(const char* state, const std::string& error = std::string()) {
    kit::Guard g(gMutex);
    gStatus.state = state;
    gStatus.error = error;
    gStatus.wanted = gWanted;
}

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
    mr::InputPipeline pipeline(pipelineConfig);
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
            event_log::add("input: %s", text);
        }
        while (n > 0 && stillWanted(generation)) {
            size_t written = stream::ring().write(p, n);  // the network waits when the players have not yet taken the audio
            p += written;
            n -= written;
            if (n > 0) vTaskDelay(pdMS_TO_TICKS(10));
        }
    });

    uint8_t buffer[2048];
    uint32_t lastData = millis();
    bool playing = false;
    while (stillWanted(generation)) {
        int available = client->available();
        if (available > 0) {
            int n = client->read(buffer, available < (int)sizeof(buffer) ? available : (int)sizeof(buffer));
            if (n > 0) {
                lastData = millis();
                bytes += (uint64_t)n;
                pipeline.feed(buffer, (size_t)n);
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
                    event_log::add("title: %s", pipeline.title().c_str());
                }
                kit::Guard g(gMutex);
                gStatus.bytes = bytes;
            }
        } else {
            if (!client->connected()) break;
            if (pipeline.isPlaylist() && millis() - lastData > 1500) break;  // a playlist is short: nothing more is coming
            if (millis() - lastData > 15000) {
                publish("reconnecting", "no data for 15 seconds");
                client->stop();
                return Failed;
            }
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }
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
            gStatus.station.clear();
            gStatus.format.clear();
            gStatus.bytes = 0;
            gStatus.reconnects = 0;
        }
        mr::Url url;
        std::string why;
        if (!url.parse(state::settings().inputUrl, &why)) {
            publish("error", why);
            gWanted = false;
            continue;
        }
        int redirects = 0;
        int backoff = 1;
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
        }
    }
}

}  // namespace

void begin() {
    if (gMutex != nullptr) return;
    gMutex = xSemaphoreCreateMutex();
    gStatus.state = "idle";
    xTaskCreate(task, "input", 24576, nullptr, 3, nullptr);  // the MP3 decoder keeps about 15 KB of its working data on the stack
}

void play() {
    gWanted = true;
    gGeneration++;
    publish("connecting");
}

void stop() {
    gWanted = false;
    gGeneration++;
}

Status status() {
    kit::Guard g(gMutex);
    return gStatus;
}

bool active() { return gWanted; }

}  // namespace input_task
