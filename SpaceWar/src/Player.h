// Player.h 
// Purpose: Defines the Player class representing the spaceship controlled by the user.
//
// Attributes
// 
// Methods
// 

// ============================================================================
// File: Player.h
// Description: Declaration of the Player spaceship class for SPACEWAR.
//              Handles rendering primitives, mouse-guided rotation,
//              Newtonian physics (acceleration, drag, momentum), and
//              world-boundary clamping.
// ============================================================================

#pragma once

#include "raylib.h"

class UnlockProgress; // session unlock registry — Player queries it, never owns it

// ----------------------------------------------------------------------------
// Default Gameplay & Physics Constants
// These values provide a responsive, drifting feel in zero gravity.
// ----------------------------------------------------------------------------
constexpr float DEFAULT_ACCELERATION = 450.0f; // Pixels per second squared
constexpr float DEFAULT_MAX_SPEED = 420.0f; // Maximum linear velocity (pixels/sec)
constexpr float DEFAULT_DRAG = 0.45f;  // Weak drag coefficient to slow down gradually
constexpr float SHIP_COLLISION_RADIUS = 18.0f;  // Approximate radius used for boundary checks

constexpr float STOP_DISTANCE = 6.0f;   // Distance to the cursor at which the ship comes to a full stop
constexpr float SLOWING_RADIUS = 180.0f; // Radius at which the ship begins decelerating to eliminate overshoot

// ----------------------------------------------------------------------------
// Acceleration / Energy Tuning (replaces Dash/Boost)
// ----------------------------------------------------------------------------
constexpr float ACCEL_MAX_SPEED = 840.0f;        // Accelerated top speed (2x normal)
constexpr float ACCELERATION_RATE = 600.0f;      // px/s^2 — ramp speed up/down
constexpr float ENERGY_MAX = 100.0f;             // Energy bar scale (percent)
constexpr float ENERGY_CONSUMPTION_RATE = 25.0f; // %/s drained while accelerating
constexpr float ENERGY_RECHARGE_RATE = 12.5f;    // %/s recharged while inactive

// Click settle window: a left-click toggles shooting only after this
// many seconds pass without another click, so rapid repeated clicks
// collapse into a single toggle instead of flickering on/off.
constexpr double CLICK_SETTLE_WINDOW = 0.3;

// Which shield layer stopped a threat. Priority order matches
// Player::IdentifyBlockingShield: stone bubble > E-shield > boost shield.
enum class PlayerShieldKind { None, Stone, Directional, Boost };

// Shooting interval between automatic shots while continuous fire is on.
// ~4 shots per second — medium frequency, tune after testing.
constexpr float FIRE_INTERVAL = 0.25f;

// Orbit Splash: hull spin rate while the ability is active (~3.2 rev/s —
// deliberately far faster than any normal aiming rotation).
constexpr float ORBIT_SPLASH_SPIN_SPEED = 20.0f; // radians per second

// ----------------------------------------------------------------------------
// Health Configuration
// ----------------------------------------------------------------------------
constexpr float PLAYER_MAX_HEALTH = 100.0f;      // Health is a percentage: 0-100
constexpr float PLAYER_STARTING_HEALTH = 100.0f; // Ships spawn at full health

// Invulnerability duration granted after each non-lethal hit (spec: 1 second)
constexpr float INVULNERABILITY_DURATION = 1.0f;
// Experimental: red hit-flash duration (visual only, does not affect damage)
constexpr float DAMAGE_FLASH_DURATION = 0.15f;
// Critical health threshold: below-or-equal triggers heartbeat + red blink
constexpr float CRITICAL_HEALTH_THRESHOLD = 10.0f; // percent (health is 0-100)

// Player ship: movement, weapons, shields, health,
// engine/alarm audio, and reticle input.
class Player
{
    // Grant Game direct access to private attributes for camera tracking
    // This allows Game to center the camera without exposing any getters or setters.
    friend class Game;

private:
    // Transform & Physics State
    Vector2 m_position;  // Position in world space (X, Y)
    Vector2 m_velocity;  // Current velocity vector (pixels per second)
    float   m_rotation;  // Angle in radians facing the mouse cursor

