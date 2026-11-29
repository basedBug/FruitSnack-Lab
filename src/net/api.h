#pragma once

#include <ArduinoJson.h>

#include "core/types.h"
#include "platform/logger.h"
#include "platform/wifi_service.h"

namespace api {

void fillDiagnostics(core::Diagnostics &diagnostics, const WifiService &wifi);

void stateToJson(JsonDocument &doc, const core::State &state);
void configToJson(JsonDocument &doc, const core::Settings &settings);
void sampleToJson(JsonArray &array, const core::Sample &sample);
void logToJson(JsonObject &object, const LogLine &line);

/// Merge the keys present in `json` into `settings`. Returns false and sets
/// `error` when a present key has the wrong type.
bool applyJsonToSettings(JsonVariantConst json, core::Settings &settings,
                         String &error);

}  // namespace api
