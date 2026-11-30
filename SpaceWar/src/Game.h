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

    // Starfield decoration scattered across the world
    struct Star
    {
        Vector2 position;
        float   radius;
        unsigned char alpha;
    };
    std::vector<Star> m_stars;
    std::vector<Bullet> m_bullets; // Active player projectiles
    std::vector<EnemyProjectile> m_enemyProjectiles; // Active enemy shots
    std::vector<Bomb> m_bombs; // Bomber-launched bombs (independent of Bomber)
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
    Enemy m_testEnemy; // Milestone 1: single test enemy (rear chaser)
    EnemyInterceptor m_testEnemy2; // Front interceptor test enemy
    EnemyBomber m_bomber; // Type 3: slow world-wide wanderer (Phase 1)

    // Exclusive contact engagement: only ONE enemy may overlap the player.
    // m_contactOwner: 0 = none, 1 = Enemy Type 1, 2 = Enemy Type 2.
    int m_contactOwner;

    // Runtime enable toggles (keys 1/2): a disabled enemy freezes in place,
    // is not drawn, cannot shoot or deal contact damage, and is excluded
    // from engagement, bullet hits, and respawning. Type 3 is unaffected.
    bool m_enemy1Enabled;
    bool m_enemy2Enabled;

    // Enemy activation delay (game start / player respawn) and per-enemy
    // respawn timers after destruction.
    float m_enemyActivateTimer;
    float m_enemy1RespawnTimer;
    float m_enemy2RespawnTimer;
    float m_bomberRespawnTimer; // Bomber (Type 3) respawn countdown

    // Scoring: total score + per-type kill counters (persist across respawns)
    int m_score;
    int m_t1Kills;
    int m_t2Kills;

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
    void TriggerAsteroidExplosionSound(); // one-shot blast SFX, qualifying events only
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

    // Projectile management
    void SpawnPlayerBullet();
    void UpdateBullets(float dt);
    void UpdateEnemyProjectiles(float dt);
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

    // Enemy spawn repositioning + exclusive contact engagement
    void RepositionEnemiesInView();
    bool TryFindEnemySpawnPos(Vector2 viewCenter, const std::vector<Vector2>& avoidPos,
                              Vector2& outPos) const;
    void UpdateEnemyContacts();
    void CheckBulletEnemyHits();
    void UpdateEnemyRespawns(float dt);
    void UpdateBomberRespawn(float dt);
    bool TryFindBomberSpawnPos(Vector2& outPos) const;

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