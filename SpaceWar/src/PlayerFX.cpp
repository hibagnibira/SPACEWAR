// ============================================================================
// File: PlayerFX.cpp
// Description: Visual-effects methods of the Player class — critical-health
//              emergency FX, death explosion, and respawn materialization.
//              Split from Player.cpp to keep core movement/combat logic
//              readable; all state remains private in Player.h.
// ============================================================================

#include "Player.h"
#include <algorithm>
#include <cmath>

// ----------------------------------------------------------------------------
// IsCriticalHealth
// Single source of truth for the critical-health state: alive, not dead,
// and health at or below the threshold (but above zero).
// ----------------------------------------------------------------------------
bool Player::IsCriticalHealth() const
{
    return !m_isDead && m_health > 0.0f && m_health <= CRITICAL_HEALTH_THRESHOLD;
}

// ----------------------------------------------------------------------------
// CriticalIntensity
// Maps health onto a 0..1 severity ramp across the critical band:
//   health = 10% -> 0.0 (effect just begins)
//   health =  2% -> 1.0 (maximum urgency)
// Linear between, and always 0 outside the critical state so camera,
// heartbeat, and slowdown all share one consistent intensity value.
// ----------------------------------------------------------------------------
float Player::CriticalIntensity() const
{
    if (!IsCriticalHealth())
    {
        return 0.0f;
    }
    constexpr float INTENSITY_FLOOR = 2.0f; // health % where max urgency hits
    const float t = (CRITICAL_HEALTH_THRESHOLD - m_health) /
                    (CRITICAL_HEALTH_THRESHOLD - INTENSITY_FLOOR);
    return std::min(1.0f, std::max(0.0f, t));
}

// ----------------------------------------------------------------------------
// EmergencyPulse
// Irregular warning rhythm for the critical state: three sine waves at
// mutually incommensurate frequencies are summed; only when the sum
// crosses a threshold does a smooth blip fire. The result is occasional,
// unpredictable-feeling warning pulses — emergency systems alerting the
// pilot — instead of the old metronomic heartbeat.
// Returns 0..1; callers scale it by CriticalIntensity() for severity.
// ----------------------------------------------------------------------------
float Player::EmergencyPulse() const
{
    const float t = m_criticalFXTimer;
    const float raw = std::sin(t * 1.9f) +
                      std::sin(t * 0.83f + 2.1f) +
                      std::sin(t * 3.7f + 4.2f);   // range -3..3
    const float over = std::max(0.0f, (raw - 1.35f) / 1.65f); // sparse blips
    return over * over * (3.0f - 2.0f * over);                 // smoothstep
}

