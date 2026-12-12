// ----------------------------------------------------------------------------
// Game.h — SPACEWAR central game coordinator
//
// Game owns the entire run: the world (camera, background, asteroid
// field, black hole, galaxy transport), every combatant and projectile,
// the six-wave progression state machines (Wave 1-5 + Final Round boss),
// the life/score/run-timer bookkeeping, and every screen-level overlay
// (Main Menu, Pause, Options, Redeem, Storyline, Game Over, Victory,
// dev menu). main.cpp only creates the window/audio device and calls
// Game::Init/Run; all state transitions funnel through Update() and all
// rendering through Draw().
// ----------------------------------------------------------------------------
//
// Screens and their update gates (checked in order inside Update):
//   Main Menu -> Storyline intro -> waves 1-5 -> Final Round ->
//   Game Over / Victory -> back to Main Menu. Pause, Redeem, dev menu,
//   TRY AGAIN, and wave-transition holds suspend subsets of gameplay
//   without leaving the run.
//
// Lifetime: constructed once after raylib init; member objects own
// their own GPU/audio resources (RAII unload in destructors).

#pragma once

#include <vector>
#include <memory>
#include "Player.h"
#include "Bullet.h"
#include "Enemy.h"
#include "Asteroid.h"
#include "Boss.h"
#include "HealingStone.h"
#include "Wave4Stone.h"
#include "MagnetStone.h"
#include "TeleportGalaxy.h"
#include "EnemyInterceptor.h"
#include "EnemyProjectile.h"
#include "EnemyBomber.h"
#include "Bomb.h"
#include "ProjectileSkin.h"
#include "ProjectileImpact.h"
#include "SpaceBackground.h"
#include "UnlockProgress.h"
#include "HighScore.h"
#include "MainMenu.h"
#include "PauseMenu.h"
#include "RedeemScreen.h"
#include "GameOverMenu.h"
#include "VictoryMenu.h"
#include "MusicDirector.h"

// Commander transmission for the storyline intro. Shared by
// Game::UpdateStoryline (typewriter advancement + click handling) and
// Game::DrawStoryline (rendering) so the script lives in exactly one
// place. Exact wording is contractual — do not rephrase.
inline constexpr const char* STORYLINE_LINES[] =
{
    "The outer colonies have gone silent. Whatever crossed our borders isn't passing through. It's coming here.",
    "We've lost contact with entire defense sectors.",
    "Our fleets have fallen, and Earth is running out of time.",
    "We've faced threats before, but nothing like this.",
    "They're not here to conquer territory. They're here to claim a new home.",
    "You know what's at stake.",
    "You've always been our strongest line of defense, and right now, you're all we have left.",
    "I'm not asking you to win a war alone.",
    "I'm asking you to give Earth a chance.",
    "Hold the line, pilot. Earth is counting on you."
};
inline constexpr int STORYLINE_LINE_COUNT =
    static_cast<int>(sizeof(STORYLINE_LINES) / sizeof(STORYLINE_LINES[0]));

#include "raylib.h"
#include "Player.h"

// Storyline SKIP button: small plate at the top-right corner, outside
// the bottom-anchored dialogue panel. Shared by Game::UpdateStoryline
// (hit-test) and Game::DrawStoryline (draw + hover feedback), same
// pattern as PointInPauseIcon in UiKit.h.
constexpr int STORY_SKIP_WIDTH  = 96;
constexpr int STORY_SKIP_HEIGHT = 34;
constexpr int STORY_SKIP_MARGIN = 20;
inline Rectangle StorySkipRect()
{
    return Rectangle{
        static_cast<float>(GetScreenWidth()) - STORY_SKIP_MARGIN - STORY_SKIP_WIDTH,
        static_cast<float>(STORY_SKIP_MARGIN),
        static_cast<float>(STORY_SKIP_WIDTH),
        static_cast<float>(STORY_SKIP_HEIGHT) };
}
inline bool PointInStorySkip(Vector2 p)
{
    const Rectangle r = StorySkipRect();
    return p.x >= r.x && p.x <= r.x + r.width &&
           p.y >= r.y && p.y <= r.y + r.height;
}

// Central coordinator: owns the world, all entities, wave
// progression, run bookkeeping, and every screen overlay.
class Game
{

    // Black-hole contact screen flash length (seconds = 1000ms).
    static constexpr float BLACK_HOLE_FLASH_DURATION = 1.0f;
    // Galaxy-collect screen flash length — same 1s envelope, pure white.
    static constexpr float GALAXY_FLASH_DURATION = 1.0f;

private:
    int   m_screenWidth;
    int   m_screenHeight;
    float m_worldWidth;
    float m_worldHeight;

    // Main Menu state: owns the title screen artwork/input and reports a
    // single Action per frame. While m_mainMenuOpen is set, Update()
    // returns before any gameplay code and Draw() renders only the menu —
    // a real game state, not an overlay on live gameplay.
    MainMenu m_mainMenu;
    bool     m_mainMenuOpen;