    // Configurable Physics Parameters
    float m_acceleration; // Forward/Reverse acceleration magnitude
    float m_maxSpeed;     // Hard cap on translational speed
    float m_drag;         // Coefficient of natural velocity dissipation

    // Playable World Dimensions
    float m_worldWidth;
    float m_worldHeight;

    // Input & Thruster State (tracked for rendering thruster exhaust)
    bool m_isThrustingForward;
    //remove bool m_isThrustingReverse; because keyboard reverse movement (S key) is removed in favor of automatic mouse tracking, tracking reverse thrust is no longer needed.

    // Acceleration / Energy State (Shift key)
    float m_energy;          // 0-ENERGY_MAX; full bar required to activate
    bool  m_isAccelerating;  // True while energy is being consumed
    float m_speedCap;        // Current speed ceiling, ramps toward target
    bool  m_isAgainstBoundary; // True on frames where a wall blocked movement

    // Mouse click disambiguation state
    double m_lastClickTime;          // GetTime() of last LMB press (-1 = none pending)
    bool   m_shootingTogglePending;  // Click waiting out the settle window

    // Shooting State (left mouse button toggle)
    bool  m_isShooting;       // True while continuous fire is toggled on
    float m_fireTimer;        // Countdown to the next automatic shot
    bool  m_shotRequested;    // One-frame flag: Game spawns a bullet when set
    // Orbit Splash mode (Game-driven ultimate): while set, Update skips
    // mouse-facing rotation, spins m_rotation continuously, suppresses
    // normal toggle fire, and keeps the existing mouse-position follow.
    bool  m_orbitSplashMode;
    // Orbit Splash invulnerability (Game-driven): while set, TakeDamage
    // ignores every damage source for the ability's full duration.
    bool  m_orbitSplashGuard;

    // Health & Death State
    float m_health;   // Current health, clamped between 0 and PLAYER_MAX_HEALTH
    bool  m_isDead;   // True once health reaches zero
    Vector2 m_spawnPosition; // Original spawn point, restored on respawn
    float m_invulnerabilityTimer; // Seconds of invulnerability remaining (>0 = protected)
    float m_damageFlashTimer;     // Experimental: seconds of red hit-flash left (visual only)
    float m_criticalFXTimer;      // Critical-health FX clock (dt-driven; 0 when not critical)
    float m_criticalSlowFactor;   // Smoothed 0..1 speed multiplier while critical (1 = normal)

    // Hull damage-state textures, indexed by health tier:
    // 0 = Full, 1 = Slight, 2 = Damaged, 3 = Very damaged
    Texture2D m_hullTextures[4];

    // Engine flame animation textures (horizontal 48px-cell strips)
    Texture2D m_flameNormal;   // Burst Engine - Idle (normal thrust loop)
    Texture2D m_flameSpinUp;   // Supercharged Engine - Powering (boost start, plays once)
    Texture2D m_flameBoost;    // Supercharged Engine - Idle (boost sustain loop)

    // Flame playback state (advanced in Update with delta time)
    int   m_flameFrame;
    float m_flameTimer;
    int   m_flameMode;         // 0 = normal, 1 = boost spin-up, 2 = boost sustain

    // Advances the engine flame animation one frame-step. Called from Update.
    void UpdateFlameAnimation(float dt);

    // True while 0 < health <= CRITICAL_HEALTH_THRESHOLD and the player
    // is alive. Drives both critical-health visual effects.
    bool IsCriticalHealth() const;

    // Critical severity 0..1: 0 at the 10% threshold, ramping to 1 at 2%
    // health, 0 whenever not critical. Scales heartbeat/zoom/slowdown
    // intensity so near-death feels progressively worse.
    float CriticalIntensity() const;