// ----------------------------------------------------------------------------
// DrawCriticalHealthFX
// Catastrophic system-failure atmosphere, driven by m_criticalFXTimer:
//  - Emergency glow: a baseline dark-red wash whose intensity scales with
//    CriticalIntensity() (health -> 0%), plus occasional irregular warning
//    blips from EmergencyPulse() — no heartbeat rhythm.
//  - Edge vignette: dark red bands pulsing around the screen edges; the
//    center stays clear so gameplay remains readable.
//  - Interference: rare thin scanlines flicker during warning blips —
//    subtle system-glitch flavor, never overwhelming.
// The timer only advances while IsCriticalHealth() is true and resets
// otherwise — effects start/stop exactly with the health state.
// All drawing is screen-space; the HUD renders afterwards, unaffected.
// ----------------------------------------------------------------------------
void Player::DrawCriticalHealthFX() const
{
    if (!IsCriticalHealth())
    {
        return;
    }

    const float intensity = CriticalIntensity(); // 0 @10% -> 1 @2%
    const float warn = EmergencyPulse();         // irregular 0..1 blips

    // Combined alert level: baseline grows as health falls; warning
    // blips spike it briefly on top.
    const float alert = std::min(1.0f,
        0.15f + 0.55f * intensity + warn * (0.30f + 0.45f * intensity));

    const int screenW = GetScreenWidth();
    const int screenH = GetScreenHeight();

    // 1) Full-screen dark-red wash
    const int washAlpha = static_cast<int>(alert * 105.0f); // peak ~41%
    if (washAlpha > 0)
    {
        DrawRectangle(0, 0, screenW, screenH,
                      Color{ 28, 0, 0, static_cast<unsigned char>(washAlpha) });
    }

    // 2) Vignette: concentric border bands, strongest at the screen edge,
    //    fading inward. Alpha rides the same alert level so edges flare
    //    with each warning blip. 5 bands x 4 edges = 20 cheap quads.
    const int bandAlpha = static_cast<int>(alert * 120.0f); // peak ~47%
    if (bandAlpha > 0)
    {
        constexpr int BANDS = 5;
        constexpr int BAND_THICK = 26;
        constexpr int BAND_STEP = 24;
        for (int i = 0; i < BANDS; ++i)
        {
            const int a = bandAlpha * (BANDS - i) / BANDS;
            if (a <= 0) continue;
            const Color bandCol = Color{ 10, 0, 0, static_cast<unsigned char>(a) };
            const int inset = i * BAND_STEP;
            const int x = inset;
            const int y = inset;
            const int w = screenW - inset * 2;
            const int h = screenH - inset * 2;
            DrawRectangle(x, y, w, BAND_THICK, bandCol);
            DrawRectangle(x, y + h - BAND_THICK, w, BAND_THICK, bandCol);
            DrawRectangle(x, y, BAND_THICK, h, bandCol);
            DrawRectangle(x + w - BAND_THICK, y, BAND_THICK, h, bandCol);
        }
    }

    // 3) Interference: during strong warning blips, a few thin red
    //    scanlines flicker at pseudo-random heights — system-glitch
    //    flavor kept deliberately subtle.
    if (warn > 0.45f)
    {
        const float flicker = warn * (0.4f + 0.6f * intensity);
        for (int i = 0; i < 4; ++i)
        {
            // Deterministic pseudo-random line positions from the FX clock
            const float fy = 0.5f + 0.5f * std::sin(m_criticalFXTimer * (6.0f + i * 1.9f) + i * 2.4f);
            const int y = static_cast<int>(fy * screenH);
            const int a = static_cast<int>(flicker * 55.0f);
            if (a > 0)
            {
                DrawRectangle(0, y, screenW, 2,
                              Color{ 255, 30, 30, static_cast<unsigned char>(a) });
            }
        }
    }
}

// ----------------------------------------------------------------------------
// SpawnExplosion
// Fills the fixed particle pool once, at the moment of death. Two groups:
// fast bright fire particles and slower grey smoke/debris. No allocation.
// ----------------------------------------------------------------------------
void Player::SpawnExplosion()
{
    m_explosionCount = EXPLOSION_PARTICLE_COUNT;
    m_explosionFlashTimer = 0.18f; // initial cyan/purple energy burst
    m_shockwaveTimer = 0.18f;      // ring fires just after the burst peaks
    m_shockwaveAge = -1.0f;        // <0 = ring not started yet

    // Energy palette: cyan + purple dominate, white only as a rare accent —
    // deliberately avoids the classic orange fireball look.
    static const Color energyColors[] = {
        { 90, 225, 255, 255 },   // bright cyan
        { 90, 225, 255, 255 },
        { 175, 95, 255, 255 },   // violet
        { 175, 95, 255, 255 },
        { 150, 205, 255, 255 },  // ice blue
        { 255, 255, 255, 255 }   // rare white-hot accent
    };
    constexpr int energyColorCount = sizeof(energyColors) / sizeof(energyColors[0]);

    // Debris palette: dim hull fragments — darker purple + steel tones so
    // they read as ship wreckage rather than energy.
    static const Color debrisColors[] = {
        { 115, 65, 150, 255 },   // dark violet hull plate
        { 125, 135, 155, 255 },  // scorched steel
        { 90, 55, 120, 255 }     // deep purple fragment
    };
    constexpr int debrisColorCount = sizeof(debrisColors) / sizeof(debrisColors[0]);

    constexpr int DEBRIS_COUNT = 12; // last N particles are tumbling fragments

    for (int i = 0; i < m_explosionCount; ++i)
    {
        ExplosionParticle& p = m_explosion[i];
        p.position = m_position;
        p.debris = (i >= m_explosionCount - DEBRIS_COUNT);

        const float angle = GetRandomValue(0, 360) * (PI / 180.0f);

        if (p.debris)
        {
            // Heavy fragments: slower, longer-lived, larger, tumble freely
            const float speed = 60.0f + GetRandomValue(0, 12000) / 100.0f; // 60-180 px/s
            p.velocity = { std::cos(angle) * speed, std::sin(angle) * speed };
            p.maxLife = 0.8f + GetRandomValue(0, 500) / 1000.0f;  // 0.8-1.3 s
            p.size = 3.0f + GetRandomValue(0, 40) / 10.0f;        // 3-7 px
            p.color = debrisColors[GetRandomValue(0, debrisColorCount - 1)];
        }
        else
        {
            // Energy motes: fast, short-lived, small, cyan/purple/white
            const float speed = 150.0f + GetRandomValue(0, 27000) / 100.0f; // 150-420 px/s
            p.velocity = { std::cos(angle) * speed, std::sin(angle) * speed };
            p.maxLife = 0.30f + GetRandomValue(0, 400) / 1000.0f; // 0.3-0.7 s
            p.size = 1.5f + GetRandomValue(0, 25) / 10.0f;        // 1.5-4 px
            p.color = energyColors[GetRandomValue(0, energyColorCount - 1)];
        }

        p.life = p.maxLife;
        p.rotation = GetRandomValue(0, 360) * (PI / 180.0f);
        p.spin = (GetRandomValue(0, 200) - 100) / 25.0f;
    }
}

