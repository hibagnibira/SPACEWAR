// Game.h
// Purpose: Defines the Game class, which is the central coordinator for SPACEWAR.
// It owns the main game state, the player, all active projectiles, enemies,
// asteroids, the boss, and the AssetManager.
//
// GameState Enum:
// - Menu: Title screen / main menu.
// - Playing: Active gameplay.
// - Paused: Game paused by the player.
// - GameOver: Player defeated.
// - Victory: Boss defeated.
//
// Attributes:
// - screenWidth: Width of the game window in pixels.
// - screenHeight: Height of the game window in pixels.
// - currentState: Current state of the game (Menu, Playing, Paused, GameOver, Victory).
// - player: The player-controlled spaceship.
// - bullets: Collection of active player and enemy bullets.
// - enemies: Collection of active standard enemy spaceships.
// - asteroids: Collection of active asteroid obstacles.
// - boss: The main boss enemy.
// - assetManager: Centralized manager for textures, fonts, and audio.
//
// Methods:
// - Init(): Initializes the window, assets, and starting game objects.
// - Run(): Executes the main game loop.
// - Update(float deltaTime): Updates all active game objects for the current frame.
// - Draw(): Renders the current game state and all active objects.
// - HandleInput(): Processes global input (e.g., pause, menu navigation).
// - CheckCollisions(): Checks and resolves collisions between entities.
// - SpawnEnemies(): Spawns new enemy waves and asteroids.
// - ChangeGameState(GameState newState): Transitions between game states.

#pragma once

#include <vector>
#include "Player.h"
#include "Bullet.h"
#include "Enemy.h"
#include "Asteroid.h"
#include "Boss.h"
#include "AssetManager.h"
#include "HealingStone.h"
#include "EnemyInterceptor.h"
#include "EnemyProjectile.h"
#include "EnemyBomber.h"
#include "Bomb.h"
#include "ProjectileSkin.h"
#include "ProjectileImpact.h"
#include "SpaceBackground.h"

enum class GameState
{
    Menu,
    Playing,
    Paused,
    GameOver,
    Victory
};

#include "raylib.h"
#include "Player.h"

class Game
{

    // Black-hole contact screen flash length (seconds = 1000ms).
    static constexpr float BLACK_HOLE_FLASH_DURATION = 1.0f;

private:
    int   m_screenWidth;
    int   m_screenHeight;
    float m_worldWidth;
    float m_worldHeight;

    Player   m_player; // Game owns the Player instance
    Camera2D m_camera; // Game owns and manages the Camera2D instance
    float m_cameraPulseTimer; // Critical-health tremor clock (dt-driven)
    float m_accelZoomOut;     // Smoothed acceleration/boost zoom-out offset (temporary)

    // Camera shake: events add amplitude (clamped), it decays smoothly to
    // zero, and a jitter offset is applied to camera.target each frame —
    // never touches the follow logic or the base zoom.
    float m_shakeAmp;   // current amplitude in world px (0 = inactive)
    float m_shakeTime;  // jitter waveform clock
    bool  m_playerWasDead; // rising-edge detector for the death shake

    void AddCameraShake(float intensity);
    SpaceBackground m_background; // Hybrid infinite backdrop (textures + decor)

    // Starfield decoration: generated deterministically per chunk around
    // the camera at draw time (infinite world — nothing is stored).
    std::vector<Bullet> m_bullets; // Active player projectiles
    std::vector<EnemyProjectile> m_enemyProjectiles; // Active enemy shots
    std::vector<ProjectileImpact> m_projImpacts;     // One-shot hit bursts
    std::vector<Bomb> m_bombs; // Bomber-launched bombs (independent of Bomber)

    // Delayed enemy shots (Torpedo Ship's two-shot sequence): a fired shot
    // whose second projectile is queued for a short delay. `form` mirrors
    // the shooter's visual variant so a form toggle can cancel its queue.
    struct PendingEnemyShot
    {
        Vector2 spawnPos;
        Vector2 velocity;
        Color   color;
        float   damage;
        const ProjectileSkin* skin;
        const ProjectileSkin* impactSkin;
        float   timer;
        int     form;
    };
    std::vector<PendingEnemyShot> m_pendingShots;