    // Pause Menu state: owns the centred overlay (RESUME / OPTIONS /
    // MAIN MENU + confirmation) and reports a single Action per frame.
    // While m_paused is set every gameplay update is suspended exactly
    // like the dev menu; the HUD menu icon opens it (only where
    // CanOpenPauseMenu allows) and only its own actions close it —
    // ESC still quits the application.
    PauseMenu m_pauseMenu;

    // GAME OVER menu (third-life loss): owns the frozen end-of-run
    // screen — STATS / MAIN MENU / QUIT tabs from "game over
    // assets.png". While m_gameOver is set every gameplay update is
    // suspended exactly like the pause menu; the menu reports a single
    // Action per Update() and Game performs the real transition.
    // m_gameOverCursorOn edge-tracks the OS cursor hand-off so
    // EnableCursor is issued exactly once per game-over entry.
    GameOverMenu m_gameOverMenu;
    bool         m_gameOverCursorOn = false;

    // VICTORY menu (Final Boss defeated): owns the frozen end-of-run
    // screen — STATS / MAIN MENU / QUIT tabs from "victory
    // asset.png". Same contract as the GAME OVER menu: every gameplay
    // update is suspended while it is armed and it reports a single
    // Action per Update(). m_victoryCursorOn edge-tracks the OS cursor
    // hand-off exactly once per victory entry.
    VictoryMenu m_victoryMenu;
    bool        m_victoryCursorOn = false;
    // Developer-testing override: the F10 "CODE VICTORY" entry arms the
    // same menu + freeze without completing the Final Round — run state
    // is otherwise untouched, and any wave jump clears it.
    bool        m_victoryOverride = false;

    // Background music: the director owns both looping streams and
    // crossfades between them; Game only reports which screen is
    // showing once per frame in Update().
    MusicDirector m_music;

    // Wave-reward redeem overlay: opens the moment a wave completes
    // (and on dev-menu jumps to wave N>1, showing wave N-1's cards).
    // While IsOpen() every gameplay update is suspended exactly like
    // the pause menu; LEFT ARROW can reopen the latest set after a
    // 10s cooldown.
    RedeemScreen m_redeem;

    // Session unlock registry (declared before m_player so it is
    // constructed first — Game passes its address into the Player ctor).
    // Session-scoped only: nothing persists to disk.
    UnlockProgress m_unlocks;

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

    // Wave-5 completion rewards — live only during the Final Round:
    // Teleport Galaxy (spawns once at boss <=25% HP, teleports the player
    // to the boss's far side) and Magnet Stone (20s spawn cycle, 6s
    // lifetime, grants a 10s arena-wide stone attraction).
    std::vector<TeleportGalaxy> m_bossGalaxies; // at most one, single-use
    bool  m_bossGalaxySpawned;   // one spawn per Final Round battle
    std::vector<MagnetStone> m_magnetStones;    // at most one at a time
    float m_magnetStoneSpawnTimer; // 20s spawn cycle countdown
    float m_magnetTimer;          // >0: attraction effect seconds remaining

    // Wave-4 special abilities: collectible stones + their effects.
    // DamageBooster stones spawn randomly in the arena; Energy stones
    // drop from defeated enemies. Both expire after W4_STONE_LIFETIME.
    std::vector<Wave4Stone> m_w4Stones;   // Active booster/energy pickups
    float m_w4StoneSpawnTimer;            // Countdown to next booster spawn
    float m_damageBoostTimer;             // >0: x2 weapon damage remaining (s)
    int   m_energyWaveCharge;             // Energy Stones banked (0..10)
    float m_energyWaveFxTimer;            // Expansion-ring animation left (s)
    Vector2 m_energyWaveOrigin;           // Ring centre (player pos at cast)
    bool  m_energyWaveCharging;           // Q held at full charge: ring growing
    float m_energyWaveChargeRadius;       // Current charging-ring radius (px)
    std::vector<char> m_w4DropWasAlive;   // per-slot alive edge tracking
    bool  m_w4T3WasAlive;                 // m_bomber alive edge tracking
    bool  m_w4T3bWasAlive;                // m_bomber2 alive edge tracking
    std::vector<char> m_w5DropWasAlive;   // per-slot alive edge tracking (W5)
    bool  m_w5T3WasAlive;                 // m_bomber alive edge tracking (W5)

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

    // Galaxy transportation: timed warp sequence owned by Game (no key
    // binding — travel happens through galaxy portals).
    // m_transportTimer > 0 while active; the player is relocated once at
    // peak galaxy coverage. No Player state is reset — only m_position
    // and the camera target change.
    float m_transportTimer;
    bool  m_transportRelocated; // destination applied at peak coverage