    // Irregular emergency-warning pulse 0..1 driven by m_criticalFXTimer:
    // incommensurate sines summed and thresholded into occasional smooth
    // blips — system-warning rhythm, not a metronome. Shared by the
    // screen overlay, vignette, interference flicker, and health bar.
    float EmergencyPulse() const;

    // ------------------------------------------------------------------------
    // Death Explosion (fixed-size pool — zero per-frame allocation)
    // ------------------------------------------------------------------------
    struct ExplosionParticle
    {
        Vector2 position;
        Vector2 velocity;
        float   life;
        float   maxLife;
        float   size;
        float   rotation;
        float   spin;
        bool    debris; // tumbling hull fragment (rect) vs energy mote (glow dot)
        Color   color;
    };

    static constexpr int EXPLOSION_PARTICLE_COUNT = 56;

    ExplosionParticle m_explosion[EXPLOSION_PARTICLE_COUNT];
    int   m_explosionCount;        // particles currently alive in the pool
    float m_explosionFlashTimer;   // initial cyan/purple burst duration remaining
    float m_shockwaveTimer;        // delay before the energy ring fires
    float m_shockwaveAge;          // ring age in seconds (<0 = not started)

    // ------------------------------------------------------------------------
    // Respawn Materialization FX (plays once per Respawn() call)
    // ------------------------------------------------------------------------
    struct RespawnParticle
    {
        float angle;    // orbit direction around the ship
        float dist;     // current distance from ship center (shrinks = converge)
        float speed;    // px/s inward travel
        float life;
        float maxLife;
        Color color;
    };

    static constexpr int RESPAWN_PARTICLE_COUNT = 24;

    // Respawn materialization FX timing (seconds, dt-driven). Shared by
    // Player.cpp (Respawn arming, flame ignition) and PlayerFX.cpp.
    static constexpr float RESPAWN_FX_DURATION    = 1.10f;
    static constexpr float RESPAWN_FLASH_DURATION = 0.15f;
    static constexpr float RESPAWN_PARTICLE_TIME  = 0.55f;
    static constexpr float RESPAWN_RING_DELAY     = 0.72f;
    static constexpr float RESPAWN_RING_DURATION  = 0.40f;

    RespawnParticle m_respawnParticles[RESPAWN_PARTICLE_COUNT];
    int   m_respawnParticleCount;
    float m_respawnTimer;       // materialization countdown (0 = finished)
    float m_respawnFlashTimer;  // initial cyan/purple burst remaining
    float m_respawnRingAge;     // final pulse ring age (<0 = not started)

    void UpdateRespawnFX(float dt);
    void DrawRespawnFX() const;
    // Arms the materialization sequence (timers + converging motes).
    // Called by Respawn() and once by the constructor for the initial
    // spawn — Game (friend) never needs to trigger it directly.
    void ArmRespawnFX();
    // Ship opacity 0->1 across the materialization window (smoothstep).
    // Returns 1.0 whenever the effect is not running.
    float MaterializeAlpha() const;

    void SpawnExplosion();                  // fills the pool once at death
    void UpdateExplosion(float dt);         // integrates particles + flash
    void DrawExplosion() const;             // renders particles + flash

    // ------------------------------------------------------------------------
    // Shield System (four visuals, independently timed)
    // ------------------------------------------------------------------------
    struct ShieldAnim
    {
        int   frame;
        float timer;
    };

    // Shield strip textures — all 64x64-cell horizontal animations
    Texture2D m_shieldRound;         // stone effect: outer bubble
    Texture2D m_shieldInvincibility; // stone effect: inner yellow bubble
    Texture2D m_shieldFront;         // boost: front "parachute" shield
    Texture2D m_shieldFrontSide;     // E-key: directional front+side shield

