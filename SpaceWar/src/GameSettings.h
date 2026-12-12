// ----------------------------------------------------------------------------
// GameSettings.h — session-wide applied settings (see GameSettings.cpp)
//
// Single source of truth for the values committed by the Main Menu
// OPTIONS panel. Settings are session-only: nothing is written to disk,
// so every launch starts from the defaults below. The struct exposes
// plain public fields — callers read/write them directly; there are no
// getters/setters by design.
// ----------------------------------------------------------------------------
#pragma once

#include "raylib.h"

// Applied session settings — plain fields by design; the
// Options panel commits values here.
struct GameSettings
{
    // Applied audio volumes as linear multipliers (1.0 = 100%).
    float musicVolume = 1.0f;
    float sfxVolume   = 1.0f;
};

// Process-wide applied settings. Constructed lazily on first use — always
// after InitWindow, so the display fields can read the real window state.
GameSettings& GetGameSettings();

// Drop-in replacement for raylib's SetSoundVolume used at SFX load time.
// It records the authored base volume and immediately applies the
// current SFX scale, so every registered sound keeps its relative mix
// when the OPTIONS slider changes.
void SetSfxVolume(const Sound& sound, float volume);

// Plays a sound effect at its authored base volume scaled by the APPLIED
// sfx volume. Only use for one-shot SFX — music streams are scaled by
// Player through GetGameSettings().musicVolume instead.
void PlaySfx(const Sound& sound);