    // Enemy projectile/impact sprite strips — loaded once, shared by all shots.
    ProjectileSkin m_projSkinType1;   // Type 1 flight (Ansimuz Charged strip)
    ProjectileSkin m_projSkinType2;   // Type 2 flight (Ansimuz Crossed strip)
    ProjectileSkin m_impactSkinType1; // Type 1 hit burst (Ansimuz Hits-2 strip)
    ProjectileSkin m_impactSkinType2; // Type 2 hit burst (Ansimuz hits-4 strip)
    ProjectileSkin m_projSkinFrigate;   // Frigate flight (Ansimuz Pulse strip)
    ProjectileSkin m_impactSkinFrigate; // Frigate hit burst (Ansimuz hits-1 strip)
    ProjectileSkin m_projSkinTorpedo;   // Torpedo flight (Ansimuz spark strip)
    ProjectileSkin m_impactSkinTorpedo; // Torpedo hit burst (Ansimuz Hits-6 strip)
    ProjectileSkin m_projSkinT2Frigate;   // Type 2 Frigate flight (Ansimuz waveform strip)
    ProjectileSkin m_impactSkinT2Frigate; // Type 2 Frigate hit burst (Ansimuz Hits-5 strip)
    ProjectileSkin m_projSkinT2Fighter;   // Type 2 Fighter flight (Ansimuz Bolt strip)
    ProjectileSkin m_impactSkinT2Fighter; // Type 2 Fighter hit burst (Ansimuz Hits-3 strip)

    std::vector<HealingStone> m_healingStones; // Active healing pickups
    float m_stoneSpawnTimer;                   // Countdown to next spawn attempt

    // Asteroids: environmental hazards drifting through the world.
    // Game owns the collection, spawning, culling, and collision checks;
    // each Asteroid owns its own movement/rotation/health/sprite.
    std::vector<Asteroid> m_asteroids;
    float m_asteroidSpawnTimer; // Countdown to next asteroid spawn

    // Asteroid destruction FX: rock-colored debris chips + brief sparks,
    // spawned once per kill, limited lifetime (GameFX.cpp).
    struct AsteroidDebris
    {
        Vector2 position;
        Vector2 velocity;
        float   life;
        float   maxLife;
        float   size;
        Color   color;
    };
    std::vector<AsteroidDebris> m_asteroidDebris;

    // Asteroid blast FX: one expanding shockwave ring + flash per
    // destruction event (projectile kill or asteroid-asteroid collision).
    struct AsteroidBlast
    {
        Vector2 position;
        float   radius;   // blast radius scaled to the destroyed rock
        float   timer;
    };
    std::vector<AsteroidBlast> m_asteroidBlasts;

    // Asteroid explosion FX: one animated enemy-destruction sprite strip
    // per asteroid-asteroid collision. Lives independently of the rocks so
    // corpses can be culled while the explosion keeps playing (GameFX.cpp).
    struct AsteroidExplosion
    {
        Vector2 position;
        float   timer;  // seconds since spawn
        int     strip;  // index into the explosion strip table
        float   scale;  // world pixels per source pixel
    };
    std::vector<AsteroidExplosion> m_asteroidExplosions;

    // Enemy destruction FX: one animated pack "Destruction" strip per enemy
    // kill, matched to the enemy's hull variant (textures in GameFX.cpp).
    struct EnemyExplosion
    {
        Vector2 position;
        float   timer;  // seconds since spawn
        int     strip;  // index into the enemy destruction strip table
        float   scale;  // world pixels per source pixel
        // >= 0 overrides the strip's baked startFrame (bomb finale needs
        // Fighter Destruction from frame 3; enemy kills keep strip default).
        int     startFrameOverride = -1;
    };
    std::vector<EnemyExplosion> m_enemyExplosions;

    // Critical-health meteor rain (health < 10%): rocks spawn above the
    // camera view and fall vertically. They are ordinary Asteroids flagged
    // isMeteor, so every existing collision/destruction rule applies.
    float m_rainSpawnTimer;

    // Meteor flame trail: short-lived procedural particles emitted behind
    // each falling rock. Pure FX — no gameplay effect.
    struct MeteorFlame
    {
        Vector2 position;
        Vector2 velocity;
        float   life;
        float   maxLife;
        float   size;
        Color   color;
    };
    std::vector<MeteorFlame> m_meteorFlames;

