// Bomb.h
// Purpose: Defines the Bomb class — a two-stage Type 3 attack.
//
// Stage 1 (projectile): a small WHITE CIRCLE flies from the Bomber to a
// locked target point. It is deliberately plain — no Light Bomb textures
// on the travelling projectile.
//
// Stage 2 (detonation sequence at the target): on arrival the circle
// vanishes and the Light Bomb particle animation plays — Particle03 as
// the growing energy circle, then a Particle02 + Particle04_bokashi_soft
// burst. When that finishes, Game spawns the existing explosion visuals
// (asteroid explosion strip/blast/debris) and this class plays
// supernatural_explosion exactly once.
//
// Attributes:
// - m_position: current world-space position (flight) / unused after.
// - m_target: locked destination — the detonation sequence plays here.
// - m_direction: unit vector toward the target, computed once at launch.
// - m_phase: Flight -> Charge -> Burst -> Done.
// - m_phaseTimer: counts down the current phase's duration.
// - m_detonated: one-shot flag set when the finale triggers; Game consumes
//   it to spawn the existing explosion visuals + apply blast damage once.
// - m_finished: true once the sequence completes — Game sweep.
// - m_age: seconds since launch — drives the one-shot sound cues.
//
// Lifecycle: Flying -> Charge -> Burst -> Detonation -> Finished.
//
// Methods:
// - Update(dt): move / phase transitions, all delta-time driven.
// - Draw(): white circle in flight, then the Light Bomb particle sequence.
// - IsFinished(): removal query for Game's sweep.
// - ConsumeDetonation(): returns true exactly once, at the finale frame.
// - IsInsideBlast(pos): whether pos is within the explosion radius.

#pragma once

#include "raylib.h"

class Player;          // forward declaration — blast applied via behavior method

// ----------------------------------------------------------------------------
// Bomb Tuning
// ----------------------------------------------------------------------------
constexpr float BOMB_SPEED = 300.0f;        // px/s — visible, dodgeable travel
constexpr float BOMB_RADIUS = 5.0f;         // white circle radius
constexpr float BOMB_LIFETIME = 8.0f;       // seconds — safety expiry
constexpr float BOMB_CHARGE_DURATION = 0.7f;// s — Particle03 growing circle
constexpr float BOMB_BURST_DURATION  = 0.6f;// s — Particle02+04 explosion burst
constexpr float BOMB_EXPLOSION_RADIUS = 90.0f; // blast area at the target
constexpr float BOMB_EXPLOSION_DAMAGE = 20.0f;// blast damage on detonation

// Type-3 two-stage attack: flying white circle -> Light Bomb
// detonation sequence -> explosion finale.
class Bomb
{
private:
    enum class Phase { Flight, Charge, Burst };

    Vector2 m_position;
    Vector2 m_target;
    Vector2 m_direction; // locked unit vector — trajectory never changes
    float   m_speed;
    float   m_lifetimeRemaining;
    Phase   m_phase;
    float   m_phaseTimer;
    float   m_chargeDuration; // per-bomb charge/fuse length (default BOMB_CHARGE_DURATION)
    float   m_sizeScale;      // visual + blast scale (1.0 = standard bomb)
    float   m_burstProgress; // 0..1 within the burst phase (draw only)
    bool    m_detonated;
    bool    m_finished;
    float   m_age;               // seconds since launch (sound cue timing)
    float   m_airTime;           // >0: max flight seconds before detonation starts (-1 = off)
    bool    m_launchSoundPlayed; // bomb throw + magic_spell, once at launch
    bool    m_shimmerPlayed;     // magic_shimmer, once mid-flight
    bool    m_warningSoundPlayed;// magic_chorus + fairy_sound, once on arrival

    // Light Bomb particle rendering at the target: Particle03 growing
    // circle while charging, Particle04 flash + Particle02 burst on blast.
    // Every component shares m_target as its exact central origin.
    void DrawChargingBomb(float grow) const;
    void DrawBurst(float progress) const;

public:
    // airTime > 0 caps the flight: if the bomb is still travelling when
    // its air time runs out, the detonation sequence starts at its current
    // position (Wave-3 bombs use a 2s fuse). chargeDuration overrides the
    // charge-phase length — the Wave-5 Bomb Apocalypse uses it to stagger
    // fuses; every existing caller keeps the default.
    Bomb(Vector2 spawnPos, Vector2 targetPos, float speed = BOMB_SPEED,
         float airTime = -1.0f, float chargeDuration = BOMB_CHARGE_DURATION,
         float sizeScale = 1.0f);

    void Update(float dt);
    void Draw() const;

    bool IsFinished() const;

    // Returns true exactly once — on the frame the finale triggers, and
    // writes the locked blast centre to outBlastCenter so Game can spawn
    // the existing explosion visuals there. Game uses this to apply blast
    // damage a single time.
    bool ConsumeDetonation(Vector2& outBlastCenter);

    // True if worldPos lies inside (or on) the explosion radius.
    bool IsInsideBlast(Vector2 worldPos) const;

    // The bomb's effective blast radius in world units — Game uses it to
    // size the explosion visuals to match the scaled damage area.
    float BlastRadius() const;

    // True if worldPos lies within radius of the bomb's CURRENT position
    // (any phase) — used by the Wave-4 Energy Wave clearance.
    bool WithinRadius(Vector2 worldPos, float radius) const;

    // Removes the bomb without detonating — same end state as natural
    // expiry (m_finished), so Game's sweep erases it next update.
    void Destroy();

    // Applies blast damage through the player's damage path. The bomb's
    // locked travel direction feeds the directional-shield check, so
    // rear-hemisphere blasts still hurt while frontal ones are absorbed.
    void ApplyBlastToPlayer(Player& player) const;
};
