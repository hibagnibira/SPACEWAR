// Bomb.cpp
// Purpose: Implements the methods declared in Bomb.h.
//
// Two-stage attack: a plain white-circle projectile flies to the locked
// target, then the Light Bomb particle sequence plays there — Particle03
// growing circle (charge), Particle02 + Particle04 burst, and finally
// Game's existing explosion visuals plus supernatural_explosion.

#include "Bomb.h"
#include "Player.h"
#include "GameSettings.h"
#include <algorithm>
#include <cmath>
#include <string>

// ----------------------------------------------------------------------------
// Light Bomb assets: the Foozle Effekseer package ships no runtime, so the
// destination animation is rebuilt from its particle textures —
// Particle03 is the growing energy circle, Particle02 + Particle04 form
// the burst. All six sounds load once process-wide via a static holder,
// mirroring the GameFX asset pattern. BILINEAR filtering suits the soft
// particles; a missing file leaves id == 0 and Draw falls back.
// ----------------------------------------------------------------------------
namespace
{
    Texture2D LoadBombTexture(const char* relPath)
    {
        std::string path = relPath;
        if (!FileExists(path.c_str()))
        {
            path = std::string("../../") + relPath;
        }
        Texture2D tex = LoadTexture(path.c_str());
        SetTextureFilter(tex, TEXTURE_FILTER_BILINEAR);
        return tex;
    }

    Sound LoadBombSound(const char* relPath)
    {
        std::string path = relPath;
        if (!FileExists(path.c_str()))
        {
            path = std::string("../../") + relPath;
        }
        return LoadSound(path.c_str());
    }

    struct BombAssets
    {
        Texture2D glow;     // Particle04_bokashi_soft — halo + burst flash
        Texture2D sparkleA; // Particle02 — burst sparkles
        Texture2D ring;     // Particle03 — the growing energy circle

        Sound throwSfx;     // bomb throw.wav — launch whoosh
        Sound spellSfx;     // magic_spell.wav — cast shimmer at launch
        Sound shimmerSfx;   // magic_shimmer.wav — mid-flight sparkle
        Sound chorusSfx;    // magic_chorus.wav — arrival charge
        Sound fairySfx;     // fairy_sound.wav — arrival charge layer
        Sound explosionSfx; // supernatural_explosion.wav — finale ONLY

        BombAssets()
        {
            constexpr const char* TEX_DIR = "assets/Light Bomb/Light Bomb/Texture/";
            glow     = LoadBombTexture((std::string(TEX_DIR) + "Particle04_bokashi_soft.png").c_str());
            sparkleA = LoadBombTexture((std::string(TEX_DIR) + "Particle02.png").c_str());
            ring     = LoadBombTexture((std::string(TEX_DIR) + "Particle03.png").c_str());

            constexpr const char* SND_DIR = "assets/Light Bomb/Light Bomb/Sound/";
            throwSfx     = LoadBombSound("assets/Sound effects/enemies/bomb throw.wav");
            spellSfx     = LoadBombSound((std::string(SND_DIR) + "magic_spell.wav").c_str());
            shimmerSfx   = LoadBombSound((std::string(SND_DIR) + "magic_shimmer.wav").c_str());
            chorusSfx    = LoadBombSound((std::string(SND_DIR) + "magic_chorus.wav").c_str());
            fairySfx     = LoadBombSound((std::string(SND_DIR) + "fairy_sound.wav").c_str());
            explosionSfx = LoadBombSound((std::string(SND_DIR) + "supernatural_explosion.wav").c_str());

            if (throwSfx.frameCount     > 0) SetSfxVolume(throwSfx,     0.70f);
            if (spellSfx.frameCount     > 0) SetSfxVolume(spellSfx,     0.60f);
            if (shimmerSfx.frameCount   > 0) SetSfxVolume(shimmerSfx,   0.55f);
            if (chorusSfx.frameCount    > 0) SetSfxVolume(chorusSfx,    0.60f);
            if (fairySfx.frameCount     > 0) SetSfxVolume(fairySfx,     0.55f);
            if (explosionSfx.frameCount > 0) SetSfxVolume(explosionSfx, 0.80f);
        }
        ~BombAssets()
        {
            if (glow.id != 0)     UnloadTexture(glow);
            if (sparkleA.id != 0) UnloadTexture(sparkleA);
            if (ring.id != 0)     UnloadTexture(ring);
            if (throwSfx.frameCount     > 0) UnloadSound(throwSfx);
            if (spellSfx.frameCount     > 0) UnloadSound(spellSfx);
            if (shimmerSfx.frameCount   > 0) UnloadSound(shimmerSfx);
            if (chorusSfx.frameCount    > 0) UnloadSound(chorusSfx);
            if (fairySfx.frameCount     > 0) UnloadSound(fairySfx);
            if (explosionSfx.frameCount > 0) UnloadSound(explosionSfx);
        }
    };