// ----------------------------------------------------------------------------
// UpdateExplosion
// Integrates particles with drag and ages the flash. Runs every frame,
// including while dead, so the animation finishes naturally.
// ----------------------------------------------------------------------------
void Player::UpdateExplosion(float dt)
{
    if (m_explosionFlashTimer > 0.0f)
    {
        m_explosionFlashTimer -= dt;
    }

    // Shockwave ring: waits out its delay, then ages for its 0.55s run.
    if (m_shockwaveTimer > 0.0f)
    {
        m_shockwaveTimer -= dt;
        if (m_shockwaveTimer <= 0.0f)
        {
            m_shockwaveAge = 0.0f;
        }
    }
    else if (m_shockwaveAge >= 0.0f)
    {
        m_shockwaveAge += dt;
    }

    for (int i = 0; i < m_explosionCount; ++i)
    {
        ExplosionParticle& p = m_explosion[i];
        if (p.life <= 0.0f)
        {
            continue;
        }

        p.life -= dt;
        p.position.x += p.velocity.x * dt;
        p.position.y += p.velocity.y * dt;
        p.rotation += p.spin * dt;

        // Exponential-ish drag keeps smoke drifting and fire slowing down
        const float drag = 1.0f - 2.2f * dt;
        p.velocity.x *= drag;
        p.velocity.y *= drag;
    }
}