    // Cosmic energy gathering FX: white/cyan/pale-blue motes that spiral
    // inward around the ship after a black-hole teleport, complementing
    // the respawn materialization. Armed ONLY by CheckBlackHoleContact —
    // a normal R-respawn does not produce it.
    struct CosmicMote
    {
        Vector2 position;
        Vector2 velocity;
        float   life;
        float   maxLife;
        float   size;
        Color   color;
    };
    std::vector<CosmicMote> m_cosmicMotes;
    float m_cosmicGatherTimer; // >0 while the gathering effect is active

    // Galaxy transportation (T key): timed warp sequence owned by Game.
    // m_transportTimer > 0 while active; the player is relocated once at
    // peak galaxy coverage. No Player state is reset — only m_position
    // and the camera target change.
    float m_transportTimer;
    bool  m_transportRelocated; // destination applied at peak coverage

    // Black-hole relocation: short cooldown so one physical contact can't
    // retrigger the jump (or spam validation) on consecutive frames.
    float m_blackHoleCooldown;
    float m_blackHoleFlashTimer; // 1s screen flash armed on hole contact

    // Healing-stone collection FX: lightweight homing particles + burst
    // rings spawned once per pickup, plus a brief yellow glow on the player.
    struct CollectParticle
    {
        Vector2 position;
        Vector2 velocity;
        float   life;
        float   maxLife;
        Color   color;
    };
    struct CollectBurst
    {
        Vector2 position;
        float   timer;
    };
    std::vector<CollectParticle> m_collectParticles;
    std::vector<CollectBurst>    m_collectBursts;
    float m_healGlowTimer;

    // Shield impact FX: one entry per projectile stopped by a shield —
    // bright flash + expanding ripple at the contact point, tinted by
    // the shield layer that blocked it.
    struct ShieldImpact
    {
        Vector2 position;
        Color   color;
        float   timer;
    };
    std::vector<ShieldImpact> m_shieldImpacts;
    Enemy m_testEnemy; // Type 1 form: Fighter (variant 0, follow-behind)
    Enemy m_frigate;   // Type 1 form: Frigate (variant 1, orbit + fire)
    Enemy m_torpedoShip; // Type 1 form: Torpedo Ship (variant 2, sweep + heavy shots)
    EnemyInterceptor m_testEnemy2; // Type 2 Torpedo Ship (variant 0, follow-behind)
    EnemyInterceptor m_enemy2Frigate; // Type 2 Frigate (variant 1, flank passes)
    EnemyInterceptor m_enemy2Fighter; // Type 2 Fighter (variant 2, strafe follow)
    EnemyBomber m_bomber; // Type 3: slow world-wide wanderer (Phase 1)

    // Runtime enable toggles (keys 1/7/8 for the Type 1 forms, 2 for
    // Type 2): a disabled enemy freezes in place,
    // is not drawn, cannot shoot, and is excluded
    // from engagement, bullet hits, and respawning. Type 3 is unaffected.
    bool m_enemy1Enabled;   // Fighter
    bool m_frigateEnabled;
    bool m_torpedoEnabled;
    bool m_enemy2Enabled;   // Type 2 Torpedo Ship
    bool m_enemy2FrigateEnabled;
    bool m_enemy2FighterEnabled;

    // Enemy activation delay (game start / player respawn) and per-enemy
    // respawn timers after destruction.
    float m_enemyActivateTimer;
    float m_enemy1RespawnTimer;
    float m_frigateRespawnTimer;
    float m_torpedoRespawnTimer;
    float m_enemy2RespawnTimer;
    float m_enemy2FrigateRespawnTimer;
    float m_enemy2FighterRespawnTimer;
    float m_bomberRespawnTimer; // Bomber (Type 3) respawn countdown