    // Black-hole relocation: short cooldown so one physical contact can't
    // retrigger the jump (or spam validation) on consecutive frames.
    float m_blackHoleCooldown;
    float m_blackHoleFlashTimer; // 1s screen flash armed on hole contact
    float m_galaxyFlashTimer;    // 1s WHITE screen flash armed on galaxy collect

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

    // Runtime enable toggles (driven by wave logic and dev jumps — no
    // direct key bindings): a disabled enemy freezes in place,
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
    // Armed length of the CURRENT wave-start banner window (announcement
    // timer for Wave 1, shared prep hold for Waves 2-5, final banner for
    // the boss intro). DrawWaveIntro's fade envelope reads it so a
    // shortened TRY AGAIN return still fades in/out correctly.
    float     m_waveIntroWindow = 3.0f;
    // Set only by PerformRespawn's normal-level path: the next wave-intro
    // arm site consumes it to run the banner on the shortened
    // RESPAWN_WAVE_INTRO_SECONDS window instead of the usual 3s.
    bool      m_fastWaveIntro = false;

    // Continuous game playtime (testing): arms when Wave-1 gameplay begins
    // (after the intro), accumulates across every wave/mini-wave, excludes
    // all preparation periods, and is never reset by wave transitions or
    // enemy respawns. The value stays on the HUD for the whole run.
    float m_gameTimer;
    bool  m_gameTimerRunning;

    // Developer testing menu (F10): session-only wave-jump tool. While
    // open it owns all input and suspends every gameplay update. A wave
    // selection re-enters through the normal stage transitions, so it
    // can never grant wave-completion rewards.
    bool m_devMenuOpen;
    int  m_devMenuSelection;

    // Pause (top-right menu icon): while true every gameplay update is
    // suspended exactly like the dev menu; the Pause Menu owns input
    // until RESUME or a confirmed return to the Main Menu.
    bool m_paused;

    // Menu-button press feedback: stamped with GetTime() on every icon
    // click (pause and resume); DrawPauseIcon reads it for the brief
    // press animation — same pattern as Player's weapon-select stamp.
    double m_menuPressTime;

    // HUD status-icon column under the pause button: the currently
    // active ability/status effects ordered by activation start.
    // UpdateHudIconOrder rebuilds it from live state each frame —
    // entries are appended on the inactive->active edge and erased on
    // the reverse edge, so re-activations sort as new starts.
    enum class HudIconKind
    {
        Shield,        // any shield layer active (boost/E/stone)
        EnergyWave,    // expansion ring playing (m_energyWaveFxTimer)
        DamageBoost,   // m_damageBoostTimer > 0
        OrbitSplash,   // m_orbitSplashTimer > 0
        TimeSlow       // m_timeSlowTimer > 0
    };
    std::vector<HudIconKind> m_hudIconOrder;

    // Wave 2 progression: after Wave 1 completes, the shared 3s prep hold
    // (m_respawnPrepTimer) runs, then two consecutive mini-waves spawn —
    // MiniWave1: Type 1 Fighter + Type 2 Torpedo Ship; MiniWave2:
    // Type 2 Fighter + Type 1 Frigate. The Type 3 Bomber joins at the
    // start of Wave 2 and fights independently until genuinely defeated.
    // Each mini-wave completes only when BOTH of its enemies are genuinely
    // defeated by player projectiles; Wave 2 completes when all four
    // mini-wave kills AND the Bomber kill are registered.
    enum class Wave2Stage { Inactive, Prep, MiniWave1, MiniWave2, Complete };
    Wave2Stage m_wave2Stage;
    bool m_w2M1T1Defeated;  // MiniWave1 Type 1 Fighter  (m_testEnemy)
    bool m_w2M1T2Defeated;  // MiniWave1 Type 2 Torpedo (m_testEnemy2)
    bool m_w2M2T1Defeated;  // MiniWave2 Type 1 Frigate  (m_frigate)
    bool m_w2M2T2Defeated;  // MiniWave2 Type 2 Fighter (m_enemy2Fighter)
    bool m_w2T3Defeated;    // Wave-2 Bomber             (m_bomber)
    // Gap between the two mini-waves: armed to WAVE2_MINI_DELAY the frame
    // both MiniWave1 kills register; MiniWave2 spawns only after it
    // counts down. -1 = not armed.
    float m_w2MiniDelayTimer;

    // Wave 3 progression: after Wave 2 completes, the shared 3s prep hold
    // runs ("WAVE 3" intro), then ten Type 1/2 enemies arrive in random
    // groups of 2-3 under a 4-active cap, plus TWO independent Type 3
    // bombers — m_bomber as the environmental bomber (level 3) and
    // m_bomber2 as the targeted-sequence bomber (level 4). Wave 3
    // completes only after 5 genuine Type-1 kills + 5 genuine Type-2
    // kills AND both bombers' FINAL genuine kills (which can only count
    // once all ten Type 1/2 are down — earlier bomber kills respawn).
    enum class Wave3Stage { Inactive, Prep, Active, Complete };
    Wave3Stage m_wave3Stage;

