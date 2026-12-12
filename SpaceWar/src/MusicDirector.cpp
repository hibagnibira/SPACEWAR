// ----------------------------------------------------------------------------
// MusicDirector.cpp — session background-music switcher (see header)
// ----------------------------------------------------------------------------
#include "MusicDirector.h"

#include "AssetLoader.h"
#include "GameSettings.h"

#include <algorithm>

namespace
{
    // Crossfade duration for track switches — long enough to read as a
    // smooth hand-off, short enough that menus/gameplay never feel laggy.
    constexpr float FADE_SECONDS = 1.0f;

    // Base stream levels before the user's MUSIC VOLUME setting — kept
    // in the same range as the player's engine/alarm beds (~0.35-0.55)
    // so the score sits under gameplay without masking SFX.
    constexpr float MENU_BASE_VOLUME = 0.40f;
    constexpr float GAMEPLAY_BASE_VOLUME = 0.42f;
}

MusicDirector::MusicDirector()
{
    LoadAssets();
}

MusicDirector::~MusicDirector()
{
    if (m_menuPlaying)     StopMusicStream(m_menu);
    if (m_gameplayPlaying) StopMusicStream(m_gameplay);
    if (m_menuReady)       UnloadMusicStream(m_menu);
    if (m_gameplayReady)   UnloadMusicStream(m_gameplay);
}

void MusicDirector::LoadAssets()
{
    m_menu     = AssetLoader::TryLoadMusic("game music/menus music.wav");
    m_gameplay = AssetLoader::TryLoadMusic("game music/gameplay music.wav");
    m_menuReady     = m_menu.stream.sampleRate > 0;
    m_gameplayReady = m_gameplay.stream.sampleRate > 0;
    m_menu.looping     = true;
    m_gameplay.looping = true;
}

void MusicDirector::SetTrack(Track track)
{
    m_track = track;
}

void MusicDirector::ApplyVolumes()
{
    const float user = GetGameSettings().musicVolume;
    if (m_menuReady)
    {
        SetMusicVolume(m_menu,
            MENU_BASE_VOLUME * m_menuLevel * user);
    }
    if (m_gameplayReady)
    {
        SetMusicVolume(m_gameplay,
            GAMEPLAY_BASE_VOLUME * m_gameplayLevel * user);
    }
}

void MusicDirector::Update(float dt)
{
    if (dt <= 0.0f) return;

    const float step = dt / FADE_SECONDS;
    const float menuTarget =
        (m_track == Track::Menu) ? 1.0f : 0.0f;
    const float gameplayTarget =
        (m_track == Track::Gameplay) ? 1.0f : 0.0f;

    auto fade = [&](float& level, float target)
    {
        if (level < target) level = std::min(target, level + step);
        else                level = std::max(target, level - step);
    };
    fade(m_menuLevel, menuTarget);
    fade(m_gameplayLevel, gameplayTarget);

    // Start streams lazily as their fade rises from silence; stop them
    // once fully faded out so nothing keeps decoding in the background.
    if (m_menuReady && !m_menuPlaying && m_menuLevel > 0.0f)
    {
        PlayMusicStream(m_menu);
        m_menuPlaying = true;
    }
    if (m_gameplayReady && !m_gameplayPlaying && m_gameplayLevel > 0.0f)
    {
        PlayMusicStream(m_gameplay);
        m_gameplayPlaying = true;
    }
    if (m_menuPlaying && m_menuLevel <= 0.0f)
    {
        StopMusicStream(m_menu);
        m_menuPlaying = false;
    }
    if (m_gameplayPlaying && m_gameplayLevel <= 0.0f)
    {
        StopMusicStream(m_gameplay);
        m_gameplayPlaying = false;
    }

    ApplyVolumes();

    if (m_menuPlaying)     UpdateMusicStream(m_menu);
    if (m_gameplayPlaying) UpdateMusicStream(m_gameplay);
}
