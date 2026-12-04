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
//   Frigate — flanker passes; short aimed burst only after a pass completes.
constexpr float ENEMY2_FRIGATE_FIRE_INTERVAL = 0.9f;  // s between bursts
constexpr float ENEMY2_FLANK_SPEED    = 270.0f;      // px/s on the pass run (was 430)
constexpr float ENEMY2_FLANK_OFFSET   = 420.0f;      // px — lateral offset of pass waypoint
constexpr float ENEMY2_PASS_BEYOND    = 350.0f;      // px — waypoint past the player
constexpr float ENEMY2_PASS_ARRIVE    = 80.0f;       // px — waypoint reached
constexpr float ENEMY2_PASS_TIMEOUT   = 5.0f;        // s before a pass is forced to end
//   Fighter — loose follow with a periodic perpendicular strafe, quick shots.
constexpr float ENEMY2_FIGHTER_FIRE_INTERVAL = 0.5f; // s between single shots
constexpr float ENEMY2_STRAFE_AMP     = 90.0f;       // px/s lateral oscillation (was 140)
constexpr float ENEMY2_STRAFE_PERIOD  = 0.9f;        // s per strafe direction

// Wave-1 easy behavior + Torpedo Ship sway (introductory pacing — scoped
// per-enemy via SetWaveBehavior, never applied to other waves/forms):
constexpr float WAVE2_EASY_FIRE_MULT  = 2.0f;   // fire interval multiplier
constexpr float WAVE2_EASY_SPEED_MULT = 0.7f;   // movement speed multiplier
constexpr float ENEMY2_SWAY_AMP       = 300.0f; // px — horizontal weave amplitude
constexpr float ENEMY2_SWAY_FREQ      = 0.8f;   // rad/s — slow ~8s weave period

// World-space width/height the hull sprite is drawn at (visual only).
constexpr float ENEMY2_DRAW_SIZE = 70.0f; // was 58 — ~20% larger for visibility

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
    Vector2 m_facing;        // render-only: last movement direction (unit-ish)
    float   m_followLane;    // lateral slot offset for the follow-behind anchor
    EnemyShipVisual m_visual; // hull + engine sprites for the variant
    FollowSteering m_follow;  // shared follow-behind movement state
    int     m_visualVariant;  // active skin-table index (destruction FX lookup)

    // Flanker pass state (Frigate form): a world-space flank point the ship
    // flies through to make a pass, refreshed on arrival/timeout.
    Vector2 m_passTarget;
    bool    m_passValid;
    bool    m_passDone;      // a pass just completed — gates the burst shot
    float   m_passTimer;     // seconds until the current pass is forced to end
    float   m_passSide;      // +1/-1 — alternates which flank the pass uses

    // Evasive strafe state (Fighter form): perpendicular oscillation while
    // following, direction flips on a fixed period.
    float   m_strafeTimer;
    float   m_strafeSign;

    // Wave-1 pacing: slower fire/movement plus a slow horizontal sway woven
    // into the follow path (Torpedo Ship). m_swayTimer drives the sine phase
    // and m_swayApplied stores the last applied positional offset so only
    // its per-frame delta displaces the ship — the weave never accumulates.
    bool    m_easyMode;
    float   m_swayTimer;
    float   m_swayApplied;

    float   m_hitFlashTimer;  // seconds of white flash remaining after a hit

    void PickNewDestination(float minX, float minY, float maxX, float maxY);

    // Loads the hull/engine textures for a skin-table variant index.
    void LoadVisuals(int variant);

    // Chooses the next flank waypoint for a pass (Frigate form only).
    void PickFlankPass(Vector2 playerPos);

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

    // Hit feedback: arms the brief purple sprite flash — Game calls this on
    // each non-lethal player-projectile hit (visual only, ignored when dead).
    void NotifyHit();

    // Reposition for (re)spawning inside the camera view
    void ResetTo(Vector2 spawnPos);

    // Full respawn after destruction: position + restored health + fresh AI
    void RespawnAt(Vector2 spawnPos);

    // Distance query used by Game for spawn separation (no position getter)
    float DistanceTo(Vector2 worldPos) const;

    // Switches the rendered hull/engine variant (visual only).
    void SetVisualVariant(int variant);

    // Configures introductory-wave pacing: slower fire/movement and, for
    // the Torpedo Ship, a slow horizontal sway woven into the follow path.
    // Set once by Game for wave enemies; persists across respawns.
    void SetWaveBehavior(bool easy);
};