// ----------------------------------------------------------------------------
// DrawExplosion
// Renders the expanding flash then all live particles with alpha fade.
// World-space: inherits the camera transform from Game's BeginMode2D.
// ----------------------------------------------------------------------------
void Player::DrawExplosion() const
{
    // Initial energy burst: cyan->purple flash, brief and bright — the
    // ship's reactor dying, not a fireball.
    if (m_explosionFlashTimer > 0.0f)
    {
        const float t = 1.0f - (m_explosionFlashTimer / 0.18f); // 0 -> 1
        const float radius = 10.0f + t * 105.0f;

        // Color lerps cyan -> violet as the burst expands
        const Color burst = {
            static_cast<unsigned char>(90.0f + (175.0f - 90.0f) * t),
            static_cast<unsigned char>(225.0f + (95.0f - 225.0f) * t),
            static_cast<unsigned char>(255.0f + (255.0f - 255.0f) * t),
            static_cast<unsigned char>(230.0f * (1.0f - t)) };
        DrawCircleV(m_position, radius, burst);

        // White-hot core, only during the first half of the flash
        if (t < 0.5f)
        {
            const float coreT = t / 0.5f;
            DrawCircleV(m_position, radius * (1.0f - coreT * 0.6f),
                        Fade(WHITE, (1.0f - coreT) * 0.67f));
        }
    }

    // Final energy shockwave: delayed ring expanding outward and fading.
    // Two offset rings (cyan outer, violet inner) give it a plasma edge.
    if (m_shockwaveAge >= 0.0f && m_shockwaveAge < 0.55f)
    {
        const float t = m_shockwaveAge / 0.55f; // 0 -> 1
        const float radius = 24.0f + t * 150.0f;
        const unsigned char cyanA = static_cast<unsigned char>(170.0f * (1.0f - t));
        const unsigned char violetA = static_cast<unsigned char>(120.0f * (1.0f - t));
        DrawCircleLinesV(m_position, radius, Color{ 90, 225, 255, cyanA });
        DrawCircleLinesV(m_position, radius * 0.82f, Color{ 175, 95, 255, violetA });
    }

    for (int i = 0; i < m_explosionCount; ++i)
    {
        const ExplosionParticle& p = m_explosion[i];
        if (p.life <= 0.0f)
        {
            continue;
        }

        const float frac = p.life / p.maxLife; // 1 -> 0

        if (p.debris)
        {
            // Tumbling hull fragment: rotated rectangle that shrinks and
            // dims as it flies — reads as wreckage, not energy.
            const float size = p.size * (0.4f + 0.6f * frac);
            DrawRectanglePro(
                { p.position.x, p.position.y, size * 1.6f, size },
                { size * 0.8f, size * 0.5f }, p.rotation * RAD2DEG,
                Fade(p.color, frac));
        }
        else
        {
            // Energy mote: soft halo + bright core, alpha fades with life
            DrawCircleV(p.position, p.size * 2.4f, Fade(p.color, frac * 0.30f));
            DrawCircleV(p.position, p.size, Fade(p.color, frac));
        }
    }
}

// ----------------------------------------------------------------------------
// ArmRespawnFX
// (Re)arms the materialization sequence: ship fades in while energy motes
// converge, engine ignition flame shows, pulse ring fires last. Shared by
// Respawn() and the constructor's one-time initial spawn.
// ----------------------------------------------------------------------------
void Player::ArmRespawnFX()
{
    m_respawnTimer = RESPAWN_FX_DURATION;
    m_respawnFlashTimer = RESPAWN_FLASH_DURATION;
    m_respawnRingAge = -1.0f;
    m_respawnParticleCount = RESPAWN_PARTICLE_COUNT;
    for (int i = 0; i < RESPAWN_PARTICLE_COUNT; ++i)
    {
        RespawnParticle& p = m_respawnParticles[i];
        p.angle = GetRandomValue(0, 360) * (PI / 180.0f);
        p.dist = 60.0f + GetRandomValue(0, 500) / 10.0f; // 60-110 px out
        p.speed = p.dist / RESPAWN_PARTICLE_TIME;        // arrive together
        p.maxLife = RESPAWN_PARTICLE_TIME + GetRandomValue(0, 200) / 1000.0f;
        p.life = p.maxLife;
        const int pick = GetRandomValue(0, 5);
        p.color = (pick < 2) ? Color{ 90, 225, 255, 255 }   // cyan (2/6)
                 : (pick < 5) ? Color{ 175, 95, 255, 255 }   // violet (3/6)
                             : Color{ 255, 255, 255, 255 };  // white (1/6)
    }
}

// ----------------------------------------------------------------------------
// MaterializeAlpha
// Ship opacity during the respawn sequence: smoothstep 0->1 over
// RESPAWN_FX_DURATION so the hull fades in without flicker or popping.
// ----------------------------------------------------------------------------
float Player::MaterializeAlpha() const
{
    if (m_respawnTimer <= 0.0f)
    {
        return 1.0f;
    }
    const float p = 1.0f - (m_respawnTimer / RESPAWN_FX_DURATION); // 0 -> 1
    return p * p * (3.0f - 2.0f * p); // smoothstep
}

