// EnemyBomber.h
// Purpose: Defines Enemy Type 3 — The Bomber.
//
// A slow, deliberate wanderer with a different role from Types 1 and 2:
// it roams a fixed region around its own spawn point — completely
// independent of the player — and never attempts contact.
// Bomb attacks: one at a time on a cooldown while the player is in range —
// Game turns the launch flag into an independent Bomb entity.
//
// Attributes:
// - position, radius: world-space placeholder shape.
// - m_destination: current random wander target.
// - m_health: HP — destroyed at 0 (same contract as Types 1 and 2).
//
// Methods:
// - Update(dt, playerPos, worldW, worldH): wander + keep-away + bounds.
// - Draw(): purple triangle placeholder (distinct from red/orange circles).
// - Touches / TakeDamage / IsDestroyed / DistanceTo: same API as other enemies.

#pragma once

#include "raylib.h"
#include "EnemyShipVisual.h"

// ----------------------------------------------------------------------------
// Bomber Tuning (Phase 1 — movement & health only)
// ----------------------------------------------------------------------------
constexpr float ENEMY3_SPEED = 120.0f;          // px/s — slow, deliberate
constexpr float ENEMY3_ARRIVE_DISTANCE = 30.0f; // px — pick a new wander target
constexpr float ENEMY3_BOUNDARY_MARGIN = 60.0f; // px — inward-steer zone at edges
constexpr float ENEMY3_BOUNDARY_STEER = 1.5f;   // inward bias strength near edges
constexpr float ENEMY3_MAX_HEALTH = 8.0f;       // HP — destroyed at 0

// Bomb attack: one bomb at a time on a cooldown, only while the player is
// alive and inside attack range. Game turns the flag into a Bomb.
constexpr float ENEMY3_ATTACK_INTERVAL = 3.5f;  // seconds between bomb launches
constexpr float ENEMY3_ATTACK_RANGE    = 900.0f;// px — max distance to the player

// Wave Bomber tuning (introductory pacing — scoped per-enemy via
// SetWaveBehavior, never applied to other waves/forms):
constexpr float ENEMY3_WAVE_ATTACK_INTERVAL  = 6.0f;  // s — Wave 1: one bomb per cycle
constexpr float ENEMY3_WAVE2_ATTACK_INTERVAL = 5.0f;  // s — Wave 2: slightly faster cadence
constexpr float ENEMY3_WAVE_VIEW_MARGIN      = 180.0f;// px — wander bounds = camera view + this

// Wave 3 Bomber modes (two independent bombers):
//   level 3 — Environmental Bomber: one random-position bomb every 4s.
//   level 4 — Targeted Bomber: one 3-bomb sequence every 6s; each bomb
//             locks the player's position at its own launch moment.
// Wave 4 Bomber mode:
//   level 5 — Tactical Bomber: one bomb every 3s; Game picks the target
//             method (current or predicted position) per launch.
// All use 2s fused bombs (airTime) — see Bomb's ctor.
constexpr float ENEMY3_W3_ENV_INTERVAL   = 4.0f;  // s — environmental cadence
constexpr float ENEMY3_W3_TARGET_INTERVAL = 6.0f; // s — targeted cycle
constexpr float ENEMY3_W3_SEQ_GAP        = 0.45f; // s between sequence bombs
constexpr int   ENEMY3_W3_SEQ_COUNT      = 3;     // bombs per targeted cycle
constexpr float ENEMY3_W3_BOMB_AIRTIME   = 2.0f;  // s — fused bomb air time
constexpr float ENEMY3_W4_ATTACK_INTERVAL = 2.0f; // s — Wave 4 attack cadence
constexpr float ENEMY3_BOSS_ATTACK_INTERVAL = 0.8f; // s — Final Round cadence

// World-space width/height the hull sprite is drawn at (visual only).
constexpr float ENEMY3_DRAW_SIZE = 86.0f; // was 72 — ~20% larger for visibility

// Hazard-avoidance steering: the raw repulsion hint is exponentially
// smoothed (kills frame-to-frame jitter as hazards enter/leave range)
// and clamped to this magnitude so it biases the wander instead of
// dominating it.
constexpr float ENEMY3_AVOID_MAX = 1.5f;

