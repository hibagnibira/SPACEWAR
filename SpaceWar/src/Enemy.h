// Enemy.h
// Purpose: Defines the Enemy class — a hostile spaceship.
//
// Milestone 2: random wandering until the enemy enters the camera's
// visible area, then permanent follow-behind of the player. Movement only —
// shooting, health, and collision come in later milestones.
//
// Attributes:
// - position: World-space (x, y) of the enemy.
// - radius: Collision/draw radius of the placeholder shape.
// - m_destination: current random wander target.
// - m_isChasing: latched true once the enemy has entered the camera view.
//
// Methods:
// - Update(...): wander/chase movement, detection, boundary steering.
// - Draw(): Renders the enemy placeholder in world space.

#pragma once

#include "raylib.h"
#include "EnemyShipVisual.h"
#include "FollowSteering.h"

// ----------------------------------------------------------------------------
// Enemy Movement Tuning (Milestone 2)
// ----------------------------------------------------------------------------
constexpr float ENEMY_SPEED_NORMAL = 200.0f;        // px/s — normal movement (was 320)
constexpr float ENEMY_SPEED_PLAYER_ACCEL = 280.0f;  // px/s — while player accelerates (was 450)
constexpr float ENEMY_ARRIVE_DISTANCE = 24.0f;  // px — pick a new wander target
constexpr float ENEMY_BOUNDARY_MARGIN = 60.0f;  // px — inward-steer zone at edges
constexpr float ENEMY_BOUNDARY_STEER = 1.5f;    // inward bias strength near edges
constexpr float ENEMY_MAX_HEALTH = 5.0f;         // HP — destroyed at 0

// Enemy-to-enemy separation: never overlap; soft steer zone + hard min gap.
constexpr float ENEMY_SEPARATION_MIN_DIST = 56.0f;   // px — hard minimum gap (2x radius + margin)
constexpr float ENEMY_SEPARATION_SOFT_DIST = 110.0f; // px — steering bias zone
constexpr float ENEMY_SEPARATION_STEER = 1.5f;       // repulsion bias strength
constexpr float ENEMY_SEPARATION_RESOLVE_SPEED = 300.0f; // px/s — smooth gap correction cap

// World-space width/height the hull sprite is drawn at (visual only —
// collision still uses `radius`).
constexpr float ENEMY_DRAW_SIZE = 72.0f;  // was 60 — ~20% larger for visibility

// Ranged attack: moderately fast plasma orbs, one at a time, rapid fire.
constexpr float ENEMY_FIRE_INTERVAL = 0.8f;    // seconds between shots
constexpr float ENEMY_PROJ_SPEED   = 380.0f;  // px/s — must catch a fleeing player (was 640)

// Alternating targeting modes (testing phase): shots cycle through
// ENEMY1_PREDICT_CYCLE slots; the LAST ENEMY1_PREDICT_IN_CYCLE slots of
// each cycle are predictive, the rest aim at the player's current
// position. 2/1 = strict alternation C,P,C,P,... Future level configs:
// current-only = IN_CYCLE 0, predictive-more-frequent = e.g. 3/2,
// predictive-only = IN_CYCLE == CYCLE.
constexpr int   ENEMY1_PREDICT_CYCLE    = 2;    // shots per targeting cycle
constexpr int   ENEMY1_PREDICT_IN_CYCLE = 1;    // predictive shots per cycle

// Wave-1 easy behavior (introductory pacing — NOT a health change):
// longer fire cadence, slower movement, and current-position aim only
// (no predictive lead). Scoped per-enemy via SetWaveBehavior.
constexpr float WAVE_EASY_FIRE_MULT   = 2.0f;  // fire interval multiplier
constexpr float WAVE_EASY_SPEED_MULT  = 0.75f; // movement speed multiplier

// Wave-2 pacing: a touch gentler than the normal profile — slightly
// slower movement and a longer gap between shots. Same per-enemy scope
// as the Wave-1 easy mode; Wave 1 and sandbox are unaffected.
constexpr float WAVE2_T1_SPEED_MULT = 0.9f;  // movement speed multiplier
constexpr float WAVE2_T1_FIRE_MULT  = 1.3f;  // fire interval multiplier

// Wave-4 pacing: roster Type 1/2 enemies move slightly slower than the
// Wave-3 profile (wave level 6). Fire cadence, health, damage, and all
// movement patterns are unchanged — only final velocity scales.
constexpr float W4_ROSTER_SPEED_MULT = 0.9f; // movement speed multiplier

// Wave-5 pacing: roster Type 1/2 enemies move slightly FASTER than the
// Wave-4 profile (wave level 7) — noticeable but modest. Fire cadence,
// health, damage, projectile stats, and movement patterns are all
// unchanged; only the final velocity scale and the aim prediction differ.
constexpr float W5_ROSTER_SPEED_MULT = 0.95f; // movement speed multiplier

