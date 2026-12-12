// Boss.h
// Purpose: The Final Round boss — a large Dreadnought that enters after
// Wave 5, drifts slowly near the player, and fights with radial projectile
// patterns behind a regenerating energy shield.
//
// Ownership split: Boss owns its hull/shield/death visuals, its health,
// shield cycle, entrance/drift motion, protected-zone push-out, and the
// TIMING of its attacks. Game owns everything else — it drains the queued
// volleys and spawns the actual EnemyProjectile entities (shared pool,
// shared player-collision path), applies the per-weapon boss damage
// multiplier, draws the HUD bar/hit counter, and runs the stage machine.
//
// Attributes:
// - m_position / m_health / m_maxHealth / m_hitCounter: public entity
//   state, same convention as Enemy/EnemyBomber.
// - shield: durability pool that absorbs ALL damage while up; depletion
//   opens a vulnerable window whose length shrinks as HP falls, then the
//   shield restores at full strength. No separate shield bar.
// - protected zone: a circle moderately larger than the hull that the
//   player cannot cross — ResolvePlayerContact pushes the ship out and
//   Game applies contact damage through the normal TakeDamage path.
//
// Methods:
// - Init(hoverTarget): place off-screen above the target and begin entry.
// - UpdateIntro / UpdateCombat / UpdateDeath: per-stage motion + attacks.
// - TryGetVolley: drain one queued attack descriptor per call.
// - TakeDamage: shield-first damage intake + hit flash + hit counter.
// - Draw / DrawShield / DrawDeath / DrawHealthBar / DrawHitCounter.

#pragma once

#include "raylib.h"
#include "EnemyShipVisual.h"
#include <vector>

// Final Round boss entity: hull/shield/death visuals, health,
// shield cycle, entrance/drift motion, and attack timing.
class Boss
{
public:
    // One queued attack event. Game converts each Volley into the actual
    // EnemyProjectile entities — Boss never owns projectiles.
    enum class VolleyKind { PulseBurst, Ring };
    struct Volley
    {
        VolleyKind kind;
        float      baseAngle;  // radians — fan centre / ring rotation offset
        int        count;      // projectiles in this volley
        float      arcRadians; // PulseBurst fan width; Ring always 2*PI
        float      speed;      // px/s
    };

    Vector2 m_position;    // world-space center of the hull
    float   m_health;      // remaining HP (0 = dead)
    float   m_maxHealth;   // fixed pool for the whole fight
    int     m_hitCounter;  // visual "xN" feedback — every landed hit counts

private:
    // Hull + engine (animated strip) — same visual component every enemy
    // uses; the Dreadnought Base/Engine PNGs from enemy pack 1.
    EnemyShipVisual m_visual;

    // Shield strip: Dreadnought Shield.png — 10 frames of 128px cells.
    Texture2D m_shieldTexture{};
    int       m_shieldFrames = 0;

    // Death strip: Dreadnought Destruction.png — 12 frames of 128px cells.
    // Playback starts at frame 3 (first three wind-up poses removed) and
    // runs slower than a normal enemy explosion.
    Texture2D m_deathTexture{};
    int       m_deathFrames = 0;

    // Motion / stage state
    Vector2 m_hoverTarget;    // where the boss wants to float (player + offset)
    float   m_introTimer;     // entrance progress (0..INTRO_DURATION)
    float   m_combatTimer;    // drift/bob clock
    bool    m_inCombat;       // entrance finished, attacks may run
    bool    m_dying;          // death sequence playing
    float   m_deathTimer;     // seconds since the killing blow

    // Attack pacing — all scaled smoothly by remaining health fraction.
    float   m_attackTimer;    // counts down to the next volley
    float   m_attackIndex;    // alternates PulseBurst / Ring
    std::vector<Volley> m_volleyQueue;

    // Shield cycle
    float   m_shieldPoints;   // remaining absorbed damage while shield is up
    bool    m_shieldActive;
    float   m_vulnTimer;      // seconds left in the vulnerable window
    float   m_vulnDuration;   // this window's length (set when shield breaks)
    float   m_shieldHitFlash;// brief shield-strip flicker on absorbed hits