    // One scheduled Type 1/2 combatant. type selects the class
    // (1 = Enemy, 2 = EnemyInterceptor); form is the variant index;
    // state: 0 = pending spawn, 1 = active, 2 = genuinely defeated.
    struct W3EnemySlot
    {
        int  type;
        int  form;
        int  miniWave;       // 0-3 — fixed 2-2-3-3 progression
        int  group;
        int  state;
        float spawnDelay;    // seconds on m_w3SpawnClock when it may arrive
        float respawnTimer;  // environmental-death respawn countdown (-1 idle)
        bool counted;        // genuine kill already registered
        std::unique_ptr<Enemy>            t1;
        std::unique_ptr<EnemyInterceptor> t2;
    };
    std::vector<W3EnemySlot> m_w3Roster; // exactly 10 entries
    int   m_w3MiniWave;       // current mini-wave index (0-3); -1 = not started
    float m_w3SpawnClock;      // per-mini-wave arrival clock
    int   m_w3T1Kills;         // genuine Type-1 kills this wave (need 5)
    int   m_w3T2Kills;         // genuine Type-2 kills this wave (need 5)

    // Wave-3 Type 3 pair. m_bomber = environmental (level 3), m_bomber2 =
    // targeted sequence (level 4). Early genuine kills respawn; the final
    // kill (only possible after all ten Type 1/2 are down) sets the flag.
    // Score is awarded once per bomber, on its first genuine kill.
    EnemyBomber m_bomber2;
    float m_w3T3EnvRespawnTimer;
    float m_w3T3TgtRespawnTimer;
    bool  m_w3T3EnvDefeated;   // environmental bomber's final kill registered
    bool  m_w3T3TgtDefeated;   // targeted bomber's final kill registered
    bool  m_w3T3EnvScored;
    bool  m_w3T3TgtScored;

    // Wave 4 progression: after Wave 3 completes, the shared 3s prep hold
    // runs ("WAVE 4" intro), then five Type 1 + five Type 2 enemies arrive
    // under the same 2-2-3-3 mini-wave director / 4-active cap as Wave 3,
    // plus ONE Type 3 tactical bomber (m_bomber at wave level 5). Its
    // attacks fire every 3s and each launch randomly picks either
    // current-position or predicted-position targeting — the Bomb itself
    // still locks its target at launch and never tracks. Wave 4 completes
    // only after 6 genuine Type-1 + 6 genuine Type-2 kills AND BOTH Type
    // 3 bombers' FINAL genuine kills (earlier bomber kills respawn).
    enum class Wave4Stage { Inactive, Prep, Active, Complete };
    Wave4Stage m_wave4Stage;

    // Wave 4 reuses the W3EnemySlot roster record — same slot semantics
    // (type/form/miniWave/state/respawnTimer/counted + owned enemy).
    std::vector<W3EnemySlot> m_w4Roster; // exactly 12 entries
    int   m_w4MiniWave;       // current mini-wave index (0-3); -1 = not started
    float m_w4SpawnClock;     // per-mini-wave arrival clock
    int   m_w4T1Kills;         // genuine Type-1 kills this wave (need 6)
    int   m_w4T2Kills;         // genuine Type-2 kills this wave (need 6)

    // Wave-4 Type 3s (TWO tactical bombers — m_bomber + m_bomber2, both at
    // wave level 5 with random A/B targeting). Early genuine kills
    // respawn; each bomber's final kill — only possible after all twelve
    // Type 1/2 are down — sets its own defeat flag. Score is awarded
    // once per bomber, on its first genuine kill.
    float m_w4T3RespawnTimer;
    float m_w4T3bRespawnTimer;
    bool  m_w4T3Defeated;      // m_bomber's final kill registered
    bool  m_w4T3bDefeated;     // m_bomber2's final kill registered
    bool  m_w4T3Scored;
    bool  m_w4T3bScored;

    // Wave 5 reuses the same stage shape: ONE Type 3 tactical bomber
    // (m_bomber at wave level 5, predicted-position targeting) plus a
    // SIX-mini-wave roster of 8 Type 1 + 8 Type 2 (2-2-2-3-3-4). Wave 5
    // completes only after all sixteen Type 1/2 genuine kills AND the
    // bomber's FINAL genuine kill — earlier kills respawn. It is the
    // terminal wave: Complete halts all gameplay permanently.
    enum class Wave5Stage { Inactive, Prep, Active, Complete };
    Wave5Stage m_wave5Stage;

    std::vector<W3EnemySlot> m_w5Roster; // exactly 16 entries
    int   m_w5MiniWave;       // current mini-wave index (0-5); -1 = not started
    float m_w5SpawnClock;     // per-mini-wave arrival clock
    int   m_w5T1Kills;         // genuine Type-1 kills this wave (need 8)
    int   m_w5T2Kills;         // genuine Type-2 kills this wave (need 8)

