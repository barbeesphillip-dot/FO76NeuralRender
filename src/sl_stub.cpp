// Used when building without the Streamline SDK: diagnostics still work.
#include "common.h"

namespace nr::sl_bridge {
bool PreDeviceInit() { Log("Built without Streamline - DLSS checks skipped"); return false; }
void OnDevice(ID3D11Device*) {}
}