// ----------------------------------------------------------------------------
// UpdateRespawnFX
// Ages the sequence timers and converges the energy motes toward the ship.
// Runs every frame; every branch is inert once the sequence completes.
// ----------------------------------------------------------------------------
void Player::UpdateRespawnFX(float dt)
{
    if (m_respawnFlashTimer > 0.0f)
    {
        m_respawnFlashTimer -= dt;
    }

    if (m_respawnTimer > 0.0f)
    {
        m_respawnTimer -= dt;
        if (m_respawnTimer < 0.0f)
        {
            m_respawnTimer = 0.0f;
        }
    }

    // Pulse ring: waits out its delay, then ages through its duration.
    const float ringStart = RESPAWN_FX_DURATION - RESPAWN_RING_DELAY;
    if (m_respawnRingAge < 0.0f &&
        (RESPAWN_FX_DURATION - m_respawnTimer) >= ringStart)
    {
        m_respawnRingAge = 0.0f;
    }
    if (m_respawnRingAge >= 0.0f)
    {
        m_respawnRingAge += dt;
    }

    // Motes spiral inward: distance shrinks at their own speed until they
    // are absorbed by the ship (or their life runs out).
    for (int i = 0; i < m_respawnParticleCount; ++i)
    {
        RespawnParticle& p = m_respawnParticles[i];
        if (p.life <= 0.0f)
        {
            continue;
        }
        p.life -= dt;
        p.dist -= p.speed * dt;
        if (p.dist < 10.0f)
        {
            p.dist = 10.0f; // absorbed — sits at the hull until life ends
        }
    }
}

// ----------------------------------------------------------------------------
// DrawRespawnFX
// Renders the materialization sequence in world space: opening burst,
// converging energy motes, and the closing pulse ring. All primitives,
// alpha fades are dt-driven via the timers above.
// ----------------------------------------------------------------------------
void Player::DrawRespawnFX() const
{
    if (m_respawnTimer <= 0.0f && m_respawnFlashTimer <= 0.0f &&
        m_respawnRingAge < 0.0f)
    {
        return; // sequence finished — nothing to draw
    }

    // Opening burst: brief cyan->violet flash at the spawn point.
    if (m_respawnFlashTimer > 0.0f)
    {
        const float t = 1.0f - (m_respawnFlashTimer / RESPAWN_FLASH_DURATION);
        const float radius = 8.0f + t * 70.0f;
        const Color burst = {
            static_cast<unsigned char>(90.0f + (175.0f - 90.0f) * t),
            static_cast<unsigned char>(225.0f + (95.0f - 225.0f) * t),
            static_cast<unsigned char>(255.0f),
            static_cast<unsigned char>(220.0f * (1.0f - t)) };
        DrawCircleV(m_position, radius, burst);
        if (t < 0.5f)
        {
            DrawCircleV(m_position, radius * 0.5f,
                        Fade(WHITE, (1.0f - t * 2.0f) * 0.6f));
        }
    }

    // Converging motes: positioned on their orbit angle at the shrinking
    // distance; alpha fades as they near the hull and as life expires.
    for (int i = 0; i < m_respawnParticleCount; ++i)
    {
        const RespawnParticle& p = m_respawnParticles[i];
        if (p.life <= 0.0f)
        {
            continue;
        }
        const float px = m_position.x + std::cos(p.angle) * p.dist;
        const float py = m_position.y + std::sin(p.angle) * p.dist;
        const float proximity = std::min(1.0f, p.dist / 30.0f); // fade near ship
        const float lifeFrac = p.life / p.maxLife;
        const unsigned char a = static_cast<unsigned char>(
            255.0f * proximity * lifeFrac);
        DrawCircleV({ px, py }, 2.4f, Fade(p.color, a / 255.0f));
    }

    // Closing pulse: subtle cyan/violet ring expanding around the ship.
    if (m_respawnRingAge >= 0.0f && m_respawnRingAge < RESPAWN_RING_DURATION)
    {
        const float t = m_respawnRingAge / RESPAWN_RING_DURATION;
        const float radius = 22.0f + t * 85.0f;
        const unsigned char cyanA = static_cast<unsigned char>(150.0f * (1.0f - t));
        const unsigned char violetA = static_cast<unsigned char>(110.0f * (1.0f - t));
        DrawCircleLinesV(m_position, radius, Color{ 90, 225, 255, cyanA });
        DrawCircleLinesV(m_position, radius * 0.8f, Color{ 175, 95, 255, violetA });
    }
}