    ShieldAnim m_stoneOuterAnim;  // Round Shield   (healing stone, 10s)
    ShieldAnim m_stoneInnerAnim;  // Invincibility  (healing stone, 10s)
    ShieldAnim m_boostAnim;       // Front Shield   (while boosting)
    ShieldAnim m_dirAnim;         // Front+Side     (E-key, 4s)

    // Shield fade levels 0..1: smooth appear/disappear transitions.
    // Driven in UpdateShieldAnimations; DrawShields multiplies alpha by them.
    float m_stoneShieldFade;
    float m_boostShieldFade;
    float m_dirShieldFade;

    float m_stoneShieldTimer;        // seconds left on the stone effect
    float m_stoneHealPool;           // HP left to regenerate from the stone
    float m_stoneHealRate;           // HP/second regen while the stone shield lasts
    float m_directionalShieldTimer;  // seconds the E-shield stays active
    float m_directionalCooldown;     // seconds until E-shield can fire again
    bool  m_eShieldUnlocked;         // Wave-1 reward: gates the E-key shield

    // Session unlock registry (non-owning): the single source of truth for
    // session-scoped rewards. Gates mechanics that must stay unavailable
    // until their wave reward lands (e.g. the Acceleration Bar). Null in
    // standalone/test construction -> treated as "nothing unlocked".
    const UnlockProgress* m_sessionUnlocks;

    // Weapon 6 (Zapper, key 6) is Final-Round-only: Game raises this flag
    // while the boss battle is live. Unlike the unlock registry this is
    // pure stage state — while false, key 6 cannot select the weapon,
    // cancel a burst, or fire.
    bool m_weapon6Allowed;

    // Weapon 2 (Big Space Gun, key 4) unlocks on Wave-1 completion:
    // Game re-asserts this every frame from the live wave-1 stage, so a
    // fresh run starts with only Weapon 1 selectable. Same stage-state
    // pattern as m_weapon6Allowed.
    bool m_weapon2Allowed;

    // True only when the Acceleration Bar session reward is unlocked.
    bool AccelerationAllowed() const;

    // True only when the Weapon 5 (Rocket, key 5) session reward is
    // unlocked — gates weapon selection so key 5 cannot arm the Rocket
    // before genuine Wave-2 completion.
    bool Weapon5Allowed() const;

    void UpdateShieldAnimations(float dt);
    void AdvanceShieldAnim(ShieldAnim& anim, const Texture2D& texture, float dt);
    void DrawShields() const;

    // ------------------------------------------------------------------------
    // Weapon Visual Selection (cosmetic only — firing mechanics unchanged)
    // ------------------------------------------------------------------------
    enum class WeaponType
    {
        None = -1,        // startup/respawn state: standalone hull, no weapon
        AutoCannon = 0,
        BigSpaceGun,
        Rocket,
        Zapper
    };
    static constexpr int WEAPON_TYPE_COUNT = 4;

    Texture2D  m_weaponTextures[WEAPON_TYPE_COUNT]; // 48px-cell strips, nose-up like hull
    WeaponType m_weapon;

    // Weapon-selection press feedback for the HUD: SelectWeapon stamps
    // the slot index + timestamp on every successful selection (number
    // keys and HUD slot clicks both funnel through it). Game reads these
    // (friend) to play the brief slot-press animation — no getters.
    int    m_weaponSelectAnimSlot;
    double m_weaponSelectAnimTime;

    // Projectile sprites matching each weapon (32x32-cell strips, nose-up).
    // Player owns them; Game passes the selected one to each new Bullet.
    Texture2D  m_projectileTextures[WEAPON_TYPE_COUNT];

    // Weapon fire animation: plays once per shot, dt-based, then resets.
    int   m_weaponFrame;
    float m_weaponTimer;
    bool  m_weaponFiring;

    // Rocket paired-burst cycle: while the Rocket is selected and shooting
    // is active, a left+right port pair fires every ROCKET_BURST_INTERVAL.
    // m_burstBarrel is the current port-pair index (0-2, wraps around).
    int   m_burstBarrel;
    float m_burstTimer;
    int   m_shotBarrel;   // port-pair index for the pending shot