    // Protected-zone contact pacing (player-side damage lives in Game)
    float   m_zonePush;       // eased push strength for smooth displacement

    // Hit feedback
    float   m_hitFlashTimer;  // white hull flash on a landed projectile hit

    // Tries "assets/<path>" then "../../assets/<path>" (editor vs exe dir).
    static bool TryLoadTexture(const char* relativePath, Texture2D& out);

public:
    Boss();
    ~Boss();

    Boss(const Boss&) = delete;
    Boss& operator=(const Boss&) = delete;

    // Sizes: hull draw size, bullet-hit radius, and the larger no-entry
    // protected zone around it (world pixels).
    static constexpr float BOSS_DRAW_SIZE    = 280.0f;
    static constexpr float BOSS_BODY_RADIUS = 105.0f;
    static constexpr float BOSS_ZONE_RADIUS = 195.0f;

    // Tuning constants (also used by Game for HUD/projection math).
    static constexpr float INTRO_DURATION    = 2.6f;  // entrance flight, s
    static constexpr float FIRST_ATTACK_DELAY = 3.0f; // calm beat after entry
    static constexpr float MAX_HEALTH        = 2000.0f;
    static constexpr float SHIELD_MAX_POINTS = 100.0f;
    // Vulnerability window after the shield breaks, stepped by remaining
    // HP fraction: >=75% -> 30s, >=50% -> 25s, >=25% -> 20s, below -> 15s.
    static constexpr float VULN_TIME_TOP     = 30.0f;
    static constexpr float VULN_TIME_HIGH    = 25.0f;
    static constexpr float VULN_TIME_MID     = 20.0f;
    static constexpr float VULN_TIME_LOW     = 15.0f;
    static constexpr float DEATH_DURATION    = 3.6f;  // slow dramatic strip

    // Places the boss above hoverTarget and starts the entrance. Called
    // once when the Final Round begins.
    void Init(Vector2 hoverTarget);

    // Entrance flight: eases from off-screen to the hover point. Runs
    // during the Final Round intro stage — no attacks yet.
    void UpdateIntro(float dt, Vector2 playerPos);

    // Combat drift + attack scheduling. Queues Volley descriptors that
    // Game drains via TryGetVolley and turns into EnemyProjectiles.
    void UpdateCombat(float dt, Vector2 playerPos);

    // Death strip playback. Runs during the Final Round defeat stage;
    // no attacks, no damage intake.
    void UpdateDeath(float dt);

    // Drains one queued volley; false when the queue is empty.
    bool TryGetVolley(Volley& out);

    // Shield-first damage intake: while the shield is up ALL damage is
    // absorbed by its durability pool — the hull can never lose HP.
    // shieldDamage is the raw projectile damage the pool absorbs;
    // hullDamage is the weapon-vs-boss boosted amount applied only once
    // the boss is vulnerable. Depletion opens the vulnerable window.
    // Every landed projectile hit increments the visual hit counter.
    void TakeDamage(float shieldDamage, float hullDamage);

    // Gentle protected-zone resolution: pushes the player position out
    // of the no-entry circle along the contact normal. Does NOT apply
    // damage — Game owns the contact-damage cooldown and TakeDamage call.
    void ResolvePlayerContact(Vector2& playerPos, float shipRadius) const;

    // True while the shield bubble is up (damage is being absorbed).
    bool ShieldUp() const { return m_shieldActive; }
    // True once the killing blow has landed (death sequence playing).
    bool IsDying() const { return m_dying; }
    // False only after the death sequence has fully played.
    bool IsAlive() const { return m_health > 0.0f && !m_dying; }
    // Fraction of max HP remaining (0..1) — drives attack pacing.
    float HealthFraction() const
    {
        return m_maxHealth > 0.0f ? m_health / m_maxHealth : 0.0f;
    }

    void Draw() const;          // hull + animated engine (unrotated)
    void DrawShield() const;    // animated shield strip while shield is up
    void DrawDeath() const;     // destruction strip during the death stage
    void DrawHealthBar(int screenWidth) const;   // top-centre HP bar + number
    void DrawHitCounter(int screenWidth, int screenHeight) const; // side "xN"
};