    // Final Round mini-waves: six 2-2-3-3-4-4 phases of Type 1/2 (18
    // total, 9+9 randomly mixed) reusing the shared W3EnemySlot roster
    // and spawn director. Per-mini-wave difficulty comes from wave
    // levels 8+miniWave inside the enemy classes; the boss keeps
    // attacking independently throughout.
    std::vector<W3EnemySlot> m_bossRoster; // exactly 18 entries
    int   m_bossMiniWave;     // cleared mini-wave count (0-6); 6 = all down
    float m_bossSpawnClock;   // per-mini-wave arrival clock
    int   m_bossT1Kills;      // genuine Type-1 kills this fight (score only)
    int   m_bossT2Kills;      // genuine Type-2 kills this fight (score only)

    // Final Round Type 3: the single tactical bomber (m_bomber at wave
    // level 9 — near-continuous predicted-position bombing, Wave-4
    // movement/bomb speed/damage). Independent lifecycle: any death
    // while mini-waves remain respawns after BOSS_T3_RESPAWN_DELAY; once
    // all six mini-waves are cleared the next death is final.
    float m_bossT3RespawnTimer; // 15s countdown (-1 idle, <=0 = fire now)
    bool  m_bossT3Defeated;     // final kill registered — never respawns
    bool  m_bossT3Scored;       // score awarded once
    bool  m_bossT3WasAlive;     // death-edge tracker for stone drops

    // Damage-Booster death-drop edge tracking for the boss roster —
    // same convention as m_w4DropWasAlive/m_w5DropWasAlive.
    std::vector<int> m_bossDropWasAlive;

    // Wave-5 Type 3 (the single tactical bomber — m_bomber). Early
    // genuine kills respawn; the final kill — only possible after all
    // sixteen Type 1/2 are down — sets the defeat flag. Score once.
    float m_w5T3RespawnTimer;
    bool  m_w5T3Defeated;
    bool  m_w5T3Scored;

    // Wave-5 Bomb Apocalypse: the lone tactical bomber occasionally
    // triggers an arena-wide environmental bomb event — random 10-20s
    // interval, ~1.5s alarm + red warning, then the whole visible view
    // fills with staggered-fuse bombs (radial chain detonation). State
    // machine: idle countdown -> warning -> spawn -> cooldown -> re-arm.
    float m_w5ApocTimer;      // idle seconds until next event (<=0 disarmed)
    float m_w5ApocWarnTimer;  // >0: warning phase remaining
    float m_w5ApocCooldown;   // >0: post-event delay before re-arming
    float m_w5ApocRedTimer;   // red warning flash remaining (visual only)

    // Reactive pressure: while an event is resolving, a significant
    // player relocation pulls a fresh bomb cluster in behind them.
    Vector2 m_w5ApocAnchorPos;    // player position at last evaluation
    float   m_w5ApocReactiveTimer;// cooldown before the next cluster
    int     m_w5ApocReactiveCount;// clusters spawned this event (capped)

    // Final Round (post-Wave-5 boss battle): armed the moment Wave 5
    // genuinely completes. wave5Stage stays Complete for the rest of the
    // session — this stage machine is what actually runs the endgame.
    // Inactive until Wave 5 completes; Game::Update only freezes once
    // BOTH wave5Stage and this stage are Complete.
    enum class FinalRoundStage { Inactive, Intro, Active, Defeat, Complete };
    FinalRoundStage m_finalRoundStage;
    float m_finalRoundTimer;    // intro/death stage clock (seconds)
    // FINAL BATTLE banner hold: armed by PrepareFinalRound, counts down
    // at the top of FinalRoundStage::Intro while the transition sprite
    // owns the screen and the boss stays parked (m_respawnPrepTimer
    // covers the same window, suppressing ordnance like wave Preps).
    float m_finalBattleBannerTimer;
    float m_bossContactCooldown; // seconds until the next zone hit can deal damage
    Boss  m_boss;               // the Final Round boss entity
    bool  m_bossShieldWasUp;    // shield edge detector for activate/deplete SFX

    // Player-hit spark FX: tiny one-shot strips from the Free Pixel Hit
    // pack, spawned on boss-projectile player hits and protected-zone
    // contact. Visual only — damage flows through Player::TakeDamage.
    struct HitSpark
    {
        Vector2 position;
        float   timer;   // seconds since spawn
    };
    std::vector<HitSpark> m_hitSparks;

