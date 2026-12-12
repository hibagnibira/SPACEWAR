// EnemyInterceptor.h
// Purpose: Enemy Type 2 — Front Interceptor.
//
// Tries to follow the player from behind like Enemy Type 1, in its own
// lateral lane. Shares the same wander/detection/death rules as Type 1.
//
// Attributes:
// - position, radius: world-space placeholder shape.
// - m_destination: wander target (used before detection and while player dead).
// - m_isChasing: latched once the enemy enters the camera view.
//
// Methods:
// - Update(...): detection, interception, wandering, boundary steering.
// - Draw(): orange placeholder circle.
// - Touches(...): contact test for player damage.

#pragma once

#include "raylib.h"
#include "EnemyShipVisual.h"
#include "FollowSteering.h"

// ----------------------------------------------------------------------------
// Front Interceptor Tuning
// ----------------------------------------------------------------------------
constexpr float ENEMY2_SPEED_NORMAL = 220.0f;        // px/s (was 360)
constexpr float ENEMY2_SPEED_PLAYER_ACCEL = 330.0f;  // px/s while player accelerates (was 540)
constexpr float ENEMY2_WANDER_ARRIVE = 24.0f;        // px — new wander destination
constexpr float ENEMY2_BOUNDARY_MARGIN = 60.0f;
constexpr float ENEMY2_BOUNDARY_STEER = 1.5f;
constexpr float ENEMY2_MAX_HEALTH = 9.0f;         // HP — destroyed at 0

// Enemy-to-enemy separation: same rules as Enemy Type 1.
constexpr float ENEMY2_SEPARATION_MIN_DIST = 56.0f;
constexpr float ENEMY2_SEPARATION_SOFT_DIST = 110.0f;
constexpr float ENEMY2_SEPARATION_STEER = 1.5f;
constexpr float ENEMY2_SEPARATION_RESOLVE_SPEED = 300.0f;

// Ranged attack: very fast plasma orbs, one at a time, rapid fire.
constexpr float ENEMY2_FIRE_INTERVAL = 0.55f;   // seconds between shots
constexpr float ENEMY2_PROJ_SPEED   = 480.0f; // px/s — noticeably faster than Type 1 (was 800)

// Type 2 form tuning (variant-indexed in EnemyInterceptor.cpp):
//   Frigate — short aimed burst on a slightly longer cadence.
constexpr float ENEMY2_FRIGATE_FIRE_INTERVAL = 0.9f;  // s between bursts
//   Fighter — quick single shots.
constexpr float ENEMY2_FIGHTER_FIRE_INTERVAL = 0.5f; // s between single shots

// All Type 2 forms share ONE movement while chasing: FollowSteering
// pursuit behind the player — smooth, continuous, no passes/strafe/
// zigzag/wander in combat. Individual identity lives in projectile
// type, fire cadence, burst count, and hull visuals.

// Wave-1 easy behavior (introductory pacing — scoped per-enemy via
// SetWaveBehavior, never applied to other waves/forms):
constexpr float WAVE2_EASY_FIRE_MULT  = 2.0f;   // fire interval multiplier
constexpr float WAVE2_EASY_SPEED_MULT = 0.7f;   // movement speed multiplier

// Wave-2 pacing: a touch gentler than the normal profile — slightly
// slower movement and a longer gap between shots. Scoped per-enemy via
// SetWaveBehavior; Wave 1 and sandbox are unaffected.
constexpr float WAVE2_T2_SPEED_MULT = 0.9f;  // movement speed multiplier

// Wave-5 Type 2 aim: every shot predicts the player's future position
// slightly MORE accurately than Type 1 (higher jittered lead factor).
// Still imperfect — a skilled player can dodge. The lead uses the same
// travel-time/cap model as Type 1, scaled per projectile speed.
constexpr float W5_T2_AIM_FACTOR_MIN  = 0.85f;
constexpr float W5_T2_AIM_FACTOR_SPAN = 0.10f; // effective 0.85..0.95
constexpr float W5_T2_AIM_MAX_PREDICT_TIME = 0.6f; // s of travel-time lead
constexpr float W5_T2_AIM_MAX_LEAD        = 320.0f;// px — hard cap on aim lead
constexpr float WAVE2_T2_FIRE_MULT  = 1.3f;  // fire interval multiplier