    const BombAssets& GetBombAssets()
    {
        static BombAssets assets;
        return assets;
    }

    void PlayBombSound(const Sound& sfx)
    {
        if (sfx.frameCount > 0)
        {
            PlaySfx(sfx);
        }
    }

    // The ONLY detonation sound: supernatural_explosion, once per bomb.
    void PlayBombExplosionSound()
    {
        PlayBombSound(GetBombAssets().explosionSfx);
    }

    // Draws one sprite centered on pos. raylib DrawTexturePro places the
    // sprite's ORIGIN point at (dest.x, dest.y) — so dest.position IS the
    // world anchor and origin {size/2, size/2} puts the sprite's center on
    // it. Every layer may use a different size and still share the exact
    // same center — no per-layer offsets anywhere.
    void DrawBombSpriteCentered(const Texture2D& tex, Vector2 pos,
                                float sizeX, float sizeY, float rotation,
                                Color tint)
    {
        if (tex.id == 0)
        {
            return;
        }
        const Rectangle src = { 0.0f, 0.0f, static_cast<float>(tex.width),
                                static_cast<float>(tex.height) };
        const Rectangle dest = { pos.x, pos.y, sizeX, sizeY };
        const Vector2 origin = { sizeX * 0.5f, sizeY * 0.5f };
        DrawTexturePro(tex, src, dest, origin, rotation, tint);
    }
}

Bomb::Bomb(Vector2 spawnPos, Vector2 targetPos, float speed, float airTime,
           float chargeDuration, float sizeScale)
    : m_position(spawnPos)
    , m_target(targetPos)
    , m_speed(speed)
    , m_lifetimeRemaining(BOMB_LIFETIME)
    , m_phase(Phase::Flight)
    , m_phaseTimer(0.0f)
    , m_chargeDuration(chargeDuration)
    , m_sizeScale(sizeScale)
    , m_burstProgress(0.0f)
    , m_detonated(false)
    , m_finished(false)
    , m_age(0.0f)
    , m_airTime(airTime)
    , m_launchSoundPlayed(false)
    , m_shimmerPlayed(false)
    , m_warningSoundPlayed(false)
{
    // Lock the trajectory once: unit vector from spawn toward target.
    const float dx = m_target.x - spawnPos.x;
    const float dy = m_target.y - spawnPos.y;
    const float len = std::hypot(dx, dy);
    if (len > 0.0001f)
    {
        m_direction = { dx / len, dy / len };
    }
    else
    {
        m_direction = { 0.0f, 0.0f }; // degenerate: already at target
        m_position = m_target;
        m_phase = Phase::Charge;
        m_phaseTimer = m_chargeDuration;
    }
}