    // Time Slow (SessionReward::TimeSlow — genuine Wave-4 completion
    // only): A activates a 5s effect freezing Wave-5 normal enemies and
    // sharply slowing enemy ordnance; 20s cooldown starts when the
    // effect ends and pauses while the player is dead. m_orbitSplashActive
    // is reserved for the future Orbit Splash ability — the two must
    // never overlap, so activation is rejected while it is set.
    float   m_timeSlowTimer;      // >0: effect seconds remaining
    float   m_timeSlowCooldown;   // >0: post-effect cooldown remaining
    bool    m_orbitSplashActive;  // Orbit Splash in progress (O-ability)
    // Orbit Splash state: 10s of rapid hull spin + mouse-follow position +
    // high-rate weapon fire through the normal bullet pipeline. Mutually
    // exclusive with Time Slow — each rejects activation while the other
    // runs, with independent cooldowns.
    float   m_orbitSplashTimer;      // >0: effect seconds remaining
    float   m_orbitSplashCooldown;   // >0: post-effect cooldown remaining
    float   m_orbitSplashFireTimer;  // countdown to next spiral shot
    int     m_orbitSplashShot;       // volley counter (rocket pair cycle)
    // Weapon-5 handoff: on activation the selected weapon is swapped to
    // Rocket (when legitimately unlocked) and the previous selection is
    // restored on every exit path — natural end, death, wave transition.
    Player::WeaponType m_orbitSplashPrevWeapon;
    bool    m_orbitSplashWeaponSaved;
    // Post-process resources (lazy): while Time Slow is active the whole
    // gameplay scene renders into m_timeSlowTarget and is blitted through
    // m_timeSlowShader for true desaturation; m_timeSlowZoom is the
    // smoothed zoom factor folded into the world camera for that pass.
    RenderTexture2D m_timeSlowTarget; // scene post-process target (lazy)
    Shader         m_timeSlowShader;  // vignette + grayscale scene shader
    float          m_timeSlowZoom;    // smoothed zoom factor (Time Slow)
    float          m_timeSlowGray;    // smoothed grayscale mix (Time Slow)
    int            m_timeSlowLocGray;      // cached uGrayscale location
    int            m_timeSlowLocVignette;  // cached uVignette location
    // Post-respawn preparation: armed once when the player respawns; while
    // > 0 enemies hold position and cannot attack or deal contact damage.
    float m_respawnPrepTimer;

    // Storyline intro: armed ONLY by StartNewGame (Main Menu START) —
    // never by dev-menu wave jumps or wave restarts. While
    // m_storylineTimer is >0 it acts as an arming flag (NOT a
    // countdown): Game::Update routes to UpdateStoryline and returns
    // before any gameplay code, so Wave 1's announcement cannot start
    // until the player finishes the dialogue and clicks through. The
    // dialogue itself is player-driven — m_storylineLine indexes the
    // current sentence and m_storylineReveal counts typed characters.
    Texture2D m_storyline{};
    float     m_storylineTimer = 0.0f;
    float     m_storylineFadeTimer = 0.0f;
    int       m_storylineLine = 0;
    float     m_storylineReveal = 0.0f;

    // Life-state sheet (assets/waves/life states.png): three sprites —
    // VICTORY / GAME OVER / TRY AGAIN. Only TRY AGAIN is used so far,
    // shown during the first part of a respawnable death (lives
    // remaining); the last-3s countdown and Game Over are unchanged.
    Texture2D m_lifeStates{};

    // 3-Life system: lives are shared across the entire run (Wave 1
    // through the Final Boss) and are lost ONLY when health reaches
    // zero — damage alone never costs a life. The third loss ends the
    // run in Game Over. m_respawnTimer counts the 5s auto-respawn delay
    // (last 3s show a placeholder 3-2-1). m_levelStartScore snapshots
    // the run score at each level's start so a normal-level death can
    // discard only that level's earnings — previous levels keep theirs.
    // The playtimer is run-wide and never rolls back. m_highScore
    // persists the best finished run (score + gameplay time).
    //
    // Heart-loss feedback: each lost life plays its 3-frame slice of the
    // provided heart strip ONCE at LIFE_ANIM_FPS on its HUD slot, then
    // the heart disappears. m_lifeAnimIndex is the animating slot
    // (-1 = none) and m_lifeAnimTimer its elapsed time — purely visual,
    // armed only on the death edge so it can never restart mid-sequence.
    static constexpr int   STARTING_LIVES = 3;
    static constexpr float RESPAWN_DELAY_SECONDS     = 5.0f; // s after death -> respawn
    static constexpr float RESPAWN_COUNTDOWN_SECONDS = 3.0f; // final-N-seconds 3-2-1
    static constexpr float LIFE_ANIM_FPS             = 6.0f; // heart strip playback rate
    static constexpr int   LIFE_ANIM_FRAMES          = 7;    // frames in the heart strip
    // Each sprite holds ALL THREE hearts; a single heart's loss plays
    // only its own 3-frame slice (intact -> shrinking -> empty cell).
    static constexpr int   LIFE_ANIM_SLOT_FRAMES     = 3;
    int   m_lives;
    float m_respawnTimer;      // >0: seconds until auto-respawn
    int   m_lifeAnimIndex;     // HUD slot playing its loss animation (-1 = none)
    float m_lifeAnimTimer;     // elapsed time of the running heart animation
    bool  m_gameOver;          // terminal: world frozen, no respawn
    int   m_levelStartScore;
    HighScore m_highScore;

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
    void DrawGalaxyFlash() const;       // GameFX.cpp — 1s white flash on galaxy collect
    void DrawScreenFlash(float timer, float duration, Color color) const; // shared flash primitive
    void DrawHudLogo() const;           // SPACEWAR logo art, top-left
    void DrawWaveIntro() const;         // GameFX.cpp — wave/final banners
    void UpdateStoryline(float dt);     // Game.cpp — typewriter + click advance
    void FinishStoryline();             // Game.cpp — end intro -> Wave-1 fade
    void DrawStoryline() const;         // GameFX.cpp — dialogue panel + text
    void DrawLifeHearts() const;        // 3-life HUD hearts + loss animation
    void PlayLifeLostSound();           // one-shot life-lost.wav
    void DrawPauseIcon() const;         // top-right pause button (clickable)
    void DrawHudIconColumn() const;     // ability/status icons under menu btn
    void DrawAlarmIcon() const;         // blinking alert icon (alarms only)
    void DrawEnergyWaveHud() const;     // 10-segment EWAVE charge (W4+ unlock)
    void DrawWeaponColumn() const;      // 4 weapon slots under the hearts
    void UpdateHudIconOrder();          // maintain m_hudIconOrder each frame
    void DrawRespawnCountdown() const;  // placeholder 3-2-1 in final 3s
    void DrawTryAgain() const;          // GameFX.cpp — TRY AGAIN life-state sprite