    // ------------------------------------------------------------------------
    // Player Audio (loaded once by the constructor, released by the destructor)
    // One-shot effects are Sound; continuous/looping beds are Music streams.
    // ------------------------------------------------------------------------
    Sound m_weaponSounds[WEAPON_TYPE_COUNT]; // W1-W4, indexed like weapons
    Sound m_accelerationSound;
    Sound m_boostShieldSound;   // boost shield activation (boost_shield + E .wav)
    Sound m_dirShieldSound;     // E shield activation (same file, own instance)
    Sound m_shieldsEndingSound; // sheilds ending.wav — last shield deactivates
    Sound m_boostEndingSound;
    Sound m_shieldImpactSound;
    Sound m_healingShieldSound;
    Sound m_healthChargeSound;
    Sound m_healingStoneSound;
    Sound m_playerDamageSound;
    Sound m_explosionSound1;
    Sound m_explosionSound2;
    Sound m_respawnSound;

    Music m_engineMusic;    // spaceship.wav loop while alive
    Music m_alarmMusic;     // critical-health warning loop
    Music m_heartbeatMusic; // critical-health warning loop

    bool m_enginePlaying;
    bool m_criticalAudioActive;
    bool m_boostAudioActive;     // boost-start sound armed, end sound pending
    bool m_anyShieldWasActive;   // any shield was active last frame (last-shield edge)

    void LoadAudio();
    void UnloadAudio();
    void StartEngineSound();
    void StopEngineSound();
    void StartCriticalAudio();
    void StopCriticalAudio();
    void PlayWeaponFireSound();
    void PlayBoostStartSounds();
    void PlayBoostEndSound();
    void PlayPlayerDamageSound();
    void PlayDeathExplosionSounds();
    void PlayRespawnSound();

    void UpdateWeaponAnimation(float dt);
    // Flags one shot for Game to spawn: sets m_shotRequested, records which
    // muzzle barrel it came from, and restarts the weapon fire animation.
    void RequestShot(int barrelIndex);
    // Orbit Splash mode switch (Game calls on activation/end/death):
    // entering spins the hull independently of the mouse and hands all
    // firing to the ability's own rhythm; leaving restores normal control.
    void SetOrbitSplashMode(bool active);
    // Orbit Splash damage immunity: Game raises this for the ability's
    // duration so TakeDamage rejects every source; cleared on every exit.
    void SetOrbitSplashGuard(bool active);
    // Fills outPositions with world-space muzzle positions for the selected
    // weapon's ports (1 for most, 6 Rocket = 3 left/right pairs, 2 Zapper).
    // Rocket ports are ordered pair-major: [L1,R1, L2,R2, L3,R3].
    // Returns the count. Game (friend) calls this when spawning projectiles.
    int MuzzleWorldPositions(Vector2* outPositions, int maxCount) const;

public:
    // Activates (or refreshes to full duration) the 10s healing-stone shield
    // and its health regeneration. healAmount is the TOTAL HP restored,
    // delivered gradually over the shield's duration (rate = amount / 10s).
    // Called by Game when a healing stone is collected.
    void ActivateStoneShield(float healAmount);

    // Wave-1 completion reward: permanently enables the E-key directional
    // shield. Idempotent — safe to call again, the flag simply stays set.
    // Persists across player respawns and the Wave 1 -> Wave 2 transition.
    void UnlockDirectionalShield();

    // Final-Round stage gate for Weapon 6 (Zapper, key 6). Game calls this
    // every frame with the live-stage result; while false the key press,
    // burst cancel, and firing path all treat Zapper as unavailable.
    void SetWeapon6Allowed(bool allowed);

    // Wave-1-completion gate for Weapon 2 (Big Space Gun, key 4). Same
    // contract as SetWeapon6Allowed: Game re-asserts it every frame, and
    // while false key 4 can neither select nor fire the weapon.
    void SetWeapon2Allowed(bool allowed);