void Bomb::Update(float dt)
{
    if (dt <= 0.0f || m_finished) return;

    // Launch cue: bomb throw + magic_spell fire once on the first update.
    if (!m_launchSoundPlayed)
    {
        m_launchSoundPlayed = true;
        PlayBombSound(GetBombAssets().throwSfx);
        PlayBombSound(GetBombAssets().spellSfx);
    }
    m_age += dt;

    switch (m_phase)
    {
    case Phase::Flight:
    {
        m_lifetimeRemaining -= dt;
        if (m_lifetimeRemaining <= 0.0f)
        {
            m_finished = true; // safety expiry — never reaches target
            return;
        }

        // Fused bomb (Wave 3): air time ran out mid-flight — the
        // detonation sequence starts right here instead of at the target.
        if (m_airTime > 0.0f && m_age >= m_airTime)
        {
            m_target = m_position;
            m_phase = Phase::Charge;
            m_phaseTimer = m_chargeDuration;
            if (!m_warningSoundPlayed)
            {
                m_warningSoundPlayed = true;
                PlayBombSound(GetBombAssets().chorusSfx);
                PlayBombSound(GetBombAssets().fairySfx);
            }
            return;
        }

        // Mid-flight sparkle cue: magic_shimmer once, ~0.4s after launch.
        if (!m_shimmerPlayed && m_age >= 0.4f)
        {
            m_shimmerPlayed = true;
            PlayBombSound(GetBombAssets().shimmerSfx);
        }

        // Distance still to travel; if this step reaches/passes the
        // target, land exactly on it and begin the charge phase.
        const float remaining = std::hypot(m_target.x - m_position.x,
                                           m_target.y - m_position.y);
        const float step = m_speed * dt;
        if (step >= remaining)
        {
            m_position = m_target;
            m_phase = Phase::Charge;
            m_phaseTimer = m_chargeDuration;
            // Arrival cue: chorus + fairy layer once, as the circle
            // starts growing at the destination.
            if (!m_warningSoundPlayed)
            {
                m_warningSoundPlayed = true;
                PlayBombSound(GetBombAssets().chorusSfx);
                PlayBombSound(GetBombAssets().fairySfx);
            }
            return;
        }

        m_position.x += m_direction.x * step;
        m_position.y += m_direction.y * step;
        break;
    }

    case Phase::Charge:
        m_phaseTimer -= dt;
        if (m_phaseTimer <= 0.0f)
        {
            m_phase = Phase::Burst;
            m_phaseTimer = BOMB_BURST_DURATION;
            m_burstProgress = 0.0f;
        }
        break;

    case Phase::Burst:
        m_phaseTimer -= dt;
        m_burstProgress = 1.0f - std::max(0.0f, m_phaseTimer) / BOMB_BURST_DURATION;
        if (m_phaseTimer <= 0.0f)
        {
            // Finale: the particle animation is done — flag the event so
            // Game spawns the existing explosion visuals + blast damage
            // exactly once, and play supernatural_explosion here so the
            // sound lands on the same frame as the visual handoff.
            m_detonated = true;
            m_finished = true;
            PlayBombExplosionSound();
        }
        break;
    }
}

void Bomb::DrawChargingBomb(float grow) const
{
    const BombAssets& assets = GetBombAssets();

    // Missing textures -> minimal fallback so the sequence stays visible.
    if (assets.ring.id == 0)
    {
        DrawCircleV(m_target, (20.0f + 40.0f * grow) * m_sizeScale, Fade(WHITE, 0.5f));
        return;
    }

    // All three Light Bomb layers share m_target as the EXACT same center
    // and zero rotation — they are stacked sprites of one effect, not
    // independent particles, so nothing is ever offset from the origin.
    // Layer 1: Particle03 — the growing energy circle (foundation).
    const float ringSize = BOMB_RADIUS * m_sizeScale * (9.0f + 9.0f * grow);
    DrawBombSpriteCentered(assets.ring, m_target, ringSize, ringSize, 0.0f,
        Color{ 255, 255, 255, 235 });

    // Layer 2: Particle02 rendered directly above Particle03, same center.
    const float sparkSize = BOMB_RADIUS * m_sizeScale * (7.0f + 7.0f * grow);
    DrawBombSpriteCentered(assets.sparkleA, m_target, sparkSize, sparkSize,
        0.0f, Fade(Color{ 255, 245, 210, 255 }, 0.85f));

    // Layer 3: Particle04_bokashi_soft over both — soft wash on top.
    const float glowSize = BOMB_RADIUS * m_sizeScale * (14.0f + 10.0f * grow);
    DrawBombSpriteCentered(assets.glow, m_target, glowSize, glowSize, 0.0f,
        Fade(Color{ 255, 230, 150, 255 }, 0.22f + 0.30f * grow));
}