// World-space width/height the hull sprite is drawn at (visual only).
constexpr float ENEMY2_DRAW_SIZE = 70.0f; // was 58 — ~20% larger for visibility

// Type-2 Front Interceptor: follow-behind pursuit in its own
// lateral lane.
class EnemyInterceptor
{
    // Grant Game access to position for mutual enemy separation (no getters).
    friend class Game;

private:
    Vector2 position;
    float   radius;
    Vector2 m_destination;
    bool    m_isChasing;
    float   m_health;        // HP — enemy is destroyed at 0
    bool    m_destroyed;     // set by Destroy() — collision death keeps m_health
    float   m_fireTimer;     // seconds until the next shot is ready
    bool    m_shotRequested; // one-frame flag: Game spawns a projectile when set
    Vector2 m_shotAimPoint;  // world point the next projectile flies toward
    int     m_shotCount;     // shots fired — drives the W5 aim jitter
    Vector2 m_facing;        // render-only: last movement direction (unit-ish)
    float   m_followLane;    // lateral slot offset for the follow-behind anchor
    EnemyShipVisual m_visual; // hull + engine sprites for the variant
    FollowSteering m_follow;  // shared follow-behind movement state
    int     m_visualVariant;  // active skin-table index (destruction FX lookup)

    // Wave pacing: 0 = normal, 1 = Wave-1 easy, 2 = Wave-2 tuned.
    int     m_waveLevel;

    float   m_hitFlashTimer;  // seconds of white flash remaining after a hit
    Color   m_hitFlashColor;  // flash target tint — white for every enemy

    void PickNewDestination(float minX, float minY, float maxX, float maxY);

    // Loads the hull/engine textures for a skin-table variant index.
    void LoadVisuals(int variant);

public:
    // followLane: lateral offset (px) of this enemy's follow slot behind the
    // player — keeps multiple followers from stacking on one anchor point.
    // variant: Type 2 form index (0 Torpedo Ship, 1 Frigate, 2 Fighter) —
    // selects hull/engine, fire cadence, and movement identity.
    EnemyInterceptor(Vector2 spawnPos, float size = 20.0f, float followLane = 0.0f,
                     int variant = 0);

    void Update(float dt, Vector2 playerPos, Vector2 playerFacing, Vector2 playerVelocity,
                const Camera2D& camera, float worldWidth, float worldHeight,
                bool playerAccelerating, bool playerDead,
                Vector2 otherEnemyPos, bool otherEnemyActive);
    void Draw() const;

    // Contact test used by Game for player damage (no position getters)
    bool Touches(Vector2 otherPos, float otherRadius) const;

    // Health: bullet damage entry point + destruction query
    void TakeDamage(float damageAmount);
    // Environmental destruction (ram / mutual collision): marks the hull
    // destroyed WITHOUT touching m_health, so accumulated player damage
    // survives the respawn. TakeDamage remains the player-damage path.
    void Destroy();
    bool IsDestroyed() const;

    // Hit feedback: arms the brief sprite flash — Game calls this on
    // each non-lethal player-projectile hit (visual only, ignored when dead).
    void NotifyHit();

    // Switches the hit flash to white (Wave-2 feedback). Persists across
    // respawns; the flash tint defaults to white.
    void UseWhiteHitFlash();

    // Reposition for (re)spawning inside the camera view
    void ResetTo(Vector2 spawnPos);

    // Full respawn after destruction: position + restored health + fresh AI
    void RespawnAt(Vector2 spawnPos);

    // Distance query used by Game for spawn separation (no position getter)
    float DistanceTo(Vector2 worldPos) const;

    // Switches the rendered hull/engine variant (visual only).
    void SetVisualVariant(int variant);

    // Configures wave pacing: 0 = normal, 1 = Wave-1 easy (slower
    // fire/movement and, for the Torpedo Ship, a slow horizontal sway
    // woven into the follow path), 2 = Wave-2 tuned. Set once by Game
    // for wave enemies; persists across respawns.
    void SetWaveBehavior(int waveLevel);
};
