#pragma once

#include <string>

#include <obs-frontend-api.h>

// Thin layer over OBS' Studio Mode / transition frontend API for the main canvas, shared by the
// Transitions dock and the Main Canvas dock so the "quick transition" state exists only once.
// Everything runs on the UI thread and returns immediately (libobs animates on the graphics thread).
namespace amadeus::maintrans {

constexpr int kCut = 0, kFade = 1, kFadeBlack = 2;
extern const char *const kTypes[3];   // config ids: cut | fade | fade_black
extern const char *const kObsIds[3];  // OBS transition source ids

bool studioActive();
void setStudio(bool on);
void trigger();                       // preview -> program with the current transition
int currentType();                    // index into kTypes
int currentDuration();
bool setTypeAndDuration(int type, int durationMs);

// Fires a one-off transition of `kind`; the user's own transition is restored when it ends.
bool quick(int kind, int durationMs);
bool quickPending();

// Call from the frontend event callback (TRANSITION_STOPPED restores the user's transition).
// Returns true if state changed and views should refresh.
bool onFrontendEvent(enum obs_frontend_event event);

// Names of the current program / preview scenes ("" if none).
std::string programSceneName();
std::string previewSceneName();

} // namespace amadeus::maintrans