void Bomb::DrawBurst(float progress) const
{
    const BombAssets& assets = GetBombAssets();
    const float fade = 1.0f - progress;
    const float swell = 1.0f + 1.6f * progress;

    if (assets.glow.id == 0 || assets.sparkleA.id == 0 || assets.ring.id == 0)
    {
        const float radius = BOMB_EXPLOSION_RADIUS * m_sizeScale * (0.25f + 0.75f * progress);
        DrawCircleV(m_target, radius, Fade(ORANGE, 0.55f * fade));
        DrawCircleV(m_target, radius * 0.55f, Fade(YELLOW, 0.70f * fade));
        DrawCircleLinesV(m_target, radius, Fade(WHITE, 0.80f * fade));
        return;
    }

    // The burst keeps the SAME stacked-layer composition — all three
    // textures stay centered on m_target, swelling and dissolving
    // together as one unified blast before the Fighter Destruction
    // finale takes over at the identical position.
    // Layer 1: Particle03 — expanding ring.
    const float ringSize = BOMB_RADIUS * m_sizeScale * 18.0f * swell;
    DrawBombSpriteCentered(assets.ring, m_target, ringSize, ringSize, 0.0f,
        Fade(Color{ 255, 255, 255, 255 }, 0.85f * fade));

    // Layer 2: Particle02 directly above, same center.
    const float sparkSize = BOMB_RADIUS * m_sizeScale * 14.0f * swell;
    DrawBombSpriteCentered(assets.sparkleA, m_target, sparkSize, sparkSize,
        0.0f, Fade(Color{ 255, 245, 210, 255 }, 0.80f * fade));

    // Layer 3: Particle04_bokashi_soft flash on top.
    const float flashSize = BOMB_EXPLOSION_RADIUS * m_sizeScale * (1.2f + 3.2f * progress);
    DrawBombSpriteCentered(assets.glow, m_target, flashSize, flashSize, 0.0f,
        Fade(Color{ 255, 240, 180, 255 }, 0.90f * fade));
}

void Bomb::Draw() const
{
    switch (m_phase)
    {
    case Phase::Flight:
        // Stage 1: the travelling projectile is a plain WHITE CIRCLE —
        // no Light Bomb textures on the projectile itself.
        DrawCircleV(m_position, BOMB_RADIUS * m_sizeScale, WHITE);
        break;

    case Phase::Charge:
    {
        // Stage 2a: Particle03 growing circle at the destination.
        const float grow = 1.0f - (m_phaseTimer / m_chargeDuration);
        DrawChargingBomb(std::min(1.0f, grow));
        break;
    }

    case Phase::Burst:
        // Stage 2b: Particle02 + Particle04 explosion burst.
        DrawBurst(m_burstProgress);
        break;
    }
}

bool Bomb::IsFinished() const
{
    return m_finished;
}

bool Bomb::ConsumeDetonation(Vector2& outBlastCenter)
{
    const bool detonated = m_detonated;
    m_detonated = false;
    if (detonated)
    {
        outBlastCenter = m_target;
    }
    return detonated;
}

float Bomb::BlastRadius() const
{
    return BOMB_EXPLOSION_RADIUS * m_sizeScale;
}

bool Bomb::IsInsideBlast(Vector2 worldPos) const
{
    const float dx = worldPos.x - m_target.x;
    const float dy = worldPos.y - m_target.y;
    return std::hypot(dx, dy) <= BOMB_EXPLOSION_RADIUS * m_sizeScale;
}

bool Bomb::WithinRadius(Vector2 worldPos, float radius) const
{
    const float dx = worldPos.x - m_position.x;
    const float dy = worldPos.y - m_position.y;
    return std::hypot(dx, dy) <= radius;
}

void Bomb::Destroy()
{
    m_finished = true;
}

void Bomb::ApplyBlastToPlayer(Player& player) const
{
    // All active shields are consulted: the stone bubble blocks every
    // direction, the E-shield and boost shield block their covered arcs.
    // The bomb's locked travel direction feeds the directional checks,
    // so rear-hemisphere blasts still hurt while covered ones are absorbed.
    if (!player.ShieldBlocksThreat(m_direction))
    {
        player.TakeDamage(BOMB_EXPLOSION_DAMAGE);
    }
}
