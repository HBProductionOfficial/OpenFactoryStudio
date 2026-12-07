#pragma once

namespace OFS {
class ControlRegistry;
}

namespace OFS::Mugen {

void registerMugenControls(ControlRegistry& registry);
// The description of a panel field that has no caption of its own, or nullptr.
const char* mugenFieldTip(const char* id);

} // namespace OFS::Mugen