    // Galaxy transportation (portal contact only — no key binding)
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

    // Wave-5 completion rewards (Final Round only)
    void UpdateBossRewards(float dt);        // spawn/collect/magnet timers
    void ApplyMagnetPull(Vector2& stonePos, float dt) const; // reel-in move
    bool TryFindGalaxySpawnPos(Vector2& outPos) const;
    bool TryFindGalaxyTeleportDestination(Vector2& outPos) const;
    void CollectTeleportGalaxy();            // consume + far-side teleport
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
    void UpdateWave2(float dt);
    void UpdateWave1(float dt); // Wave stage transitions + sequential spawn
    void UpdateWave3(float dt); // Wave 3 stage + spawn-director transitions
    void UpdateWave4(float dt); // Wave 4 stage + spawn-director transitions
    void UpdateWave5(float dt); // Wave 5 stage + spawn-director transitions
    void BuildW3Roster();       // random forms/groups for the 10 enemies
    void UpdateW3Spawns(float dt);   // director: due arrivals under the cap
    void UpdateW3Enemies(float dt);  // AI updates + fire for roster slots
    void UpdateW3Bombers(float dt);// both Type 3 updates + bomb launches
    void UpdateW3Respawns(float dt);// environmental-death respawn timers
    void ResolveW3Collisions(); // W3 enemy/enemy, enemy/asteroid, bomber pairs
    void ResolveW4Collisions(); // W4 roster + both tactical bombers
    void BuildW4Roster();       // Wave-4 progress reset + shared roster build
    void UpdateW4Bombers(float dt);// tactical bombers: random A/B targeting
    void UpdateW4Respawns(float dt);// roster respawns + both bomber timers
    void UpdateWave4Stones(float dt);   // stones: spawn/drop/collect/Q-wave
    void ResolveW5Collisions(); // W5 roster + the single tactical bomber
    void BuildW5Roster();       // Wave-5 progress reset + shared roster build
    void UpdateW5Bombers(float dt);// W5 bomber: predicted-position targeting
    void UpdateW5Respawns(float dt);// roster respawns + bomber timer
    void UpdateW5Apocalypse(float dt); // W5 bomb-apocalypse state machine
    void UpdateFinalRound(float dt);   // Final Round stage machine + boss
    void UpdateBossEnemies(float dt);  // mini-wave director + roster AI/fire
    void UpdateBossBombers(float dt);  // T3 respawn lifecycle + launches
    void PrepareFinalRound();          // park sandbox enemies, init boss
    void CenterPlayerOnScreen();       // wave-start reposition (no respawn)
    void BuildBossRoster();            // 2-2-3-3-4-4 mixed Type 1/2 roster
    void CheckBulletBossHits();        // player bullets vs boss body
    void CheckBossPlayerContact();     // protected-zone push + contact dmg
    void UpdateHitSparks(float dt);    // GameFX.cpp — spark strip aging
    void DrawHitSparks() const;        // GameFX.cpp — spark strip render
    void SpawnHitSpark(Vector2 pos);   // GameFX.cpp — queue one spark
    void UpdateTimeSlow(float dt);     // Time Slow: activate/tick/cooldown
    void UpdateOrbitSplash(float dt);  // Orbit Splash: activate/tick/fire
    void EndOrbitSplash();             // stop effect + restore weapon/mode
    void EnsureTimeSlowResources();    // lazy alloc of RT + grayscale shader
    void SpawnApocalypseBombs();       // fill view with staggered-fuse bombs
    void SpawnReactiveBombs();         // cluster chase-bombs at new position
    void PlayApocalypseAlarmSound();   // GameFX.cpp — W5 warning alarm
    void PlayBossEntranceSound();      // GameFX.cpp — layered boss-entry cue
    void PlayBossShotSound();          // GameFX.cpp — shared volley fire cue
    void PlayBossPulseSound();         // GameFX.cpp — PulseBurst volley cue
    void PlayBossRingSound();          // GameFX.cpp — Ring volley cue
    void PlayBossHitSound();           // GameFX.cpp — landed-hit thud (throttled)
    void PlayBossShieldSound(bool activated); // GameFX.cpp — shield edge cue
    void PlayBossDeathSound();         // GameFX.cpp — layered death explosion
    void TrySpawnArenaStone();          // arena Energy Stone spawn attempt
    void MaybeDropStone(Vector2 pos, Wave4StoneKind kind,
                        float chance);  // death/hit drop roll
    void ActivateEnergyWave();          // Q: radial clear + boss damage