// Wave-5 Type 1 aim: EVERY shot predicts the player's future position,
// but the lead is scaled by a deterministic per-shot jittered factor so
// the prediction is strong yet imperfect — a skilled player can dodge.
constexpr float W5_T1_AIM_FACTOR_MIN  = 0.70f;
constexpr float W5_T1_AIM_FACTOR_SPAN = 0.15f; // effective 0.70..0.85

// Final Round mini-wave pacing (wave levels 8-13 = mini-waves 1-6):
// every axis scales gently per mini-wave — movement speed, fire
// cadence, aim-prediction strength, and hull durability. Level 8 is the
// easiest opening; level 13 the hardest closing wave. Shared by both
// Type 1 and Type 2 (EnemyInterceptor.cpp includes this header).
constexpr float BOSS_T_SPEED_STEP   = 0.05f; // +5% move speed per mini-wave
constexpr float BOSS_T_FIRE_BASE    = 0.90f; // fire-interval mult, mini-wave 1
constexpr float BOSS_T_FIRE_STEP    = 0.06f; // -6% per mini-wave (floor 0.55)
constexpr float BOSS_T_AIM_BASE     = 0.78f; // prediction factor, mini-wave 1
constexpr float BOSS_T_AIM_STEP     = 0.04f; // +4% per mini-wave (cap 0.97)
constexpr float BOSS_T_AIM_JITTER   = 0.04f; // deterministic per-shot spread
constexpr float BOSS_T_HEALTH_BASE  = 1.15f; // hull multiplier, mini-wave 1
constexpr float BOSS_T_HEALTH_STEP  = 0.05f; // +5% per mini-wave

// Predictive aim: lead the player by projectile travel time, capped so
// long-range shots cannot over-anticipate. Stationary players produce
// ~zero lead automatically (velocity ~ 0).
constexpr float ENEMY1_AIM_MAX_PREDICT_TIME = 0.6f; // seconds of travel-time lead
constexpr float ENEMY1_AIM_MAX_LEAD        = 280.0f;// px — hard cap on aim lead

// ----------------------------------------------------------------------------
// Type 1 forms (variant index = skin-table slot):
//   0 Fighter      — follow-behind hit-and-run (existing behaviour)
//   1 Frigate      — controlled fire
//   2 Torpedo Ship — heavier shots
// All forms share ONE movement: FollowSteering pursuit behind the player.
// Individual identity lives in each form's projectile, fire cadence, and
// visuals; everything else (wander, detection, separation, boundaries,
// aim) is shared.
// ----------------------------------------------------------------------------

// Type-1 hostile ship: wander -> detect -> chase the player.
class Enemy
{
    // Grant Game access to position for mutual enemy separation (same
    // friendship pattern as Player — no getters).
    friend class Game;

private:
    Vector2 position;
    float   radius;
    Vector2 m_destination;   // current random wander target
    bool    m_isChasing;     // true once the enemy has entered the camera view
    float   m_health;        // HP — enemy is destroyed at 0
    bool    m_destroyed;     // set by Destroy() — collision death keeps m_health
    float   m_fireTimer;     // seconds until the next shot is ready
    bool    m_shotRequested; // one-frame flag: Game spawns a projectile when set
    Vector2 m_shotAimPoint;  // world point the next projectile flies toward
    int     m_shotCount;     // shots fired — drives the targeting-mode cycle
    Vector2 m_facing;        // render-only: last movement direction (unit-ish)
    float   m_followLane;    // lateral slot offset for the follow-behind anchor
    EnemyShipVisual m_visual; // hull + engine sprites for the variant
    FollowSteering m_follow;  // shared follow-behind movement state
    int     m_visualVariant;  // active skin-table index (destruction FX lookup)
    int     m_waveLevel;      // 0 = normal, 1 = Wave-1 easy, 2 = Wave-2 tuned
    float   m_hitFlashTimer;  // seconds of white flash remaining after a hit
    Color   m_hitFlashColor;  // flash target tint — white for every enemy

    // Loads the hull/engine textures for a skin-table variant index.
    void LoadVisuals(int variant);

    // Picks a new random destination inside the given bounds
    void PickNewDestination(float minX, float minY, float maxX, float maxY);

    // Computes this shot's aim point: player's current position or a
    // velocity-based predicted position, per the cycle pattern above.
    Vector2 ComputeShotAimPoint(Vector2 playerPos, Vector2 playerVelocity) const;

public:
    // followLane: lateral offset (px) of this enemy's follow slot behind the
    // player — keeps multiple followers from stacking on one anchor point.
    // variant: Type 1 form index (0 Fighter, 1 Frigate, 2 Torpedo Ship) —
    // selects hull/engine, fire cadence, and movement identity.
    Enemy(Vector2 spawnPos, float size = 20.0f, float followLane = 0.0f,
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
    // movement, longer fire interval, current-position aim only),
    // 2 = Wave-2 tuned (slightly slower, longer fire interval).
    // Set once by Game for wave enemies; persists across respawns.
    void SetWaveBehavior(int waveLevel);
};
