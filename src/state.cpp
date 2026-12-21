#include "state.h"

#include <atomic>

#include "audio_out.h"
#include "store.h"

namespace state {

namespace {
SemaphoreHandle_t gSettingsMutex;
mr::Settings gSettings;
std::atomic<bool> gFlac{true};  // settings.flac, for the tasks of the links (they read it often)
const char* kSettingsKey = "settings";  // the settings are one JSON text under one key of the store

void loadSettings(mr::Settings& out) {
    out = mr::Settings();
    String text = store::getString(kSettingsKey, "");
    if (text.length() == 0) return;
    sp::Json json;
    if (!sp::Json::parse(text.c_str(), text.length(), json)) return;
    mr::Settings loaded;
    if (loaded.apply(json, nullptr)) out = loaded;  // a damaged or out of range value: all the defaults
}

void saveSettings(const mr::Settings& settings) { store::putString(kSettingsKey, settings.toJson(true).dump().c_str()); }

// What the audio output follows (the speaker of this device is a member of the group, later): the output, the volume and the mute of the settings.
void publishControls(const mr::Settings& s) {
    audio_out::Controls c;
    c.output = board::outputFromName(s.output.c_str());
    c.volume = s.volume;
    c.muted = s.muted;
    audio_out::setControls(c);
    gFlac = s.flac;
}
}  // namespace

void init() {
    gSettingsMutex = xSemaphoreCreateMutex();
    loadSettings(gSettings);
    publishControls(gSettings);
}

bool flacEnabled() { return gFlac; }

mr::Settings settings() {
    Guard g(gSettingsMutex);
    return gSettings;
}

bool changeSettings(const sp::Json& patch, std::string* err) {
    Guard g(gSettingsMutex);
    mr::Settings next = gSettings;
    if (!next.apply(patch, err)) return false;
    gSettings = next;
    publishControls(gSettings);
    saveSettings(gSettings);
    return true;
}

void resetSettings() {
    Guard g(gSettingsMutex);
    gSettings = mr::Settings();
    publishControls(gSettings);
}

}  // namespace state
