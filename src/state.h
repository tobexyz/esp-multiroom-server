// The state that the tasks share: the settings.
#pragma once
#include <Arduino.h>

#include <string>

#include "kit_guard.h"
#include "settings.h"

namespace state {

using Guard = kit::Guard;

void init();

mr::Settings settings();
/// settings.flac, cheap to ask (the links ask before each step).
bool flacEnabled();
/// Validates, applies and stores the change. @return false with the reason in err
bool changeSettings(const sp::Json& patch, std::string* err);
void resetSettings();

}  // namespace state