    // Event-driven audio triggered by Game-owned moments (not per-frame).
    void PlayShieldImpactSound();
    void PlayHealingStoneSounds();

    // Directional shield query: returns true when the E-shield is active and
    // a threat traveling along threatTravelDir (projectile/bomb velocity)
    // approaches from the front hemisphere — i.e. travel direction opposes
    // the ship's nose. Rear-hemisphere threats return false and still damage.
    bool DirectionShieldBlocks(Vector2 threatTravelDir) const;

    // Weapon selection by slot index (0=AutoCannon, 1=BigSpaceGun,
    // 2=Rocket, 3=Zapper) — the single path used by BOTH the number
    // keys and the HUD slot clicks. Enforces every unlock gate
    // (Wave-1 Weapon 2, Weapon5 Rocket reward, Final-Round Zapper)
    // and the Orbit Splash selection lock; locked/out-of-range presses
    // are ignored entirely, so callers never need their own checks.
    void SelectWeapon(int slotIndex);

    // Identifies WHICH active shield stops a threat traveling along
    // threatTravelDir, or PlayerShieldKind::None when damage gets through.
    // Same coverage rules and priority order as ShieldBlocksThreat.
    PlayerShieldKind IdentifyBlockingShield(Vector2 threatTravelDir) const;

    // Combined shield query: true when ANY active shield stops a threat
    // traveling along threatTravelDir. Covers the stone shield (all
    // directions), the E-key front+side shield, and the boost front shield.
    // Callers pass the direction damage travels toward the player.
    bool ShieldBlocksThreat(Vector2 threatTravelDir) const;
    // ------------------------------------------------------------------------
    // Constructor
    // Initializes the player's position, world limits, and movement physics.
    // ------------------------------------------------------------------------
    Player(Vector2 startPosition = { 400.0f, 300.0f },
        float worldWidth = 800.0f,
        float worldHeight = 600.0f,
        const UnlockProgress* sessionUnlocks = nullptr);

    // Releases the hull textures loaded by the constructor.
    ~Player();

    // ------------------------------------------------------------------------
    // Update
    // Call every frame. Performs:
    //  1. Mouse rotation calculations.
    //  2. Input gathering (W = forward, S = reverse).
    //  3. Velocity integration & acceleration.
    //  4. Natural linear drag / damping.
    //  5. Maximum speed clamp.
    //  6. Position integration and boundary enforcement.
    // ------------------------------------------------------------------------
    // Player reads the camera only to convert mouse screen coordinates to world coordinates
    void Update(float dt, const Camera2D& camera);

    // Applies damage from any source (enemy, asteroid, boss, debug).
    // Clamps health to [0, MAX] and marks the player dead at zero.
    void TakeDamage(float damageAmount);

    // Restores health by amount, clamped to PLAYER_MAX_HEALTH.
    // Does not interact with invulnerability. Ignored while dead.
    void Heal(float healAmount);

    // Renders the HUD health bar in screen space (fixed position).
    // Reads m_health internally — no getters needed.
    void DrawHealthBar() const;

    // Critical-health screen effect: subtle heartbeat darkening pulse.
    // Screen-space overlay drawn by Game after the world, before the HUD.
    // Active only while 0 < health <= CRITICAL_HEALTH_THRESHOLD and alive.
    void DrawCriticalHealthFX() const;

    // Renders the HUD acceleration energy bar in screen space (fixed position).
    void DrawEnergyBar() const;

    // Resets the player to its spawn state: position, health, rotation
    // toward the mouse, and clears acceleration/shooting state. Only valid when dead.
    void Respawn(const Camera2D& camera);

    // ------------------------------------------------------------------------
    // Draw
    // Renders the hull sprite (damage state from current health) and thruster exhaust.
    // ------------------------------------------------------------------------
    void Draw() const;

    // no use of setters and getters to keep highly security and respect the encapsulation fondumental
};