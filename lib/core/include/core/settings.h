// Settings defaults and validation.
#pragma once

#include "core/types.h"

namespace core {

Settings defaultSettings();
bool sanitizeSettings(Settings &settings);

}  // namespace core
