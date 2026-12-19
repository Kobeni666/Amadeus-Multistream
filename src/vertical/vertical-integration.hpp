#pragma once

#include <string>

#include <obs-frontend-api.h>

#include "config/config-types.hpp"

namespace amadeus::vertical {

// Glue between the vertical canvas and OBS (frontend events, scene collection save/load,
// multistream video provider). Everything runs on the UI thread.

void init();     // module load: hotkeys, save callback, video provider, busy check
void shutdown(); // exit/unload: outputs -> engine (idempotent)

// Frontend events relevant to the vertical canvas. Call for every event.
void onFrontendEvent(enum obs_frontend_event event);

// Canvas on/off from the UI; persists `vertical.enabled` in the active profile.
bool setEnabled(bool enabled, std::string &error);

// Saves new canvas settings in the active profile and applies them (restarts the canvas if
// size/fps changed; refused while an output is running).
bool applySettings(const VerticalCanvas &cfg, std::string &error);

// Studio mode (Edit/Program) and default transition of the vertical canvas; persisted in the profile.
void setStudioMode(bool on);
void setTransition(const TransitionSettings &t);

// Switches to the vertical scene linked to the current main program scene (if any).
void applyLinkedToProgram();

} // namespace amadeus::vertical