    // Wave progression: Wave 1 fields three enemies — the Type 1 Fighter
    // and Type 3 Bomber spawn together when the announcement ends, then
    // the Type 2 Torpedo Ship appears the moment the Fighter is destroyed.
    // The Bomber fights independently throughout; the wave completes only
    // after ALL THREE are destroyed. Announcement is the intro stage
    // (centered "WAVE n" text, no enemies); Finishing is the tail stage
    // where the T1->T2 sequence is done and only the Bomber remains;
    // Complete is terminal for now (Wave 2 is not implemented).
    // m_waveNumber makes the announcement text data-driven for future waves.
    enum class WaveStage { Announcement, Fighter, TorpedoShip, Finishing, Complete };
    WaveStage m_wave1Stage;
    int       m_waveNumber;
    float     m_waveAnnouncementTimer; // seconds left on the intro text

    // Wave-1 playtime: accumulates only while a wave stage is active —
    // the intro countdown and respawn preparation are excluded. Frozen
    // at genuine completion; the final MM:SS stays visible on the HUD.
    float m_wave1Timer;
    bool  m_wave1TimerRunning;

    // Post-respawn preparation: armed once when the player respawns; while
    // > 0 enemies hold position and cannot attack or deal contact damage.
    float m_respawnPrepTimer;

    // Scoring: total score + per-type kill counters (persist across respawns)
    int m_score;
    int m_t1Kills;
    int m_t2Kills;

    // Wave-1 genuine-kill tracking: set ONLY when the player's projectile
    // lands the killing blow on the wave roster slot (Fighter / Torpedo
    // Ship / Bomber). Environmental deaths — player rams, Bomber mutual
    // destruction — never set these, so wave stages cannot advance on a
    // non-player kill; the victim simply respawns and stays pending.
    bool m_t1Defeated;
    bool m_t2Defeated;
    bool m_t3Defeated;

    // Internal helper to smoothly move camera.target toward m_player.m_position
    void UpdateCamera(float dt);

    // Asteroid management
    void UpdateAsteroids(float dt);
    void SpawnAsteroid();
    void CollideAsteroidPairs();        // asteroid-asteroid destructive collisions
    void ResolvePlayerAsteroidContact(); // solid push-out/slide + damage
    void UpdateAsteroidFX(float dt);
    void SpawnAsteroidDebris(Vector2 pos, float radius);
    void SpawnAsteroidBlast(Vector2 pos, float radius);
    void SpawnAsteroidExplosion(Vector2 pos, float collisionReach);
    // enemyKind: 1 = Type 1, 2 = Type 2, 3 = Bomber; variant = skin index.
    void SpawnEnemyExplosion(Vector2 pos, int enemyKind, int variant, float drawSize);
    // Bomb finale: Fighter Destruction strip (enemy 1 pack, index 0) played
    // from frame 3, centered exactly on the detonation point.
    void SpawnBombExplosion(Vector2 pos, float worldSize);
    void TriggerAsteroidExplosionSound(); // one-shot blast SFX, qualifying events only
    void PlayEnemyShootSound();   // GameFX.cpp — shared enemy fire SFX (all forms)
    void PlayStoneTouchSound();   // GameFX.cpp — shielded asteroid contact SFX
    void UpdateAsteroidRain(float dt);  // critical-health meteor spawning + flame emission
    void SpawnMeteor();                 // one falling rock above the camera view
    void DrawMeteorFlames() const;      // GameFX.cpp — flame trails behind meteors
    void UpdateCosmicGather(float dt);  // GameFX.cpp — mote steering/emission/aging
    void DrawCosmicGather() const;      // GameFX.cpp — glow motes over the ship
    void DrawBlackHoleFlash() const;    // GameFX.cpp — 1s screen flash on contact

    // Galaxy transportation (T key)
    void UpdateTransport(float dt);                    // warp timer + relocation
    void CheckBlackHoleContact(float dt);              // galaxy-center hole -> relocate
    bool TryFindTransportDestination(Vector2& outPos) const; // validated random spot
    void DrawTransportWarp() const;                    // screen-space galaxy transition
    void DrawAsteroidDebris() const;
    void DrawAsteroidBlasts() const;
    void DrawAsteroidExplosions() const;
    void DrawEnemyExplosions() const;

