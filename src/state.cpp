#include "state.h"

#include <atomic>

#include "audio_out.h"
#include "store.h"

namespace state {

namespace {
SemaphoreHandle_t gSettingsMutex;
mr::Settings gSettings;
std::atomic<bool> gVisualizer{true};  // settings.visualizer
std::atomic<bool> gFlac{true};  // settings.flac, for the tasks of the links (they read it often)
const char* kSettingsKey = "settings";  // the settings are one JSON text under one key of the store

// The stations of internet radio are not in the one string of the settings (the flash takes 4000 bytes in a string at most): the number under "stn", every station as a
// small JSON text under "st0", "st1" ...
const char* kStationCountKey = "stn";
std::string gSavedStations;  // what is in the flash now, so that a change of the volume does not write the stations again

String stationKey(size_t i) { return String("st") + String((unsigned)i); }

std::string stationsText(const mr::Settings& s) {
    std::string text;
    for (const mr::Station& st : s.stations) {
        sp::Json e = sp::Json::object();
        e.set("name", sp::Json::string(st.name));
        e.set("url", sp::Json::string(st.url));
        text += e.dump() + "\n";
    }
    return text;
}

void loadStations(mr::Settings& settings) {
    int count = store::getString(kStationCountKey, "0").toInt();
    if (count <= 0 || count > (int)mr::kMaxStations) return;
    sp::Json list = sp::Json::array();
    for (int i = 0; i < count; i++) {
        String text = store::getString(stationKey((size_t)i).c_str(), "");
        sp::Json e;
        if (text.length() == 0 || !sp::Json::parse(text.c_str(), text.length(), e)) continue;  // a damaged one is dropped, the others stay
        list.push(e);
    }
    sp::Json patch = sp::Json::object();
    patch.set("stations", list);
    mr::Settings with = settings;
    if (with.apply(patch, nullptr)) settings = with;
}

void saveStations(const mr::Settings& settings) {
    std::string now = stationsText(settings);
    if (now == gSavedStations) return;
    gSavedStations = now;
    for (size_t i = 0; i < settings.stations.size(); i++) {
        sp::Json e = sp::Json::object();
        e.set("name", sp::Json::string(settings.stations[i].name));
        e.set("url", sp::Json::string(settings.stations[i].url));
        store::putString(stationKey(i).c_str(), String(e.dump().c_str()));
    }
    for (size_t i = settings.stations.size(); i < mr::kMaxStations; i++) store::remove(stationKey(i).c_str());
    store::putString(kStationCountKey, String((unsigned)settings.stations.size()));
}

void loadSettings(mr::Settings& out) {
    out = mr::Settings();
    String text = store::getString(kSettingsKey, "");
    if (text.length() != 0) {
        sp::Json json;
        mr::Settings loaded;
        if (sp::Json::parse(text.c_str(), text.length(), json) && loaded.apply(json, nullptr)) out = loaded;  // a damaged or out of range value: all the defaults
    }
    loadStations(out);
    gSavedStations = stationsText(out);
}

void saveSettings(const mr::Settings& settings) {
    store::putString(kSettingsKey, settings.toJson(true, false).dump().c_str());
    saveStations(settings);
}

// What the audio output follows (the speaker of this device is a member of the group, later): the output, the volume and the mute of the settings.
void publishControls(const mr::Settings& s) {
    audio_out::Controls c;
    c.output = board::outputFromName(s.output.c_str());
    c.volume = s.volume;
    c.muted = s.muted;
    audio_out::setControls(c);
    gFlac = s.flac;
    gVisualizer = s.visualizer;
}
}  // namespace

void init() {
    gSettingsMutex = xSemaphoreCreateMutex();
    loadSettings(gSettings);
    publishControls(gSettings);
}

bool flacEnabled() { return gFlac; }

bool visualizerEnabled() { return gVisualizer; }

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
