// ----------------------------------------------------------------------------
// MusicDirector.h — session background-music switcher
//
// Owns the two looping Music streams ("menus music.wav" and
// "gameplay music.wav") and switches between them with a short
// crossfade. Game calls SetTrack() once per frame with the screen it
// is showing and Update() pumps both streams — the director decides
// everything else: which stream plays, fade levels, live volume
// scaling from GetGameSettings().musicVolume, and unload on exit.
// Only one logical track is ever active; during a switch both streams
// run briefly so the fade never clicks or overlaps permanently.
// ----------------------------------------------------------------------------
#pragma once

#include "raylib.h"

// Background-music switcher: owns the menu/gameplay loops
// and crossfades between them.
class MusicDirector
{
public:
    // The two background beds. None = silence (unused today — every
    // screen maps to one of the two).
    enum class Track
    {
        None,
        Menu,
        Gameplay
    };

private:
    Music m_menu{};
    Music m_gameplay{};
    bool  m_menuReady = false;
    bool  m_gameplayReady = false;

    Track m_track = Track::None;   // last requested track
    float m_menuLevel = 0.0f;      // 0..1 fade position
    float m_gameplayLevel = 0.0f;
    bool  m_menuPlaying = false;
    bool  m_gameplayPlaying = false;

    void LoadAssets();
    void ApplyVolumes();

public:
    MusicDirector();
    ~MusicDirector();

    // Request the track for the current screen. Cheap and idempotent —
    // safe to call every frame; repeats are ignored.
    void SetTrack(Track track);

    // Advance fades and pump both streams. Call once per frame.
    void Update(float dt);
};