    // Projectile management
    void SpawnPlayerBullet();
    // Close-range firing assist: returns the position of the closest live,
    // enabled enemy within AUTO_TARGET_RANGE of the ship — evaluated once
    // per shot, never continuously. False when nothing qualifies.
    bool FindAutoTargetEnemy(Vector2& outPos) const;
    void UpdateBullets(float dt);
    // Critical-health suppression: while active, all enemies retreat
    // outside the camera view, cannot fire, and cannot respawn; in-flight
    // enemy shots/bombs cannot damage the player. Stays active for a
    // 3-second recovery hold after health rises back above
    // CRITICAL_HEALTH_THRESHOLD — a drop back to <=10% re-arms it
    // instantly and resets the timer.
    //
    // SHARED CONTRACT for every current and future enemy form: the flag
    // gates the single enemy-update block in Game::Update — an enemy's
    // Update() (the only place its fire flag can be set) never runs while
    // suppressed, so no form can bypass the restriction. New forms added
    // to that block inherit the behaviour automatically; do not spawn
    // projectiles for an enemy anywhere else.
    bool  m_enemiesSuppressed = false;
    float m_recoveryTimer = 0.0f;

    void UpdateEnemySuppression(float dt);
    void UpdateEnemyRetreat(float dt);
    void UpdateEnemyProjectiles(float dt);
    void UpdateProjectileImpacts(float dt);
    void UpdatePendingShots(float dt);
    // Shared Type 1 firing path: launches the projectile toward the enemy's
    // aim point; secondShotDelay > 0 queues a follow-up shot (Torpedo Ship).
    void FireEnemyProjectile(Enemy& enemy, const ProjectileSkin* skin,
                             const ProjectileSkin* impactSkin, float projSpeed,
                             float damage, Color color, float secondShotDelay);
    // Shared Type 2 firing path: launches one shot at the player plus
    // (burstCount - 1) staggered follow-ups via the pending-shot queue.
    void FireInterceptorProjectile(EnemyInterceptor& enemy,
                                   const ProjectileSkin* skin,
                                   const ProjectileSkin* impactSkin,
                                   float projSpeed, float damage, Color color,
                                   int burstCount);
    void UpdateBombs(float dt);

    // Healing stone management
    void UpdateHealingStones(float dt);
    void TrySpawnHealingStone();
    bool TryFindStoneSpawnPos(Vector2& outPos) const;
    void UpdateCollectEffects(float dt);
    void SpawnStoneCollectEffect(Vector2 pos);
    void UpdateShieldImpacts(float dt);
    void DrawReticle() const; // minimalist cyan crosshair at the mouse
    void DrawHealGlow() const;      // GameFX.cpp — golden bloom behind ship
    void DrawCollectEffects() const; // GameFX.cpp — bursts + homing motes
    void DrawShieldImpacts() const;  // GameFX.cpp — flash + ripple per block

    // Enemy spawn repositioning
    void RepositionEnemiesInView();
    bool TryFindEnemySpawnPos(Vector2 viewCenter, const std::vector<Vector2>& avoidPos,
                              Vector2& outPos,
                              float asteroidClearance = 0.0f) const;
    void CheckEnemyPlayerContacts();
    void ResolveBomberMutualDestruction(); // Bomber vs enemy/asteroid: both die
    void CheckBulletEnemyHits();
    void UpdateEnemyRespawns(float dt);
    void UpdateBomberRespawn(float dt);
    void UpdateWave1(float dt); // Wave stage transitions + sequential spawn

    // True while the Bomber (Type 3) may act: every stage after the
    // announcement (it spawns alongside the Fighter and fights
    // independently) and in the post-wave sandbox (Complete).
    // Centralizes the stage check so every Bomber touchpoint stays consistent.
    bool BomberActive() const;
    bool TryFindBomberSpawnPos(Vector2& outPos) const;
    // Adds this hazard's repulsion contribution to `avoid` (Bomber steering
    // hint) — weighted by proximity out to hazard radius + Bomber radius +
    // BOMBER_AVOID_MARGIN.
    void AccumulateBomberAvoidance(Vector2& avoid, Vector2 hazardPos,
                                   float hazardRadius) const;

public:
    Game(int screenWidth = 1280, int screenHeight = 720);
    ~Game() = default;

    // Initializes the player, world dimensions, and camera parameters
    void Init();

    // Runs per-frame logic: updates player and smoothly interpolates the camera
    void Update(float dt);

    // Coordinates rendering: world inside BeginMode2D, HUD/UI outside
    void Draw();
};