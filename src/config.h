#pragma once

#include <string>

namespace drivingoverhaul {

// The INI wiring: the schema of every persisted setting, and the load/save/reset
// path around src/settings.cpp. Kept out of the plugin shell so the schema can be
// read as a list rather than looked for across a file.
void loadConfig();
void saveConfig();
void resetConfig();

// Re-applies the designed placement values, then resolves the pad bindings the
// player already has (they win over the defaults).
void applyDevPlacementDefaults();
void resolvePadBindingAtomics();

// Names used by the dev_<slot>_<axis>_<style> keys: a readout's stable name.
const char* devSlotName(int slot);
int devSlotFromName(const std::string& name);

}  // namespace drivingoverhaul