// Turn-rate limited heading: the ship's actual travel direction eases
// toward the desired vector at this rate (1/s) instead of snapping —
// wander retargets, avoidance swings, and bound clamps all read as
// smooth turns. ~4/s gives a gentle ~0.25s time constant.
constexpr float ENEMY3_TURN_RATE = 4.0f;

// Type-3 Bomber: slow wanderer near its spawn that launches
// Bomb entities on cooldown.
class EnemyBomber
{
    // Grant Game access to position for spawn separation checks (same
    // friendship pattern as Player/Enemy — no getters).
    friend class Game;

private:
    Vector2 position;
    float   radius;
    Vector2 m_destination; // current random wander target
    float   m_health;      // HP — enemy is destroyed at 0
    bool    m_destroyed;   // set by Destroy() — collision death keeps m_health
    float   m_attackTimer;   // seconds until the next bomb launch is ready
    bool    m_bombRequested; // one-frame flag: Game spawns a Bomb when set
    Vector2 m_facing;        // render-only: last movement direction (unit-ish)
    EnemyShipVisual m_visual; // hull + engine sprite for the active variant
    int     m_visualVariant;  // active skin-table index (destruction FX lookup)
    int     m_waveLevel;      // 0 = sandbox, 1 = W1, 2 = W2, 3 = W3 env,
                              // 4 = W3 targeted, 5 = W4 tactical
    int     m_seqLaunched;    // targeted mode: bombs already fired this cycle
    float   m_seqTimer;       // targeted mode: countdown to the next sequence bomb
    Vector2 m_avoidSmooth;    // exponentially-smoothed hazard repulsion
    Vector2 m_heading;        // smoothed travel direction (turn-rate limited)
    Vector2 m_homePos;        // spawn anchor — center of the wander region
    float   m_hitFlashTimer;  // seconds of white flash remaining after a hit
    Color   m_hitFlashColor;  // flash target tint — white for every enemy

    // Loads the hull/engine textures for a skin-table variant index.
    void LoadVisuals(int variant);

    // Picks a new random destination inside the given world bounds
    void PickNewDestination(float minX, float minY, float maxX, float maxY);

public:
    EnemyBomber(Vector2 spawnPos, float size = 22.0f);

    // dt-scaled wander. Movement is fully player-independent: destinations
    // are picked inside a fixed region around m_homePos (the spawn point)
    // in normal mode, or the camera view + margin in wave mode. playerPos
    // is used ONLY to gate the bomb attack range — it never influences
    // direction, destination, or turning. avoidDir is Game's summed
    // repulsion hint from nearby asteroids/enemies — blended into steering
    // so the ship drifts clear of mutual-destruction contacts.
    void Update(float dt, Vector2 playerPos, const Camera2D& camera,
                float worldWidth, float worldHeight, bool playerDead,
                Vector2 avoidDir);
    void Draw() const;

    // Contact/distance queries used by Game (no position getters)
    bool  Touches(Vector2 otherPos, float otherRadius) const;
    float DistanceTo(Vector2 worldPos) const;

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

    // Reposition for initial world spawn (Phase 2): new position + fresh
    // wander destination. Health and state are preserved.
    void ResetTo(Vector2 spawnPos);

    // Full respawn after destruction (Phase 3): fresh position, restored
    // health, and a clean wander state — behaves like a new Bomber.
    void RespawnAt(Vector2 spawnPos);

    // Pushes the next scheduled bomb attack `seconds` further out without
    // changing the wave's attack interval — used to desynchronize
    // same-cadence bombers so their salvos don't fire in lockstep.
    void DelayNextAttack(float seconds);

    // Switches the rendered hull/engine variant (visual only).
    void SetVisualVariant(int variant);

    // Configures wave pacing: wander stays inside the camera view (plus a
    // small margin), keep-away is suspended, and bombs launch on a fixed
    // cadence regardless of range — 6s for waveLevel 1, 5s for 2, 4s
    // single environmental bombs for 3, a 3-bomb targeted sequence
    // every 6s for 4, and a single bomb every 3s for 5. Set once by Game;
    // persists across respawns.
    void SetWaveBehavior(int waveLevel);
};