    // Shared roster-wave machinery — the SAME mini-wave system Waves 3
    // and 4 both run: roster construction (all six forms, shuffled
    // arrival, fixed 2-2-3-3 mini-waves), the spawn director (genuine-kill
    // gating, member gap, 4-active cap), roster AI/fire, environmental
    // respawns, non-player collision rules, and genuine-kill credit.
    // Parameterized on the wave's own roster/state so each wave keeps
    // independent counters and slots.
    void BuildWaveRoster(std::vector<W3EnemySlot>& roster,
                         int t1Count, int t2Count,
                         const int* miniWaveSizes, int miniWaveCount);
    void UpdateSpawnDirector(float dt, std::vector<W3EnemySlot>& roster,
                             int& miniWave, float& spawnClock,
                             int waveLevel, int miniWaveCount,
                             int levelStep = 0,               // per-mini-wave level ramp
                             const Vector2* viewCenter = nullptr); // spawn anchor override
    void UpdateRosterEnemies(float dt, std::vector<W3EnemySlot>& roster,
                             float projDamageScale = 1.0f);
    void UpdateRosterRespawns(float dt, std::vector<W3EnemySlot>& roster);
    void ResolveRosterCollisions(std::vector<W3EnemySlot>& roster,
                                 EnemyBomber* bombers[], int bomberCount);
    void RosterKillCredit(W3EnemySlot& slot, int& t1Kills, int& t2Kills);

    // Developer testing menu (F10): input handling while open, the
    // wave-jump reset/re-entry, and the on-screen panel.
    void UpdateDevMenu();
    void DevJumpToWave(int wave, bool testingGrants = true,
                       bool freshRun = true); // 1..6 — implemented waves only
    void StartNewGame();  // Main Menu START: fresh run into Wave 1
    void QuitGame();      // Main Menu QUIT: close window/audio and exit
    bool CanOpenPauseMenu() const; // pause availability gate (cinematics etc.)
    void ReturnToMainMenu();       // Pause Menu YES: discard run -> Main Menu
    void RestartCurrentLevel();   // life-loss restart: current wave only
    void PerformRespawn();        // 5s auto-respawn: level restart or boss resume
    void ArmWavePrepHold();       // arm the shared wave-Prep hold + banner window
    void DrawDevMenu() const;
    void W3KillCredit(W3EnemySlot& slot); // genuine kill: score + counters

    // True while the Bomber (Type 3) may act: every stage after the
    // announcement (it spawns alongside the Fighter and fights
    // independently) and in the post-wave sandbox (Complete).
    // Centralizes the stage check so every Bomber touchpoint stays consistent.
    bool BomberActive() const;
    bool TryFindBomberSpawnPos(Vector2& outPos) const;
    // Adds this hazard's repulsion contribution to `avoid` (Bomber steering
    // hint) — weighted by proximity out to hazard radius + origin radius +
    // BOMBER_AVOID_MARGIN. originPos/originRadius identify WHICH bomber is
    // steering (Wave 3 fields two).
    void AccumulateBomberAvoidance(Vector2& avoid, Vector2 originPos,
                                   float originRadius, Vector2 hazardPos,
                                   float hazardRadius) const;

public:
    Game(int screenWidth = 1280, int screenHeight = 720);
    ~Game();

    // Initializes the player, world dimensions, and camera parameters
    void Init();

    // Runs per-frame logic: updates player and smoothly interpolates the camera
    void Update(float dt);

    // Coordinates rendering: world inside BeginMode2D, HUD/UI outside
    void Draw();
};