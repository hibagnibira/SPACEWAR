// ----------------------------------------------------------------------------
// GameSettings.cpp — session-wide applied settings (see GameSettings.h)
// ----------------------------------------------------------------------------
#include "GameSettings.h"

#include <algorithm>
#include <unordered_map>

GameSettings& GetGameSettings()
{
    static GameSettings settings;
    return settings;
}

namespace
{
    // Authored base volume per loaded Sound, keyed by the address of the
    // stored Sound object (members/statics — stable for the process
    // lifetime). raylib bakes volume into the sound buffer, so scaling
    // has to re-issue SetSoundVolume from the recorded base each time.
    std::unordered_map<const Sound*, float> s_baseVolume;
}

void SetSfxVolume(const Sound& sound, float volume)
{
    s_baseVolume[&sound] = volume;
    SetSoundVolume(sound,
        std::clamp(volume * GetGameSettings().sfxVolume, 0.0f, 1.0f));
}

void PlaySfx(const Sound& sound)
{
    if (sound.frameCount <= 0) return;

    float base = 1.0f; // unregistered sounds keep raylib's default level
    const auto it = s_baseVolume.find(&sound);
    if (it != s_baseVolume.end()) base = it->second;

    SetSoundVolume(sound,
        std::clamp(base * GetGameSettings().sfxVolume, 0.0f, 1.0f));
    PlaySound(sound);
}
