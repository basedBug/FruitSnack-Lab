// Settings defaults and validation.
#pragma once

#include "core/types.h"

namespace core {

Settings defaultSettings();
bool sanitizeSettings(Settings &settings);

/// Return `patched`, keeping the controller's live gains unless the patch
/// itself changes a gain. A limits or calibration save must not revert gains
/// that were applied live but not persisted yet.
Settings withLiveGains(Settings patched, const PidGains &live,
                       bool gainsInPatch);

}  // namespace core
