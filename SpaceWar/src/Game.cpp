// Game.cpp
// Purpose: Implements the methods declared in Game.h.
//
// This file coordinates the main game loop, state transitions, entity updates,
// rendering, collision detection, and enemy spawning.

#include "Game.h"
#include "AssetLoader.h"
#include "ChunkDecor.h"
#include "UiKit.h"
#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <string>

// ----------------------------------------------------------------------------
// Playable World — INFINITE. m_worldWidth/Height now describe only the
// original "home region" (galaxy landmark + black-hole position); nothing
// clamps to them. Entities that still take world bounds receive
// WORLD_EXTENT as a symmetric half-extent so their edge logic never fires.
// ----------------------------------------------------------------------------
constexpr float WORLD_WIDTH  = 24000.0f;
constexpr float WORLD_HEIGHT = 18000.0f;
constexpr float WORLD_EXTENT = 1.0e9f;   // symmetric bound for legacy AI code

// ----------------------------------------------------------------------------
// Healing Stone Spawning (initial balancing values)
// ----------------------------------------------------------------------------
// No stones spawn while player health is above 50% — the timer re-checks
// periodically so spawning resumes as soon as health drops to 50% or below.
constexpr float HEALING_STONE_SPAWN_RECHECK_INTERVAL = 1.0f;
constexpr float HEALING_STONE_SPAWN_INTERVAL_MID  = 5.0f;  // health 31%-50%
constexpr float HEALING_STONE_SPAWN_INTERVAL_LOW  = 3.0f;  // health <= 30%
constexpr float HEALING_STONE_MIN_PLAYER_DISTANCE = 100.0f; // world units
constexpr int   HEALING_STONE_MAX_SPAWN_ATTEMPTS  = 20;

// ----------------------------------------------------------------------------
// Asteroid Field (initial balancing values)
// ----------------------------------------------------------------------------
// The field is LOCAL to the player now (infinite world): Init() seeds a
// smaller population and the trickle respawns replacements in the
// camera's expanded view, while distant rocks are culled by distance.
// Counts preserve the original local density (~500 per 432M wu²).
constexpr int   ASTEROID_FIELD_TARGET = 80;       // maintained population
constexpr float ASTEROID_RESPAWN_INTERVAL = 0.35f;// s between refill attempts
// Critical health (<=10%): moderately faster refill so the field thickens
// during the emergency — roughly 1.75x the normal attempt rate.
constexpr float ASTEROID_RESPAWN_INTERVAL_CRITICAL = 0.20f;
constexpr float ASTEROID_SPAWN_MAX_ATTEMPTS = 60; // placement tries per spawn
constexpr float ASTEROID_MIN_SEPARATION_GAP = 40.0f; // px extra spacing beyond radii
constexpr float ASTEROID_SPAWN_MIN_PLAYER_DIST = 1200.0f; // px — respawns stay far away
constexpr float ASTEROID_SPAWN_VIEW_MARGIN = 1400.0f; // px beyond view edge to spawn
constexpr float ASTEROID_CULL_DISTANCE   = 4500.0f; // px from camera -> remove
constexpr int   ASTEROID_MAX_PAIR_BLASTS = 6;     // collision explosions per frame cap

// Bomber hazard avoidance: the Bomber has no obstacle steering of its
// own, so Game feeds it a summed repulsion hint from asteroids and other
// enemies. Without it, the mutual-destruction rule would kill the ship on
// the first rock it drifted into — it could never survive long enough to
// be fought. The margin extends past contact reach so it steers clear
// BEFORE touching; genuine contacts (fast rock, cornered) still kill both.
constexpr float BOMBER_AVOID_MARGIN  = 60.0f;  // px beyond contact reach
constexpr float BOMBER_AVOID_STRENGTH = 1.0f;  // repulsion bias strength
// Raw repulsion sum ceiling: dozens of hazards can stack contributions —
// clamp the total so the Bomber's own smoothing sees a bounded hint.
constexpr float BOMBER_AVOID_VECTOR_MAX = 4.0f;
// Spawn clearance: candidate positions this far beyond an asteroid's
// collision radius are rejected for the Bomber — spawning inside a rock
// would be an instant mutual-destruction kill on the first frame.
constexpr float BOMBER_SPAWN_ASTEROID_CLEARANCE = 140.0f;

// Drift speeds (px/s) per size class — large rocks feel heavier/slower.
constexpr float ASTEROID_SPEED_SMALL_MIN  =  90.0f;
constexpr float ASTEROID_SPEED_SMALL_MAX  = 160.0f;
constexpr float ASTEROID_SPEED_MEDIUM_MIN =  55.0f;
constexpr float ASTEROID_SPEED_MEDIUM_MAX = 100.0f;
constexpr float ASTEROID_SPEED_LARGE_MIN  =  28.0f;
constexpr float ASTEROID_SPEED_LARGE_MAX  =  55.0f;
constexpr float ASTEROID_SPEED_JITTER     = 0.20f; // ±20% per-asteroid variance

// Contact damage matches the prototype damage table (asteroid = 10%).
constexpr float ASTEROID_CONTACT_DAMAGE = 10.0f;
// Extra gap kept between the ship and rock surfaces so the solid push-out
// does not jitter on the boundary.
constexpr float PLAYER_ASTEROID_SKIN = 0.5f;

// ----------------------------------------------------------------------------
// Critical-health meteor rain (health at or below 10%)
// ----------------------------------------------------------------------------
// Falling rocks spawn above the camera's visible area and drop vertically
// through it. They reuse the normal Asteroid class/pipeline (flagged
// isMeteor), so collisions, destruction, and explosions all work unchanged.
// The threshold matches the critical-health suppression state (<= 10%) so
// the rain never has a gap at exactly 10% health.
constexpr float RAIN_HEALTH_THRESHOLD   = 10.0f; // at or below -> active
constexpr float RAIN_SPAWN_INTERVAL_MIN = 0.45f; // s between spawn attempts
constexpr float RAIN_SPAWN_INTERVAL_MAX = 0.90f;
constexpr int   RAIN_MAX_METEORS        = 12;   // live meteor cap
constexpr float RAIN_SPAWN_ABOVE_VIEW   = 70.0f;// px above the view top
constexpr float RAIN_SPAWN_HEIGHT_JITTER= 140.0f;// extra random rise above view
constexpr float RAIN_FALL_SPEED_MIN     = 240.0f;// px/s downward
constexpr float RAIN_FALL_SPEED_MAX     = 430.0f;
constexpr float RAIN_MIN_PLAYER_X       = 140.0f;// never rain on the ship
constexpr int   RAIN_MAX_SPAWN_ATTEMPTS = 12;
constexpr int   FLAME_MAX_PARTICLES     = 800;  // hard cap on trail motes

// ----------------------------------------------------------------------------
// Galaxy transportation (portal contact only — no key binding)
// ----------------------------------------------------------------------------
// Timed warp: galaxy swells to cover the screen, the player is relocated at
// peak coverage, then the view recedes to reveal the destination. Total
// sequence ~1.6s; relocation happens once, invisibly, at the midpoint.
constexpr float TRANSPORT_DURATION    = 1.6f;  // full sequence, seconds
constexpr float TRANSPORT_RELOCATE_AT = 0.80f; // elapsed time of peak cover
constexpr int   TRANSPORT_MAX_ATTEMPTS = 40;   // destination validation tries
constexpr float TRANSPORT_MIN_DIST     = 1200.0f; // min move distance, px
constexpr float TRANSPORT_JUMP_MIN     = 2500.0f; // jump distance range, px
constexpr float TRANSPORT_JUMP_MAX     = 8000.0f;
constexpr float TRANSPORT_CLEARANCE    = 140.0f;  // px hazard keep-out radius

// Galaxy keep-outs (infinite world): EVERY galaxy — pinned landmark or
// procedurally generated — is a working portal, so gameplay entities and
// teleport destinations must stay clear of its center.
constexpr float GALAXY_ENTITY_CLEAR = 600.0f;  // spawn validators
constexpr float GALAXY_DEST_CLEAR    = 900.0f;  // transport destinations

// Starfield chunk decor (infinite world): tiny dots generated
// deterministically per 1024wu chunk around the camera at draw time.
constexpr float STAR_CHUNK_SIZE   = 1024.0f;
constexpr int   STAR_CHUNK_SALT  = 77;
constexpr float STAR_CHUNK_MARGIN = 400.0f;  // px beyond view edge

// Black-hole relocation: the hole is the small dark core at the center of
// the primary galaxy sprite, which SpaceBackground anchors at the world
// center shifted 500wu up. Trigger radius = the visible black circle
// (~48px core in the 1254px sprite -> ~23wu at the 600wu draw scale),
// plus the ship radius. The surrounding galaxy glow does NOT trigger.
constexpr float BLACK_HOLE_RADIUS   = 25.0f;  // world units
constexpr float BLACK_HOLE_COOLDOWN = 1.0f;   // s between contact triggers

// Cosmic gathering FX (black-hole teleport only): duration slightly
// outlasts RESPAWN_FX_DURATION (1.10s) so the last motes are absorbed as
// the ship finishes forming. Spawn/tuning constants live in GameFX.cpp.
constexpr float COSMIC_GATHER_DURATION = 1.30f;

// ----------------------------------------------------------------------------
// Camera shake (world-px amplitude added per event, clamped, decays out)
// ----------------------------------------------------------------------------
constexpr float SHAKE_BIG_GUN = 1.2f;  // BigSpaceGun firing — very subtle
constexpr float SHAKE_ROCKET  = 0.5f;  // each paired rocket burst — near-imperceptible
constexpr float SHAKE_DEATH   = 4.0f;  // player death explosion — brief, controlled
constexpr float SHAKE_BOMB    = 2.5f;  // bomb blast reaching the player
constexpr float SHAKE_BOSS_HIT = 1.4f; // boss projectile lands on player — subtle
constexpr float SHAKE_MAX     = 5.0f;  // overlap ceiling: events can't stack past this
constexpr float SHAKE_DECAY   = 6.0f;  // exponential decay rate (~0.35s tail)

// Contact damage dealt when an enemy physically touches the player
// (accidental contact only — never a movement objective).
constexpr float ENEMY_CONTACT_DAMAGE = 10.0f;

// Enemy projectile damage per source type + visual identity (enemy colors)
constexpr float ENEMY1_PROJ_DAMAGE = 2.0f;
constexpr float ENEMY2_PROJ_DAMAGE = 5.0f;
// Bomber bomb explosion: AoE hit at detonation, applied once per bomb.
// Damage constant lives in Bomb.h (BOMB_EXPLOSION_DAMAGE) alongside the
// radius it shares with the blast check.
constexpr Color ENEMY1_PROJ_COLOR = { 230, 60, 60, 255 };   // Type 1 red
constexpr Color ENEMY2_PROJ_COLOR = { 255, 150, 50, 255 };  // Type 2 orange

// Type 1 form projectile identities: the Frigate fires controlled shots on
// a slightly slower cadence; the Torpedo Ship lobs slower, heavier
// projectiles in a two-shot sequence.
constexpr float FRIGATE_PROJ_SPEED  = 360.0f;   // was 600 — slower incoming fire
constexpr float FRIGATE_PROJ_DAMAGE = 2.0f;
constexpr Color FRIGATE_PROJ_COLOR  = { 90, 190, 255, 255 };  // Frigate cyan
constexpr float TORPEDO_PROJ_SPEED  = 240.0f;   // was 400 — slower shot...
constexpr float TORPEDO_PROJ_DAMAGE = 4.0f;     // ...but heavier hit
constexpr Color TORPEDO_PROJ_COLOR  = { 255, 140, 60, 255 }; // Torpedo amber
constexpr float TORPEDO_SECOND_SHOT_DELAY = 0.18f; // s between the pair

// Type 2 form projectile identities: the Frigate fires a short aimed burst
// after each flank pass; the Fighter fires quick single shots while
// weaving. Both use the faster Type 2 projectile class.
constexpr float T2FRIGATE_PROJ_SPEED    = 420.0f;   // was 700
constexpr float T2FRIGATE_PROJ_DAMAGE   = 3.0f;
constexpr Color T2FRIGATE_PROJ_COLOR    = { 80, 220, 190, 255 };  // Frigate teal
constexpr int   T2FRIGATE_BURST_COUNT   = 3;
constexpr float T2_BURST_STAGGER = 0.12f;   // s between burst shots
constexpr float T2FIGHTER_PROJ_SPEED    = 470.0f;   // was 780
constexpr float T2FIGHTER_PROJ_DAMAGE   = 4.0f;
constexpr Color T2FIGHTER_PROJ_COLOR    = { 255, 110, 160, 255 }; // Fighter rose

// Wave 1 projectile pacing: noticeably slower shots for the two wave
// enemies so incoming fire is readable and dodgeable. Applied only while
// the corresponding wave stage owns the shooter — sprites, damage, and
// collision behaviour are unchanged.
constexpr float WAVE1_T1_PROJ_SPEED = 240.0f;  // Type 1 Fighter (was 400)
constexpr float WAVE1_T2_PROJ_SPEED = 280.0f;  // Type 2 Torpedo (was 460)

// Wave 1 bomb targeting: the Bomber aims NEAR the player — a random offset
// in this px range keeps the landing zone forgiving and dodgeable.
constexpr float WAVE1_BOMB_TARGET_MIN_OFFSET = 100.0f;
constexpr float WAVE1_BOMB_TARGET_MAX_OFFSET = 240.0f;

// ----------------------------------------------------------------------------
// Enemy (re)spawn positioning — random spots inside the visible camera area
// ----------------------------------------------------------------------------
constexpr float ENEMY_SPAWN_MIN_PLAYER_DIST = 240.0f; // px from player
constexpr float ENEMY_SPAWN_MIN_ENEMY_DIST  = 180.0f; // px between the two enemies
constexpr float ENEMY_SPAWN_VIEW_MARGIN = 80.0f;      // world-edge inset for spawns
constexpr int   ENEMY_SPAWN_MAX_ATTEMPTS = 30;

// Damage dealt to an enemy per player bullet hit, per weapon.
// Indexed by Player::WeaponType (AutoCannon, BigSpaceGun, Rocket, Zapper).
// Rocket/Zapper values are PER PROJECTILE: each rocket/prong carries it.
constexpr float PLAYER_WEAPON_DAMAGE[4] = { 1.0f, 3.0f, 1.0f, 1.0f };

// ----------------------------------------------------------------------------
// Final Round boss tuning
// ----------------------------------------------------------------------------
// Every weapon hits the boss harder than a normal enemy: the per-weapon
// bullet damage is multiplied once here, inside the bullet-vs-boss path —
// the base weapon table and normal-enemy damage are untouched.
constexpr float BOSS_DAMAGE_MULT     = 4.0f;  // weapon dmg -> boss dmg
// Boss radial projectiles reuse the shared EnemyProjectile pool and the
// Pulse skin (m_projSkinFrigate). Fixed damage + contact pacing.
constexpr float BOSS_PROJ_DAMAGE     = 3.0f;  // boss-only: ~25% of player HP pool
constexpr float BOSS_PROJ_SPAWN_PAD  = 30.0f; // muzzle offset past hull edge
constexpr Color  BOSS_PROJ_COLOR     = { 255, 120, 200, 255 }; // magenta pulse
// Protected-zone contact: small hit, rate-limited so leaning on the boss
// cannot melt the player — same TakeDamage path as every other source.
constexpr float BOSS_CONTACT_DAMAGE  = 4.0f;
constexpr float BOSS_CONTACT_COOLDOWN = 0.9f; // seconds between zone hits

// Final Round mini-waves: six phases of 2-2-3-3-4-4 = 18 mixed Type 1/2
// enemies (9+9, randomly interleaved by the shared roster builder).
constexpr int   BOSS_T1_REQUIRED     = 9;
constexpr int   BOSS_T2_REQUIRED     = 9;
// Type 3 lifecycle: any death while the fight is live respawns after a
// flat 15s — the timer is independent of mini-wave transitions. A death
// after all six mini-waves are cleared AND genuinely killed is final.
constexpr float BOSS_T3_RESPAWN_DELAY = 15.0f;
// Mini-wave arrivals materialize on the boss's far side from the player.
constexpr float BOSS_SPAWN_ANCHOR_PAD  = 160.0f; // past the protected zone
// Final Round only: Healing Stones restore 5 HP instead of the shared
// HEALING_AMOUNT (1 HP) used by every earlier wave.
constexpr float BOSS_HEALING_AMOUNT   = 5.0f;

// Wave-5 completion rewards — active only during the Final Round:
// Magnet Stone spawn cadence/lifetime/effect and the Teleport Galaxy's
// spawn threshold, pickup radius, and teleport safety margins.
constexpr float MAGNET_STONE_SPAWN_INTERVAL = 40.0f; // s between spawns
constexpr float MAGNET_EFFECT_DURATION     = 10.0f; // s attraction window
constexpr float MAGNET_PULL_MAX_SPEED      = 2400.0f; // px/s reel-in cap
constexpr float MAGNET_PULL_SNAP_DIST      = 48.0f;  // collect snap distance
constexpr float GALAXY_SPAWN_MIN_PLAYER    = 320.0f; // px from player
constexpr float GALAXY_BOSS_SPAWN_CLEAR    = 380.0f; // outside protected zone
constexpr float GALAXY_TELEPORT_ZONE_CLEAR = 70.0f;  // past zone + ship radius
constexpr int   GALAXY_TELEPORT_MAX_ATTEMPTS = 64;
constexpr float GALAXY_TELEPORT_JITTER_MAX = 700.0f; // fallback search radius

// ----------------------------------------------------------------------------
// Bomber (Type 3) initial spawn — one instance ANYWHERE in the world.
// Unlike Types 1/2 it is NOT restricted to the camera view: it may spawn
// far off-screen and is discovered by exploration.
// ----------------------------------------------------------------------------
constexpr float BOMBER_SPAWN_INSET = 80.0f;        // world-edge margin for spawn point
constexpr float BOMBER_MIN_PLAYER_DIST = 300.0f;   // never spawn on/near the player
constexpr int   BOMBER_SPAWN_MAX_ATTEMPTS = 40;

// Enemy respawn after destruction + initial AI activation delay
constexpr float ENEMY_RESPAWN_DELAY = 2.0f;     // seconds before a destroyed enemy returns
constexpr float BOMBER_RESPAWN_DELAY = 5.0f;    // seconds before a destroyed Bomber returns
constexpr float ENEMY_ACTIVATION_DELAY = 1.0f;  // seconds enemies wait before pursuing

// Wave intro + post-respawn preparation
constexpr float WAVE_INTRO_DURATION   = 3.0f;   // seconds the "WAVE n" text stays up
constexpr float RESPAWN_PREP_DELAY    = 3.0f;   // seconds enemies hold after player respawn
// TRY AGAIN fast return: after a life-loss respawn the restarted wave's
// intro banner runs on this shortened window instead of the usual 3s —
// same sprite, same fade envelope, just a snappier hand-back.
constexpr float RESPAWN_WAVE_INTRO_SECONDS = 1.6f;
// Storyline intro -> Wave-1 handoff: black fade-out that lifts onto the
// Wave-1 announcement — same duration as the Main Menu START fade for a
// consistent bookend. (The intro itself is player-paced, not timed.)
constexpr float STORYLINE_FADE_DURATION = 0.6f;
// Commander typewriter cadence: characters per second while a sentence
// reveals. Clicks skip to the full line instantly, so this only sets the
// reading pace of an untouched line.
constexpr float STORYLINE_TYPE_CHARS_PER_SECOND = 42.0f;
constexpr float WAVE2_MINI_DELAY      = 2.0f;   // seconds between Wave-2 mini-waves
// Wave 3 spawn director + roster requirements
constexpr float W3_MEMBER_GAP   = 0.6f;  // s between enemies inside a mini-wave
constexpr int   W3_MAX_ACTIVE   = 4;     // Type 1/2 enemies alive at once
constexpr int   W3_T1_REQUIRED  = 5;     // genuine Type-1 kills needed
constexpr int   W3_T2_REQUIRED  = 5;     // genuine Type-2 kills needed
constexpr int   W4_T1_REQUIRED  = 6;     // genuine Type-1 kills needed
constexpr int   W4_T2_REQUIRED  = 6;     // genuine Type-2 kills needed

// Wave 5 spawn director + roster requirements: six mini-waves
// (2-2-2-3-3-4 = 16 Type 1/2) plus one tactical Type 3.
constexpr int   W5_T1_REQUIRED  = 8;     // genuine Type-1 kills needed
constexpr int   W5_T2_REQUIRED  = 8;     // genuine Type-2 kills needed

// Wave-5 Bomb Apocalypse (the lone Type 3's environmental event):
// random 10-20s between events, ~1.5s alarm + red warning, then the
// whole visible view fills with bombs on staggered fuses — a radial
// chain so nearby bombs detonate after one another.
constexpr float W5_APOC_MIN_INTERVAL   = 10.0f; // s — shortest gap between events
constexpr float W5_APOC_MAX_INTERVAL   = 20.0f; // s — longest gap between events
constexpr float W5_APOC_WARNING_TIME   = 1.5f;  // s — alarm + red flash
constexpr float W5_APOC_BASE_FUSE      = 0.6f;  // s — initial charge fuse
constexpr float W5_APOC_CHAIN_SPREAD   = 2.5f;  // s — radial detonation wave
constexpr float W5_APOC_JITTER         = 0.6f;  // s — per-bomb fuse randomness
constexpr float W5_APOC_CELL_SIZE      = 170.0f;// px — min bomb spacing grid
constexpr int   W5_APOC_MAX_BOMBS      = 140;   // safety cap per event
constexpr float W5_APOC_PLAYER_CLEAR   = 170.0f;// px — no bomb on the player
constexpr float W5_APOC_TAIL           = 3.6f;  // s — cooldown after last fuse
// Apocalypse bombs render + detonate at 2x the standard bomb size.
constexpr float W5_APOC_BOMB_SCALE     = 2.0f;
// Time Slow (Wave-5+ redeem ability): A freezes Wave-5 normal enemies and
// slows enemy ordnance for DURATION seconds, then COOLDOWN before reuse.
constexpr float W5_TIMESLOW_DURATION   = 5.0f;  // s of frozen enemies
constexpr float W5_TIMESLOW_COOLDOWN   = 20.0f; // s after the effect ends
constexpr float W5_TIMESLOW_PROJ_SCALE = 0.35f; // enemy ordnance speed factor
constexpr float W5_TIMESLOW_ZOOM       = 1.06f; // subtle visual zoom
// Orbit Splash (Wave-5+ redeem ability): O spins the hull and fires the
// selected weapon at high rate for DURATION seconds, then COOLDOWN.
constexpr float ORBIT_SPLASH_DURATION   = 10.0f; // s of spin + fire
constexpr float ORBIT_SPLASH_COOLDOWN   = 20.0f; // s after the effect ends
constexpr float ORBIT_SPLASH_FIRE_INTERVAL = 0.012f; // s between volleys (~83/s)
// Orbit Splash bolts outrun normal shots so spiral arms read as tight,
// fast-moving streams rather than discrete dots.
constexpr float ORBIT_SPLASH_BULLET_SPEED_MULT = 2.5f; // x BULLET_SPEED
// Permanent cinematic vignette: edge darkening strength (0 = off, 1 = black).
constexpr float SCENE_VIGNETTE         = 0.42f;

// Scene post-process shaders (GLSL 330, raylib default vertex interface).
// The fragment shader applies TWO effects to the captured gameplay scene:
//   - uVignette: permanent cinematic edge darkening (always on).
//   - uGrayscale: 0..1 mix toward Rec.601 luminance — Time Slow only.
static constexpr const char* TIMESLOW_VS =
    "#version 330 core\n"
    "in vec3 vertexPosition;\n"
    "in vec2 vertexTexCoord;\n"
    "in vec4 vertexColor;\n"
    "uniform mat4 mvp;\n"
    "out vec2 fragTexCoord;\n"
    "out vec4 fragColor;\n"
    "void main()\n"
    "{\n"
    "    fragTexCoord = vertexTexCoord;\n"
    "    fragColor = vertexColor;\n"
    "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "}\n";
static constexpr const char* TIMESLOW_FS =
    "#version 330 core\n"
    "in vec2 fragTexCoord;\n"
    "in vec4 fragColor;\n"
    "uniform sampler2D texture0;\n"
    "uniform float uGrayscale;\n"
    "uniform float uVignette;\n"
    "out vec4 finalColor;\n"
    "void main()\n"
    "{\n"
    "    vec4 c = texture(texture0, fragTexCoord);\n"
    "    // Permanent vignette: smooth darkening toward the screen edges,\n"
    "    // center stays clear. r is ~0 at center, ~1.41 at the corners.\n"
    "    vec2 d = fragTexCoord - 0.5;\n"
    "    float r = length(d) * 2.0;\n"
    "    c.rgb *= 1.0 - uVignette * smoothstep(0.45, 1.25, r);\n"
    "    // Time Slow: blend each pixel toward its luminance.\n"
    "    float g = dot(c.rgb, vec3(0.299, 0.587, 0.114));\n"
    "    c.rgb = mix(c.rgb, vec3(g), uGrayscale);\n"
    "    finalColor = vec4(c.rgb * fragColor.rgb, c.a * fragColor.a);\n"
    "}\n";
// Reactive pressure: while the event resolves, relocating >= REACTIVE_DIST
// px from the anchor pulls one cluster of chase-bombs in behind the
// player — capped clusters, cooldown between them, ring placement keeps
// every bomb off the player and clear of existing bombs.
constexpr float W5_APOC_REACTIVE_DIST    = 450.0f; // px relocation threshold
constexpr float W5_APOC_REACTIVE_DELAY   = 2.0f;   // s grace before first check
constexpr float W5_APOC_REACTIVE_COOLDOWN= 3.0f;   // s between clusters
constexpr int   W5_APOC_REACTIVE_MAX     = 4;      // clusters per event
constexpr int   W5_APOC_REACTIVE_BOMBS   = 8;      // bombs per cluster
constexpr float W5_APOC_REACTIVE_RING    = 300.0f; // px ring radius
constexpr float W5_APOC_REACTIVE_GAP     = 160.0f; // px min spacing vs bombs

// Wave 4 tactical bomber: predicted-position targeting leads the player
// by a FRACTION of the bomb's true flight time — deliberately moderate
// so the landing point stays near the player's path but inside a
// dodgeable radius (the bomb never tracks after launch).
constexpr float W4_PREDICTION_FACTOR = 0.6f; // of true intercept lead
constexpr float W4_T3_PHASE_OFFSET   = 1.5f; // s — desyncs the two 3s bombers

// Wave-4 special abilities: Damage Booster + Energy Wave stones.
// Post-swap: the ARENA spawn system belongs to the Energy Stone; the
// combat death/hit drop system belongs to the Damage Booster.
constexpr float W4_ARENA_SPAWN_INTERVAL = 10.0f; // s between arena spawns
constexpr int   W4_MAX_ARENA_STONES     = 2;     // concurrent arena stones
constexpr float W4_DEATH_DROP_CHANCE    = 0.4f;  // per enemy death
constexpr float W4_HIT_DROP_CHANCE      = 0.08f; // per damaging player hit
constexpr float W4_DAMAGE_BOOST_TIME     = 10.0f;  // s per booster stone
constexpr float W4_DAMAGE_BOOST_MULT     = 2.0f;   // weapon damage multiplier
constexpr int   W4_ENERGY_MAX_CHARGE     = 10;     // stones for a full bar
constexpr float W4_ENERGY_WAVE_RADIUS    = 400.0f; // px — medium blast radius
constexpr float W4_ENERGY_WAVE_BOSS_DMG  = 30.0f;  // per Type 3 hit (non-lethal)
constexpr float W4_ENERGY_WAVE_FX_TIME   = 0.45f;  // s — ring expansion
// Hold-Q charging: the visual ring grows from START to MAX radius at a
// constant px/s; reaching MAX auto-fires the existing Energy Wave. The
// charge radius is VISUAL ONLY — it does not alter the damage radius.
constexpr float W4_CHARGE_START_RADIUS   = 20.0f;  // px
constexpr float W4_CHARGE_MAX_RADIUS     = 140.0f; // px
constexpr float W4_CHARGE_GROW_SPEED     = 200.0f; // px/s (~0.6s to full)

// Score rewards per enemy type (awarded once at destruction)
constexpr int ENEMY1_KILL_SCORE = 100;
constexpr int ENEMY2_KILL_SCORE = 200;
constexpr int ENEMY3_KILL_SCORE = 300; // Bomber: substantial bonus, above Types 1/2

// Close-range auto-targeting: only enemies this close to the ship can be
// picked up by the firing assist — deliberately small so manual aiming
// still owns every longer-range shot.
constexpr float AUTO_TARGET_RANGE = 350.0f; // px from the player ship

// ----------------------------------------------------------------------------
// Critical-health enemy suppression: while the player is at/below
// CRITICAL_HEALTH_THRESHOLD, every enemy retreats outside the camera view,
// cannot fire, and cannot respawn. After health rises above the threshold,
// enemies stay suppressed for ENEMY_RECOVERY_DELAY seconds of continuous
// good health before normal AI resumes.
// ----------------------------------------------------------------------------
constexpr float ENEMY_RETREAT_SPEED   = 450.0f; // px/s — purposeful fallback
constexpr float ENEMY_RETREAT_MARGIN  = 100.0f; // px — clearance beyond view edge
constexpr float ENEMY_RECOVERY_DELAY  = 3.0f;   // seconds above threshold required

namespace
{
    // Shield-tint colors for impact FX — matches each shield's activation
    // pulse accent. The stone pickup grants both healing bubbles at once,
    // so it reports a single kind; warm gold reads as "healing" and matches
    // the outer bubble's accent.
    Color ShieldImpactColor(PlayerShieldKind kind)
    {
        switch (kind)
        {
        case PlayerShieldKind::Stone:       return Color{ 255, 205, 90, 255 };  // warm gold
        case PlayerShieldKind::Directional: return Color{ 120, 255, 150, 255 }; // shield green
        case PlayerShieldKind::Boost:       return Color{ 140, 225, 255, 255 }; // shield cyan
        default:                            return Color{ 255, 255, 255, 255 };
        }
    }

}

Game::Game(int screenWidth, int screenHeight)
    : m_screenWidth(screenWidth)
    , m_screenHeight(screenHeight)
    , m_worldWidth(WORLD_WIDTH)
    , m_worldHeight(WORLD_HEIGHT)
    , m_mainMenuOpen(true)
    , m_player({ WORLD_WIDTH * 0.5f, WORLD_HEIGHT * 0.5f }, WORLD_WIDTH, WORLD_HEIGHT, &m_unlocks) // Spawn at center of arena
    , m_camera{ 0 }
    , m_cameraPulseTimer(0.0f)
    , m_accelZoomOut(0.0f)
    , m_shakeAmp(0.0f)
    , m_shakeTime(0.0f)
    , m_playerWasDead(false)
    , m_background(m_screenWidth, m_screenHeight, m_worldWidth, m_worldHeight)
    , m_stoneSpawnTimer(0.0f)
    , m_bossGalaxySpawned(false)
    , m_magnetStoneSpawnTimer(0.0f)
    , m_magnetTimer(0.0f)
    , m_asteroidSpawnTimer(0.8f)
    , m_rainSpawnTimer(1.2f)
    , m_transportTimer(0.0f)
    , m_transportRelocated(false)
    , m_blackHoleCooldown(0.0f)
    , m_blackHoleFlashTimer(0.0f)
    , m_galaxyFlashTimer(0.0f)
    , m_cosmicGatherTimer(0.0f)
    , m_healGlowTimer(0.0f)
    , m_testEnemy({ 1300.0f, 620.0f }, 20.0f, -FOLLOW_LANE_SEPARATION)  // follow slot, port side
    , m_frigate({ 1750.0f, 850.0f }, 20.0f, 0.0f, 1)   // Type 1 Frigate (orbit form)
    , m_torpedoShip({ 850.0f, 1350.0f }, 20.0f, 0.0f, 2) // Type 1 Torpedo (sweep form)
    , m_testEnemy2({ 1050.0f, 1150.0f }, 20.0f, FOLLOW_LANE_SEPARATION, 0)  // Type 2 Torpedo Ship
    , m_enemy2Frigate({ 1500.0f, 900.0f }, 20.0f, 0.0f, 1)   // Type 2 Frigate (flank passes)
    , m_enemy2Fighter({ 700.0f, 1500.0f }, 20.0f, -2.0f * FOLLOW_LANE_SEPARATION, 2) // Type 2 Fighter (strafe)
    , m_bomber({ 500.0f, 350.0f })       // upper-left world area, far from player
    , m_enemy1Enabled(false)  // Wave 1: Fighter spawns when the intro ends
    , m_frigateEnabled(false) // non-wave forms stay off for Wave 1
    , m_torpedoEnabled(false)
    , m_enemy2Enabled(false)  // Wave 1: Type 2 Torpedo spawns after Fighter dies
    , m_enemy2FrigateEnabled(false)
    , m_enemy2FighterEnabled(false)
    , m_wave1Stage(WaveStage::Announcement)
    , m_waveNumber(1)
    , m_waveAnnouncementTimer(WAVE_INTRO_DURATION)
    , m_gameTimer(0.0f)
    , m_gameTimerRunning(false)
    , m_devMenuOpen(false)
    , m_devMenuSelection(0)
    , m_paused(false)
    , m_menuPressTime(-100.0)
    , m_wave2Stage(Wave2Stage::Inactive)
    , m_w2M1T1Defeated(false)
    , m_w2M1T2Defeated(false)
    , m_w2M2T1Defeated(false)
    , m_w2M2T2Defeated(false)
    , m_w2T3Defeated(false)
    , m_w2MiniDelayTimer(-1.0f)
    , m_wave3Stage(Wave3Stage::Inactive)
    , m_w3MiniWave(-1)
    , m_w3SpawnClock(0.0f)
    , m_w3T1Kills(0)
    , m_w3T2Kills(0)
    , m_bomber2({ 700.0f, 300.0f })      // Wave-3 targeted bomber (placed at W3 start)
    , m_w3T3EnvRespawnTimer(-1.0f)
    , m_w3T3TgtRespawnTimer(-1.0f)
    , m_w3T3EnvDefeated(false)
    , m_w3T3TgtDefeated(false)
    , m_w3T3EnvScored(false)
    , m_w3T3TgtScored(false)
    , m_wave4Stage(Wave4Stage::Inactive)
    , m_w4MiniWave(-1)
    , m_w4SpawnClock(0.0f)
    , m_w4T1Kills(0)
    , m_w4T2Kills(0)
    , m_w4T3RespawnTimer(-1.0f)
    , m_w4T3bRespawnTimer(-1.0f)
    , m_w4T3Defeated(false)
    , m_w4T3bDefeated(false)
    , m_w4T3Scored(false)
    , m_w4T3bScored(false)
    , m_w4StoneSpawnTimer(W4_ARENA_SPAWN_INTERVAL)
    , m_damageBoostTimer(0.0f)
    , m_energyWaveCharge(0)
    , m_energyWaveFxTimer(0.0f)
    , m_energyWaveOrigin{ 0.0f, 0.0f }
    , m_energyWaveCharging(false)
    , m_energyWaveChargeRadius(0.0f)
    , m_w4T3WasAlive(false)
    , m_w4T3bWasAlive(false)
    , m_w5T3WasAlive(false)
    , m_wave5Stage(Wave5Stage::Inactive)
    , m_finalRoundStage(FinalRoundStage::Inactive)
    , m_finalRoundTimer(0.0f)
    , m_finalBattleBannerTimer(0.0f)
    , m_bossContactCooldown(0.0f)
    , m_bossShieldWasUp(false)
    , m_w5MiniWave(-1)
    , m_w5SpawnClock(0.0f)
    , m_w5T1Kills(0)
    , m_w5T2Kills(0)
    , m_w5T3RespawnTimer(-1.0f)
    , m_w5T3Defeated(false)
    , m_w5T3Scored(false)
    , m_w5ApocTimer(0.0f)
    , m_w5ApocWarnTimer(0.0f)
    , m_w5ApocCooldown(0.0f)
    , m_w5ApocRedTimer(0.0f)
    , m_w5ApocAnchorPos{ 0.0f, 0.0f }
    , m_w5ApocReactiveTimer(0.0f)
    , m_w5ApocReactiveCount(0)
    , m_timeSlowTimer(0.0f)
    , m_timeSlowCooldown(0.0f)
    , m_orbitSplashActive(false)
    , m_orbitSplashTimer(0.0f)
    , m_orbitSplashCooldown(0.0f)
    , m_orbitSplashFireTimer(0.0f)
    , m_orbitSplashShot(0)
    , m_orbitSplashPrevWeapon(Player::WeaponType::None)
    , m_orbitSplashWeaponSaved(false)
    , m_timeSlowTarget{}
    , m_timeSlowShader{}
    , m_timeSlowZoom(1.0f)
    , m_timeSlowGray(0.0f)
    , m_timeSlowLocGray(-1)
    , m_timeSlowLocVignette(-1)
    , m_respawnPrepTimer(0.0f)
    , m_lives(STARTING_LIVES)
    , m_respawnTimer(0.0f)
    , m_lifeAnimIndex(-1)
    , m_lifeAnimTimer(0.0f)
    , m_gameOver(false)
    , m_levelStartScore(0)
    , m_enemyActivateTimer(0.0f)
    , m_enemy1RespawnTimer(ENEMY_RESPAWN_DELAY)
    , m_frigateRespawnTimer(ENEMY_RESPAWN_DELAY)
    , m_torpedoRespawnTimer(ENEMY_RESPAWN_DELAY)
    , m_enemy2RespawnTimer(ENEMY_RESPAWN_DELAY)
    , m_enemy2FrigateRespawnTimer(ENEMY_RESPAWN_DELAY)
    , m_enemy2FighterRespawnTimer(ENEMY_RESPAWN_DELAY)
    , m_bomberRespawnTimer(BOMBER_RESPAWN_DELAY)
    , m_score(0)
    , m_t1Kills(0)
    , m_t2Kills(0)
    , m_t1Defeated(false)
    , m_t2Defeated(false)
    , m_t3Defeated(false)
{
    // Ansimuz "Warped Shooting FX" strips — the sheet IS the projectile:
    // it animates continuously during flight. Impact bursts play once at
    // the collision point. Paths resolve "assets/" then "../../assets/".
    m_projSkinType1.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/charged/spritesheet.png", 6);
    m_projSkinType2.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/crossed/spritesheet.png", 6);
    m_impactSkinType1.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/hits/Hits-2/spritesheet.png", 7);
    m_impactSkinType2.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/hits/hits-4/spritesheet.png", 7);
    m_projSkinFrigate.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/Pulse/spritesheet.png", 4);
    m_impactSkinFrigate.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/hits/hits-1/spritesheet.png", 5);
    m_projSkinTorpedo.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/spark/spritesheet.png", 5);
    m_impactSkinTorpedo.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/hits/Hits-6/spritesheet.png", 7);
    m_projSkinT2Frigate.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/waveform/spritesheet.png", 4);
    m_impactSkinT2Frigate.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/hits/Hits-5/spritesheet.png", 7);
    m_projSkinT2Fighter.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/Bolt/spritesheet.png", 4);
    m_impactSkinT2Fighter.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/hits/Hits-3/spritesheet.png", 5);

    // Wave 1: the Fighter gets introductory pacing (slow, no predictive
    // aim). The Torpedo Ship receives the same profile when it spawns.
    m_testEnemy.SetWaveBehavior(1);

    // Type 3 identity: the Bomber uses the Nautolan "Dreadnought" hull
    // (variant 3) so its destruction plays the matching Dreadnought strip.
    m_bomber.SetVisualVariant(3);
    m_bomber2.SetVisualVariant(3); // Wave-3 twin fields the same hull

    // Starfield is chunk-generated at draw time (infinite world) — no
    // stored positions, nothing to seed here.
    // m_unlocks needs no setup: a fresh UnlockProgress starts fully
    // locked — session-based rewards never persist across sessions.
}

void Game::Init()
{
    // ------------------------------------------------------------------------
    // Camera2D Initialization
    // Directly targets m_player.m_position via friendship (zero getters used)
    // ------------------------------------------------------------------------
    m_camera.target = m_player.m_position;
    m_camera.offset = Vector2{ static_cast<float>(m_screenWidth) / 2.0f,
                                 static_cast<float>(m_screenHeight) / 2.0f }; // Center on screen
    m_camera.rotation = 0.0f; // Fixed 0 rotation
    m_camera.zoom = 1.5f; // Fixed 1.5x zoom

    // Place any enabled enemies at random positions inside the visible
    // camera area. During Wave 1's announcement stage every enemy is
    // disabled, so this is a no-op until UpdateWave1 spawns the Fighter.
    RepositionEnemiesInView();

    // Bomber (Type 3): exactly one instance at a random WORLD position —
    // anywhere in the arena including off-camera, never on the player.
    // If no valid spot is found (practically impossible), the constructor
    // position is kept as a safe fallback.
    {
        Vector2 bomberPos;
        if (TryFindBomberSpawnPos(bomberPos))
        {
            m_bomber.ResetTo(bomberPos);
        }
    }

    // Enemies wait briefly before starting their AI pursuit
    m_enemyActivateTimer = ENEMY_ACTIVATION_DELAY;

    // Seed the world-wide asteroid field: the whole arena is populated at
    // start (random positions, min separation, clear of the player) so the
    // environment feels occupied from the first frame.
    for (int i = 0; i < ASTEROID_FIELD_TARGET; ++i)
    {
        SpawnAsteroid();
    }

    // The Main Menu needs a visible OS cursor for mouse navigation.
    // Gameplay hides it again for the custom reticle — StartNewGame()
    // calls DisableCursor() at the moment the run begins.
    EnableCursor();

    // Storyline intro card — loaded once, drawn only while armed.
    m_storyline = AssetLoader::TryLoadTexture("waves/storyline asset.png");
    if (m_storyline.id != 0)
    {
        SetTextureFilter(m_storyline, TEXTURE_FILTER_BILINEAR);
    }

    // Life-state sheet (VICTORY / GAME OVER / TRY AGAIN sprites).
    m_lifeStates = AssetLoader::TryLoadTexture("waves/life states.png");
    if (m_lifeStates.id != 0)
    {
        SetTextureFilter(m_lifeStates, TEXTURE_FILTER_BILINEAR);
    }
}

Game::~Game()
{
    if (m_storyline.id != 0)
    {
        UnloadTexture(m_storyline);
    }
    if (m_lifeStates.id != 0)
    {
        UnloadTexture(m_lifeStates);
    }
    if (m_timeSlowTarget.texture.id != 0)
    {
        UnloadRenderTexture(m_timeSlowTarget);
    }
    if (m_timeSlowShader.id != 0)
    {
        UnloadShader(m_timeSlowShader);
    }
}

// ----------------------------------------------------------------------------
// EnsureTimeSlowResources — lazy allocation of the post-process pair. The
// render texture is (re)created only when missing or when the screen size
// changes; the shader is compiled once per session. Both are released in
// ~Game, so nothing leaks and nothing is rebuilt per frame.
// ----------------------------------------------------------------------------
void Game::EnsureTimeSlowResources()
{
    if (m_timeSlowTarget.texture.id == 0 ||
        m_timeSlowTarget.texture.width != m_screenWidth ||
        m_timeSlowTarget.texture.height != m_screenHeight)
    {
        if (m_timeSlowTarget.texture.id != 0)
        {
            UnloadRenderTexture(m_timeSlowTarget);
        }
        m_timeSlowTarget = LoadRenderTexture(m_screenWidth, m_screenHeight);
    }
    if (m_timeSlowShader.id == 0)
    {
        m_timeSlowShader = LoadShaderFromMemory(TIMESLOW_VS, TIMESLOW_FS);
        if (m_timeSlowShader.id != 0)
        {
            m_timeSlowLocGray = GetShaderLocation(m_timeSlowShader, "uGrayscale");
            m_timeSlowLocVignette = GetShaderLocation(m_timeSlowShader, "uVignette");
        }
    }
}

void Game::Update(float dt)
{
    if (dt <= 0.0f) return;

    // Background music: resolved BEFORE every early return so the
    // director keeps pumping in every state. Gameplay music plays ONLY
    // while a wave is live — active combat, wave transitions, boss
    // fights. Every menu or non-active screen gets menu music instead:
    // Main Menu, storyline intro, pause/dev/redeem overlays, the TRY
    // AGAIN death window (player dead), and the GAME OVER / VICTORY
    // end screens. Because every overlay resolves to the same menu
    // track, moving between them never restarts the music.
    const bool menuScreen =
        m_mainMenuOpen ||
        m_storylineTimer > 0.0f ||          // Commander intro armed
        m_paused ||
        m_devMenuOpen ||
        m_redeem.IsOpen() ||
        m_player.m_isDead ||                // TRY AGAIN + countdown
        m_gameOver ||
        m_victoryOverride ||
        (m_wave5Stage == Wave5Stage::Complete &&
         m_finalRoundStage == FinalRoundStage::Complete);
    m_music.SetTrack(menuScreen
                         ? MusicDirector::Track::Menu
                         : MusicDirector::Track::Gameplay);
    m_music.Update(dt);

    // Main Menu: while open it owns ALL input and every gameplay update
    // below is suspended — the world, score, timer, and timers simply
    // hold their last state. The menu reports a single Action; Game maps
    // it onto the real transition (fresh run / quit) and then closes.
    if (m_mainMenuOpen)
    {
        const MainMenu::Action action = m_mainMenu.Update(dt);
        if (action == MainMenu::Action::StartGame)
        {
            StartNewGame();
            m_mainMenuOpen = false;
        }
        else if (action == MainMenu::Action::QuitGame)
        {
            QuitGame();
        }
        return;
    }

    // ESC quits the application immediately during gameplay — it must
    // NOT pause, resume, or open any menu (temporary behavior). This
    // check runs before the dev menu and pause gates so it wins over
    // both, including while the game is icon-paused — EXCEPT while the
    // Pause Menu's OPTIONS panel is open: there ESC belongs to the
    // panel, which closes itself and returns to the pause menu.
    if (IsKeyPressed(KEY_ESCAPE) &&
        !(m_paused && m_pauseMenu.HandlesEscapeKey()))
    {
        QuitGame();
    }

    // Developer testing menu (F10): while open it owns ALL input and
    // every gameplay update below is suspended — a full pause. F10
    // closes (ESC quits the app instead — handled above); closing
    // without a selection resumes untouched.
    // The redeem screen and storyline intro are modal: F10 must not open
    // the dev menu over either (a jump would also cancel the intro).
    if (IsKeyPressed(KEY_F10) && !m_redeem.IsOpen() &&
        m_storylineTimer <= 0.0f)
    {
        m_devMenuOpen = !m_devMenuOpen;
        m_devMenuSelection = 0;
    }
    if (m_devMenuOpen)
    {
        UpdateDevMenu();
        return;
    }

    // Pause icon (top-right corner): a left-click inside its rect opens
    // the Pause Menu — but only where CanOpenPauseMenu() allows (never
    // during cinematics, wave announcements/prep, the galaxy warp,
    // Game Over, or the post-Victory freeze). While the menu is open it
    // owns ALL input and every gameplay update below is suspended —
    // the same full-freeze pattern as the dev menu — and only its own
    // RESUME / confirmed MAIN MENU actions close it (ESC quits the app
    // instead, handled above). Clicks on the icon are also ignored by
    // the player's shooting toggle (see Player.cpp).
    const bool iconClicked = !m_paused &&
        IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
        PointInPauseIcon(GetMousePosition()) &&
        CanOpenPauseMenu();
    if (iconClicked)
    {
        // Button feedback: press animation stamp + UI click sound.
        m_menuPressTime = GetTime();
        PlayUiClick();
    }
    if (m_paused)
    {
        const PauseMenu::Action action = m_pauseMenu.Update(dt);
        if (action == PauseMenu::Action::Resume)
        {
            m_paused = false;
            // Hand control back to gameplay: hide the OS cursor for the
            // reticle again (mirrors StartNewGame).
            DisableCursor();
        }
        else if (action == PauseMenu::Action::QuitToMenu)
        {
            ReturnToMainMenu();
        }
        return;
    }
    // Redeem screen: modal reward display — owns ALL input and suspends
    // every gameplay update while open (same full-freeze contract as the
    // pause menu). Placed before the pause-icon activation so a click
    // that dismisses the screen cannot also open the pause menu, and so
    // the pause icon/dev menu stay unreachable underneath it. Update()
    // also ticks the reopen cooldown and handles the LEFT-ARROW reopen
    // during normal gameplay. The OS cursor returns for card interaction
    // and the reticle takes over again the moment it closes.
    const bool redeemWasOpen = m_redeem.IsOpen();
    m_redeem.Update(dt);
    if (m_redeem.IsOpen())
    {
        if (!redeemWasOpen) EnableCursor();
        return;
    }
    if (redeemWasOpen) DisableCursor();

    // Storyline intro: player-paced Commander transmission at the start
    // of a fresh run. Armed only by StartNewGame — dev-menu wave jumps
    // and wave restarts never set it. While armed, UpdateStoryline owns
    // ALL input (clicks advance the dialogue and can never reach gameplay)
    // and every gameplay system below stays frozen — Wave 1's
    // announcement cannot begin a frame early. Only the living backdrop
    // (background + asteroid drift) keeps animating.
    if (m_storylineTimer > 0.0f)
    {
        UpdateStoryline(dt);
        return;
    }

    // Storyline -> Wave-1 fade: gameplay resumes UNDERNEATH the fading
    // overlay (the Wave-1 announcement clock starts here), so the black
    // veil simply lifts onto the normal wave intro — no overlap with the
    // story panel, which is already gone.
    if (m_storylineFadeTimer > 0.0f)
    {
        m_storylineFadeTimer -= dt;
        if (m_storylineFadeTimer < 0.0f) m_storylineFadeTimer = 0.0f;
    }

    if (iconClicked)
    {
        m_paused = true;
        m_pauseMenu.Open();
        // The pause menu and its Options sub-panel need a real OS cursor
        // for mouse navigation — gameplay hid it for the reticle.
        EnableCursor();
        return;
    }

    // HUD status-icon column: refresh activation order from live state
    // every frame (frozen while paused, consistent with frozen timers).
    UpdateHudIconOrder();

    // Weapon slot clicks: the left-side column under the hearts selects
    // weapons through the same Player::SelectWeapon path as keys 1-4 —
    // locked slots are ignored inside it. Clicks on the column never
    // reach the shooting toggle (suppressed in Player::Update).
    if (!m_player.m_isDead &&
        IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        const int slot = WeaponSlotIndexAt(GetMousePosition());
        if (slot >= 0)
        {
            m_player.SelectWeapon(slot);
        }
    }

    // Game Over (third life lost): the entire world freezes — no enemy,
    // boss, projectile, timer, or player updates run — and the dedicated
    // GAME OVER menu owns ALL input (STATS / MAIN MENU / QUIT). The dev
    // menu above stays live so testing jumps can still reset the run.
    // The OS cursor returns for tab interaction, edge-triggered exactly
    // once per game-over entry; DevJumpToWave hands it back to the
    // reticle when the run resets.
    if (m_gameOver)
    {
        if (!m_gameOverCursorOn)
        {
            m_gameOverCursorOn = true;
            EnableCursor();
            m_gameOverMenu.Open(m_score,
                                static_cast<int>(m_gameTimer));
        }
        const GameOverMenu::Action action = m_gameOverMenu.Update();
        if (action == GameOverMenu::Action::QuitToMenu)
        {
            ReturnToMainMenu();
        }
        else if (action == GameOverMenu::Action::Quit)
        {
            QuitGame();
        }
        return;
    }

    // Victory (Wave 5 AND the Final Round genuinely complete, or the
    // dev menu's CODE VICTORY override): the entire world freezes —
    // no enemy, boss, projectile, timer, or player updates run — and
    // the dedicated VICTORY menu owns ALL input (STATS / MAIN MENU /
    // QUIT), identical to the GAME OVER block above. The dev menu stays
    // live so testing jumps can still reset the run. The OS cursor
    // returns for tab interaction, edge-triggered exactly once per
    // victory entry; DevJumpToWave hands it back to the reticle when
    // the run resets.
    if (m_victoryOverride ||
        (m_wave5Stage == Wave5Stage::Complete &&
         m_finalRoundStage == FinalRoundStage::Complete))
    {
        if (!m_victoryCursorOn)
        {
            m_victoryCursorOn = true;
            EnableCursor();
            m_victoryMenu.Open(m_score,
                               static_cast<int>(m_gameTimer));
        }
        const VictoryMenu::Action action = m_victoryMenu.Update();
        if (action == VictoryMenu::Action::QuitToMenu)
        {
            ReturnToMainMenu();
        }
        else if (action == VictoryMenu::Action::Quit)
        {
            QuitGame();
        }
        return;
    }

    // Ambient background animation time + shooting stars
    m_background.Update(dt, m_camera);

    // Galaxy transportation: warp timer + one-time mid-transition relocation
    UpdateTransport(dt);

    // Black hole at the galaxy's center: physical contact relocates the
    // player instantly (no key, no animation).
    CheckBlackHoleContact(dt);

    // Black-hole + galaxy screen flashes decay (1s each, armed on contact)
    if (m_blackHoleFlashTimer > 0.0f)
    {
        m_blackHoleFlashTimer -= dt;
    }
    if (m_galaxyFlashTimer > 0.0f)
    {
        m_galaxyFlashTimer -= dt;
    }

    // Weapon 6 (Zapper) availability follows the live Final Round stage —
    // re-asserted every frame so wave jumps, boss defeat, and battle end
    // all resolve correctly without touching Player internals.
    m_player.SetWeapon6Allowed(
        m_finalRoundStage == FinalRoundStage::Intro ||
        m_finalRoundStage == FinalRoundStage::Active);

    // Weapon 2 (Big Space Gun, key 4) unlocks on Wave-1 completion —
    // m_wave1Stage stays Complete through Waves 2-5 and the Final Round,
    // and wave jumps back to Wave 1 re-lock it, matching a fresh run.
    m_player.SetWeapon2Allowed(m_wave1Stage == WaveStage::Complete);

    // 1. Update player (player reads camera to calculate world-space mouse
    // target). Skipped during the warp — controls are suspended, and every
    // gameplay variable keeps its last value (nothing is reset). Also
    // suspended during the Final Round death sequence: normal gameplay
    // pauses while the boss's destruction strip plays.
    if (m_transportTimer <= 0.0f &&
        m_finalRoundStage != FinalRoundStage::Defeat)
    {
        m_player.Update(dt, m_camera);
    }

    // 1a. Death edge: one strong shake as the ship's explosion begins,
    // plus the 3-Life bookkeeping — health reaching zero costs exactly
    // one life. The third loss ends the run (Game Over freezes the
    // world); earlier losses arm the 5s auto-respawn countdown. The
    // Magnet Stone attraction ends instantly on death.
    if (m_player.m_isDead && !m_playerWasDead)
    {
        AddCameraShake(SHAKE_DEATH);
        --m_lives;
        // Heart-loss feedback: the lost slot plays its 7-frame strip
        // once (skipped at zero lives — every heart is already gone)
        // while the life-lost sound fires on EVERY loss including the
        // last. Armed only on this rising edge, so nothing can retrigger
        // it during the death sequence.
        if (m_lives > 0)
        {
            m_lifeAnimIndex = m_lives;
            m_lifeAnimTimer = 0.0f;
        }
        PlayLifeLostSound();
        m_magnetTimer = 0.0f;
        if (m_lives <= 0)
        {
            m_lives = 0;
            m_gameOver = true;
            // The run is over — record the final score/time if it beats
            // the stored best (no-op otherwise).
            m_highScore.SubmitRun(m_score, m_gameTimer);
        }
        else
        {
            m_respawnTimer = RESPAWN_DELAY_SECONDS;
        }
    }
    m_playerWasDead = m_player.m_isDead;

    // Auto-respawn countdown: ~5s after death the player returns — the
    // Final Round resumes in place; a normal level restarts from its
    // beginning with only that level's score discarded (the run-wide
    // playtimer keeps accumulating).
    if (m_player.m_isDead && m_respawnTimer > 0.0f)
    {
        m_respawnTimer -= dt;
        if (m_respawnTimer <= 0.0f)
        {
            m_respawnTimer = 0.0f;
            PerformRespawn();
        }
    }

    // Heart-loss animation: advance the one-shot strip; when it runs
    // out the heart stays gone (its slot is already past m_lives).
    if (m_lifeAnimIndex >= 0)
    {
        m_lifeAnimTimer += dt;
        if (m_lifeAnimTimer >=
            static_cast<float>(LIFE_ANIM_SLOT_FRAMES) / LIFE_ANIM_FPS)
        {
            m_lifeAnimIndex = -1;
        }
    }

    // 2. Spawn a bullet if the player requested one this frame — held
    // during the respawn-preparation window so the player cannot shoot
    // while enemies are parked (wave transitions reuse the same hold).
    if (m_player.m_shotRequested)
    {
        m_player.m_shotRequested = false;
        if (m_respawnPrepTimer <= 0.0f)
        {
            SpawnPlayerBullet();
        }
    }

    // 3. Update projectiles
    UpdateBullets(dt);

    // 3a. Asteroids: drift/rotate, spawn cadence, cull, player contact
    UpdateAsteroids(dt);

    // 3a2. Player bullets vs enemies + asteroids (hit -> damage + removal)
    CheckBulletEnemyHits();

    // 3a3. Player bullets vs the Final Round boss (shield-first damage)
    CheckBulletBossHits();

    // 3b. Update healing stones (spawn timer, lifetime, collection)
    UpdateHealingStones(dt);

    // 3b1. Wave-4 stones: booster spawns, enemy energy drops, collection,
    // Q activation — internally gated on Wave4Stage::Active.
    UpdateWave4Stones(dt);

    // 3b1b. Wave-5 completion rewards: Magnet Stone spawns/collection +
    // attraction timer, Teleport Galaxy spawn/collect — Final Round only.
    UpdateBossRewards(dt);

    // 3b2. Collection FX: homing particles, burst rings, player glow
    UpdateCollectEffects(dt);

    // 3b3. Shield impact FX aging (flash + ripple)
    UpdateShieldImpacts(dt);

    // 3b4. Asteroid debris FX aging (rock chips + sparks)
    UpdateAsteroidFX(dt);

    // 3b4a. Player-hit spark strips aging (Final Round boss feedback)
    UpdateHitSparks(dt);

    // 3b5. Cosmic gathering motes (black-hole teleport only)
    UpdateCosmicGather(dt);

    // 3b6. Critical-health suppression: decides whether enemies are held
    // outside the camera view this frame (retreat + 3s recovery hold).
    UpdateEnemySuppression(dt);

    // Respawn preparation countdown: armed once by the player-respawn path
    // below, never re-armed per frame. Runs unconditionally so critical-
    // health suppression can neither stall nor restart it.
    if (m_respawnPrepTimer > 0.0f)
    {
        m_respawnPrepTimer -= dt;
    }

    // 3c. Activation delay: at game start and after player respawn, enemies
    // hold position inside the view for ENEMY_ACTIVATION_DELAY seconds
    // before their AI pursuit begins. Bullet hits still work during this.
    if (m_enemyActivateTimer > 0.0f)
    {
        m_enemyActivateTimer -= dt;
    }
    else if (m_enemiesSuppressed)
    {
        // Critical health / recovery hold: enemy AI is fully suspended for
        // EVERY implemented form (Type 1 Fighter/Frigate/Torpedo, Type 2
        // Torpedo/Frigate/Fighter) — Update() never runs, so no fire flag
        // can be set and no new attack can launch. Enemies are smoothly
        // pushed outside the camera view instead.
        UpdateEnemyRetreat(dt);
    }
    else if (m_respawnPrepTimer > 0.0f)
    {
        // Respawn preparation: enemies hold position — Update() never runs,
        // so no form can set a fire flag or launch an attack. Contact and
        // in-flight projectile damage are gated separately below.
        // Critical-health suppression (checked above) still takes priority.
    }
    else
    {
        // 3d. Update test enemy (wander -> follow-behind; destroyed enemies stay inert)
        // Disabled enemies are skipped entirely — frozen, silent, harmless.
        const Vector2 playerFacing = { std::cos(m_player.m_rotation), std::sin(m_player.m_rotation) };

        // Nearest-neighbour separation: with seven hunters alive, giving each
        // ship "the other enemy" isn't enough — every ship steers away from
        // its CLOSEST living sibling so they can't stack into one sprite.
        // Positions are last frame's (one frame stale — fine for a soft bias).
        const Vector2 sepPos[6] = { m_testEnemy.position, m_frigate.position,
                                    m_torpedoShip.position, m_testEnemy2.position,
                                    m_enemy2Frigate.position, m_enemy2Fighter.position };
        const bool sepLive[6] = {
            m_enemy1Enabled && !m_testEnemy.IsDestroyed(),
            m_frigateEnabled && !m_frigate.IsDestroyed(),
            m_torpedoEnabled && !m_torpedoShip.IsDestroyed(),
            m_enemy2Enabled && !m_testEnemy2.IsDestroyed(),
            m_enemy2FrigateEnabled && !m_enemy2Frigate.IsDestroyed(),
            m_enemy2FighterEnabled && !m_enemy2Fighter.IsDestroyed() };
        Vector2 sepTarget{ 0.0f, 0.0f };
        auto nearestOther = [&](int self, Vector2 selfPos, Vector2& outPos) -> bool
        {
            float best = 1.0e9f;
            bool found = false;
            outPos = { 0.0f, 0.0f };
            for (int i = 0; i < 6; ++i)
            {
                if (i == self || !sepLive[i]) continue;
                const float d = std::hypot(sepPos[i].x - selfPos.x,
                                           sepPos[i].y - selfPos.y);
                if (d < best) { best = d; outPos = sepPos[i]; found = true; }
            }
            return found;
        };
        bool sepActive = false;

        if (m_enemy1Enabled && !m_testEnemy.IsDestroyed())
        {
            sepActive = nearestOther(0, m_testEnemy.position, sepTarget);
            m_testEnemy.Update(dt, m_player.m_position, playerFacing, m_player.m_velocity, m_camera,
                               WORLD_EXTENT, WORLD_EXTENT,
                               m_player.m_isAccelerating, m_player.m_isDead,
                               sepTarget, sepActive);

            // Enemy Type 1 firing: one plasma orb per shot. The enemy picks
            // the aim point (alternating current-position / predictive);
            // Game launches toward it. Fixed trajectory — no homing.
            if (m_testEnemy.m_shotRequested)
            {
                m_testEnemy.m_shotRequested = false;
                FireEnemyProjectile(m_testEnemy, &m_projSkinType1, &m_impactSkinType1,
                                    m_wave1Stage == WaveStage::Fighter
                                        ? WAVE1_T1_PROJ_SPEED : ENEMY_PROJ_SPEED,
                                    ENEMY1_PROJ_DAMAGE,
                                    ENEMY1_PROJ_COLOR, 0.0f);
            }
        }

        // 3d2. Frigate (Type 1 orbit form): same fire path, own cadence
        // (0.9s, set inside Enemy) and Pulse/Hits-1 strips.
        if (m_frigateEnabled && !m_frigate.IsDestroyed())
        {
            sepActive = nearestOther(1, m_frigate.position, sepTarget);
            m_frigate.Update(dt, m_player.m_position, playerFacing, m_player.m_velocity, m_camera,
                             WORLD_EXTENT, WORLD_EXTENT,
                             m_player.m_isAccelerating, m_player.m_isDead,
                             sepTarget, sepActive);

            if (m_frigate.m_shotRequested)
            {
                m_frigate.m_shotRequested = false;
                FireEnemyProjectile(m_frigate, &m_projSkinFrigate, &m_impactSkinFrigate,
                                    FRIGATE_PROJ_SPEED, FRIGATE_PROJ_DAMAGE,
                                    FRIGATE_PROJ_COLOR, 0.0f);
            }
        }

        // 3d3. Torpedo Ship (Type 1 sweep form): heavier shots fired as a
        // two-shot sequence — the second projectile is queued briefly.
        if (m_torpedoEnabled && !m_torpedoShip.IsDestroyed())
        {
            sepActive = nearestOther(2, m_torpedoShip.position, sepTarget);
            m_torpedoShip.Update(dt, m_player.m_position, playerFacing, m_player.m_velocity, m_camera,
                                 WORLD_EXTENT, WORLD_EXTENT,
                                 m_player.m_isAccelerating, m_player.m_isDead,
                                 sepTarget, sepActive);

            if (m_torpedoShip.m_shotRequested)
            {
                m_torpedoShip.m_shotRequested = false;
                FireEnemyProjectile(m_torpedoShip, &m_projSkinTorpedo, &m_impactSkinTorpedo,
                                    TORPEDO_PROJ_SPEED, TORPEDO_PROJ_DAMAGE,
                                    TORPEDO_PROJ_COLOR, TORPEDO_SECOND_SHOT_DELAY);
            }
        }

        // 3e. Update front interceptor (same follow-behind rules as Type 1)
        if (m_enemy2Enabled && !m_testEnemy2.IsDestroyed())
        {
            sepActive = nearestOther(3, m_testEnemy2.position, sepTarget);
            m_testEnemy2.Update(dt, m_player.m_position, playerFacing, m_player.m_velocity, m_camera,
                                WORLD_EXTENT, WORLD_EXTENT,
                                m_player.m_isAccelerating, m_player.m_isDead,
                                sepTarget, sepActive);

            // Enemy Type 2 firing: one shot per cooldown, faster than
            // Type 1.
            if (m_testEnemy2.m_shotRequested)
            {
                m_testEnemy2.m_shotRequested = false;
                const float fdx = m_player.m_position.x - m_testEnemy2.position.x;
                const float fdy = m_player.m_position.y - m_testEnemy2.position.y;
                const float flen = std::hypot(fdx, fdy);
                if (flen > 1.0f)
                {
                    const Vector2 dir = { fdx / flen, fdy / flen };
                    const Vector2 spawnPos = { m_testEnemy2.position.x + dir.x * 24.0f,
                                               m_testEnemy2.position.y + dir.y * 24.0f };
                    const float projSpeed =
                        (m_wave1Stage == WaveStage::TorpedoShip)
                            ? WAVE1_T2_PROJ_SPEED : ENEMY2_PROJ_SPEED;
                    const Vector2 velocity = { dir.x * projSpeed, dir.y * projSpeed };
                    m_enemyProjectiles.emplace_back(spawnPos, velocity,
                                                    ENEMY2_PROJ_COLOR, ENEMY2_PROJ_DAMAGE,
                                                    &m_projSkinType2, &m_impactSkinType2);
                    PlayEnemyShootSound(); // Type 2 Torpedo Ship fire SFX
                }
            }
        }

        // 3e2. Type 2 Frigate (flanker): burst fire is gated inside the
        // enemy until a flank pass completes; Game launches shot + staggered
        // follow-ups through the pending-shot queue.
        if (m_enemy2FrigateEnabled && !m_enemy2Frigate.IsDestroyed())
        {
            sepActive = nearestOther(4, m_enemy2Frigate.position, sepTarget);
            m_enemy2Frigate.Update(dt, m_player.m_position, playerFacing, m_player.m_velocity, m_camera,
                                   WORLD_EXTENT, WORLD_EXTENT,
                                   m_player.m_isAccelerating, m_player.m_isDead,
                                   sepTarget, sepActive);

            if (m_enemy2Frigate.m_shotRequested)
            {
                m_enemy2Frigate.m_shotRequested = false;
                FireInterceptorProjectile(m_enemy2Frigate,
                                          &m_projSkinT2Frigate, &m_impactSkinT2Frigate,
                                          T2FRIGATE_PROJ_SPEED, T2FRIGATE_PROJ_DAMAGE,
                                          T2FRIGATE_PROJ_COLOR, T2FRIGATE_BURST_COUNT);
            }
        }

        // 3e3. Type 2 Fighter (evasive pursuer): quick single shots while
        // weaving on a loose follow — same fast projectile class.
        if (m_enemy2FighterEnabled && !m_enemy2Fighter.IsDestroyed())
        {
            sepActive = nearestOther(5, m_enemy2Fighter.position, sepTarget);
            m_enemy2Fighter.Update(dt, m_player.m_position, playerFacing, m_player.m_velocity, m_camera,
                                   WORLD_EXTENT, WORLD_EXTENT,
                                   m_player.m_isAccelerating, m_player.m_isDead,
                                   sepTarget, sepActive);

            if (m_enemy2Fighter.m_shotRequested)
            {
                m_enemy2Fighter.m_shotRequested = false;
                FireInterceptorProjectile(m_enemy2Fighter,
                                          &m_projSkinT2Fighter, &m_impactSkinT2Fighter,
                                          T2FIGHTER_PROJ_SPEED, T2FIGHTER_PROJ_DAMAGE,
                                          T2FIGHTER_PROJ_COLOR, 1);
            }
        }

        // 3e4. Wave 3: spawn director, roster AI/fire, and both Type 3
        // bombers — all inside the same suppression/prep gate as the
        // fixed enemies so safe periods stay safe.
        if (m_wave3Stage == Wave3Stage::Active)
        {
            UpdateW3Spawns(dt);
            UpdateW3Enemies(dt);
            UpdateW3Bombers(dt);
        }

        // 3e5. Wave 4: the SAME spawn director, roster AI/fire, and
        // tactical-bomber launch handling as Wave 3's roster wave — only
        // the stage, roster state, and bomber targeting differ.
        if (m_wave4Stage == Wave4Stage::Active)
        {
            UpdateSpawnDirector(dt, m_w4Roster, m_w4MiniWave, m_w4SpawnClock, 6, 4);
            UpdateRosterEnemies(dt, m_w4Roster);
            UpdateW4Bombers(dt);
        }

        // 3e6. Wave 5: the SAME spawn director, roster AI/fire, and
        // tactical-bomber launch handling — six mini-waves, one bomber.
        if (m_wave5Stage == Wave5Stage::Active)
        {
            UpdateSpawnDirector(dt, m_w5Roster, m_w5MiniWave, m_w5SpawnClock, 7, 6);
            // Time Slow: roster enemies freeze in place — Update is skipped
            // entirely so position, AI state, and fire timers are preserved
            // and resume naturally when the effect ends.
            if (m_timeSlowTimer <= 0.0f)
            {
                UpdateRosterEnemies(dt, m_w5Roster);
                UpdateW5Bombers(dt);
            }
            UpdateW5Apocalypse(dt);
        }

        // 3e7. Final Round: the boss mini-wave director + roster AI/fire
        // and the Type 3 launch/respawn lifecycle — inside the same
        // suppression/prep gate so safe periods stay safe. The boss
        // itself is driven separately by UpdateFinalRound.
        if (m_finalRoundStage == FinalRoundStage::Intro ||
            m_finalRoundStage == FinalRoundStage::Active)
        {
            UpdateBossEnemies(dt);
            UpdateBossBombers(dt);
        }

    }

    // 3f. Accidental enemy-player contact: damage + instant explosion.
    // Runs every frame — including the AI activation window — so a ship
    // touching the player can never "pause" mid-contact waiting for the
    // delay to expire. Its own guards still skip dead/warping/suppressed.
    CheckEnemyPlayerContacts();

    // Final Round: boss protected-zone push-out + contact damage/spark.
    CheckBossPlayerContact();

    // 3f1. Bomber mutual destruction: a live Bomber touching another enemy
    // or an asteroid destroys BOTH parties — the same rule the player
    // contact path already applies, extended to non-player contacts.
    ResolveBomberMutualDestruction();

    // 3f1b. Wave-3 mutual destruction: roster enemies vs each other,
    // asteroids, and both Type 3 bombers (both parties explode).
    if (m_wave3Stage == Wave3Stage::Active)
    {
        ResolveW3Collisions();
    }

    // 3f1c. Wave-4 mutual destruction: the shared roster collision rules
    // with BOTH tactical bombers in the bomber slots.
    if (m_wave4Stage == Wave4Stage::Active)
    {
        ResolveW4Collisions();
    }

    // Wave 5: same non-player destruction rules for its roster + bomber.
    if (m_wave5Stage == Wave5Stage::Active)
    {
        ResolveW5Collisions();
    }

    // Final Round: same non-player destruction rules for the boss
    // roster with the Type 3 bomber in the bomber slot. The boss hull
    // is not a combatant here — enemy/boss contact has no effect.
    if (m_finalRoundStage == FinalRoundStage::Intro ||
        m_finalRoundStage == FinalRoundStage::Active)
    {
        EnemyBomber* bombers[] = { &m_bomber };
        ResolveRosterCollisions(m_bossRoster, bombers, 1);
    }

    // 3f2. Wave 1 progression: stage transitions + the sequential spawn.
    // Deferred while enemies are suppressed so no new combatant can enter
    // the camera during the critical-health safe period.
    if (!m_enemiesSuppressed)
    {
        UpdateWave1(dt);
        UpdateWave2(dt);
        UpdateWave3(dt);
        UpdateWave4(dt);
        UpdateWave5(dt);
    }

    // Time Slow: activation, effect countdown, and post-effect cooldown.
    // Runs every frame so the cooldown keeps ticking during later waves.
    UpdateTimeSlow(dt);

    // Orbit Splash: same lifecycle — runs after Time Slow so the mutual-
    // exclusion check sees this frame's freshest slow timer.
    UpdateOrbitSplash(dt);

    // Final Round: intro flight -> combat volleys -> death sequence.
    // Runs every frame; internally no-ops outside its live stages.
    UpdateFinalRound(dt);

    // Overall gameplay timer: ONE run-wide clock from the first
    // gameplay frame through Wave 1-5 and the Final Boss. It counts
    // every live gameplay moment — combat, wave/mini-wave prep holds
    // (the 3s start-of-wave invulnerability included), death
    // countdowns, and respawn grace — and never resets on wave
    // transitions, life loss, level restarts, or respawns. It pauses
    // only for non-gameplay sequences: the Wave-1 announcement, the
    // Final Round intro flight and death cinematic, the victory
    // freeze, Game Over, and the dev menu (which early-returns above).
    const bool gameplayLive =
        m_wave1Stage != WaveStage::Announcement &&
        m_finalRoundStage != FinalRoundStage::Intro &&
        m_finalRoundStage != FinalRoundStage::Defeat &&
        m_finalRoundStage != FinalRoundStage::Complete;
    if (m_gameTimerRunning && gameplayLive && !m_gameOver)
    {
        m_gameTimer += dt;
    }

    // 3g. Respawn destroyed enemies after ENEMY_RESPAWN_DELAY seconds —
    // suspended while enemies are suppressed so nothing re-enters view.
    if (!m_enemiesSuppressed)
    {
        UpdateEnemyRespawns(dt);

        // 3g2. Bomber respawn after BOMBER_RESPAWN_DELAY seconds — runs
        // whenever the Bomber exists. During Wave 1 a non-player death
        // (ram, mutual destruction) returns it in-view so the wave can
        // still demand its genuine defeat; post-wave it keeps the classic
        // world-ring spawn. A genuine kill still completes the wave first
        // (UpdateWave1 above), after which the sandbox respawn applies.
        // Wave 3 owns BOTH bombers' respawns while it is active; Wave 4
        // owns m_bomber's tactical respawn the same way.
        if (BomberActive() && m_wave3Stage != Wave3Stage::Active &&
            m_wave4Stage != Wave4Stage::Active &&
            m_wave5Stage != Wave5Stage::Active &&
            m_finalRoundStage == FinalRoundStage::Inactive)
        {
            UpdateBomberRespawn(dt);
        }

        // Wave-3 respawns: roster enemies + both Type 3 bombers return
        // after environmental deaths (and early genuine bomber kills).
        if (m_wave3Stage == Wave3Stage::Active)
        {
            UpdateW3Respawns(dt);
        }

        // Wave-4 respawns: roster enemies + the tactical bomber return
        // after environmental deaths (and early genuine bomber kills).
        if (m_wave4Stage == Wave4Stage::Active)
        {
            UpdateW4Respawns(dt);
        }

        // Wave-5 respawns: roster enemies + the tactical bomber return
        // after environmental deaths (and early genuine bomber kills).
        if (m_wave5Stage == Wave5Stage::Active)
        {
            UpdateW5Respawns(dt);
        }

        // Final Round respawns: boss roster enemies return after
        // environmental deaths. The Type 3 lifecycle is owned by
        // UpdateBossBombers' flat 15s rule instead.
        if (m_finalRoundStage == FinalRoundStage::Intro ||
            m_finalRoundStage == FinalRoundStage::Active)
        {
            UpdateRosterRespawns(dt, m_bossRoster);
        }
    }

    // 3g3. Bomber bombs: projectile flight, destination sequence, finale.
    // Time Slow: enemy ordnance keeps flying but at a reduced speed.
    const float ordnanceDt = dt * (m_timeSlowTimer > 0.0f ? W5_TIMESLOW_PROJ_SCALE : 1.0f);
    UpdateBombs(ordnanceDt);

    // 3h. Enemy projectiles: move, expire, and damage the player
    UpdateEnemyProjectiles(ordnanceDt);
    UpdateProjectileImpacts(dt);

    // Queued follow-up shots (Torpedo second shot, Frigate burst) also hold
    // during suppression — no new projectiles may launch in the safe period.
    // Timers freeze rather than expire, so a partially-fired burst simply
    // resumes after the recovery delay.
    if (!m_enemiesSuppressed && m_respawnPrepTimer <= 0.0f)
    {
        UpdatePendingShots(dt);
    }

    // 3i. Bomber: slow wander — camera-bounded during Wave 1, world-wide in
    // the post-wave sandbox. Suspended during critical-health suppression
    // (retreat instead), during the post-respawn preparation hold, and
    // during the announcement stage before it has spawned.
    // Time Slow also freezes the Wave-5 tactical bomber (a normal Wave-5
    // enemy). The timer is only ever >0 during Wave-5 Active gameplay, so
    // earlier waves and the post-wave sandbox are unaffected.
    if (!m_enemiesSuppressed && m_respawnPrepTimer <= 0.0f && BomberActive() &&
        m_timeSlowTimer <= 0.0f)
    {
        // Hazard avoidance hint: summed repulsion from asteroids and live
        // enemies so the Bomber steers around mutual-destruction contacts.
        Vector2 bomberAvoid = { 0.0f, 0.0f };
        if (!m_bomber.IsDestroyed())
        {
            for (const Asteroid& asteroid : m_asteroids)
            {
                if (!asteroid.IsDestroyed())
                {
                    AccumulateBomberAvoidance(bomberAvoid, m_bomber.position,
                                              m_bomber.radius, asteroid.position,
                                              asteroid.collisionRadius);
                }
            }
            auto avoidEnemy = [&](auto& enemy, bool enabled)
            {
                if (enabled && !enemy.IsDestroyed())
                {
                    AccumulateBomberAvoidance(bomberAvoid, m_bomber.position,
                                              m_bomber.radius, enemy.position,
                                              enemy.radius);
                }
            };
            avoidEnemy(m_testEnemy,       m_enemy1Enabled);
            avoidEnemy(m_frigate,         m_frigateEnabled);
            avoidEnemy(m_torpedoShip,     m_torpedoEnabled);
            avoidEnemy(m_testEnemy2,      m_enemy2Enabled);
            avoidEnemy(m_enemy2Frigate,   m_enemy2FrigateEnabled);
            avoidEnemy(m_enemy2Fighter,   m_enemy2FighterEnabled);

            // Bound the summed hint — the Bomber smooths/clamps it further.
            const float avoidLen = std::hypot(bomberAvoid.x, bomberAvoid.y);
            if (avoidLen > BOMBER_AVOID_VECTOR_MAX && avoidLen > 0.0001f)
            {
                const float s = BOMBER_AVOID_VECTOR_MAX / avoidLen;
                bomberAvoid.x *= s;
                bomberAvoid.y *= s;
            }
        }
        m_bomber.Update(dt, m_player.m_position, m_camera,
                        WORLD_EXTENT, WORLD_EXTENT, m_player.m_isDead,
                        bomberAvoid);
    }

    // 3i2. Bomber attack: the Bomber flags a launch; Game computes a target
    // clamped inside the VISIBLE camera area and spawns the projectile.
    // The bomb then lives independently in m_bombs — destroying the
    // Bomber never affects an in-flight bomb.
    if (!m_enemiesSuppressed && m_respawnPrepTimer <= 0.0f &&
        BomberActive() && m_wave3Stage != Wave3Stage::Active &&
        m_wave4Stage != Wave4Stage::Active &&
        m_wave5Stage != Wave5Stage::Active &&
        m_finalRoundStage == FinalRoundStage::Inactive &&
        !m_bomber.IsDestroyed() && m_bomber.m_bombRequested)
    {
        m_bomber.m_bombRequested = false;

        // Visible world rectangle (camera.offset = half screen size;
        // /zoom = visible half-extents).
        const float halfViewW = m_camera.offset.x / m_camera.zoom;
        const float halfViewH = m_camera.offset.y / m_camera.zoom;
        const float viewMinX = m_camera.target.x - halfViewW;
        const float viewMaxX = m_camera.target.x + halfViewW;
        const float viewMinY = m_camera.target.y - halfViewH;
        const float viewMaxY = m_camera.target.y + halfViewH;

        // Target = player's position clamped into the visible area.
        Vector2 target = {
            std::max(viewMinX, std::min(m_player.m_position.x, viewMaxX)),
            std::max(viewMinY, std::min(m_player.m_position.y, viewMaxY))
        };

        // Wave 1 (any active wave stage): aim NEAR the player rather than
        // exactly on them — a random offset keeps the landing zone
        // forgiving and dodgeable, re-clamped to the view. Post-wave
        // sandbox bombs keep the exact-position target.
        if (m_wave1Stage != WaveStage::Complete)
        {
            const float angle = static_cast<float>(GetRandomValue(0, 628)) / 100.0f;
            const float radius = WAVE1_BOMB_TARGET_MIN_OFFSET +
                static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
                (WAVE1_BOMB_TARGET_MAX_OFFSET - WAVE1_BOMB_TARGET_MIN_OFFSET);
            target.x += std::cos(angle) * radius;
            target.y += std::sin(angle) * radius;
            target.x = std::max(viewMinX, std::min(target.x, viewMaxX));
            target.y = std::max(viewMinY, std::min(target.y, viewMaxY));
        }

        m_bombs.emplace_back(m_bomber.position, target, BOMB_SPEED);
    }

    // 4. Smoothly follow player's new position
    UpdateCamera(dt);
}

void Game::UpdateCamera(float dt)
{
    constexpr float CAMERA_FOLLOW_SPEED = 5.0f;
    const float cameraBlend = 1.0f - std::exp(-CAMERA_FOLLOW_SPEED * dt);

    // Read m_player.m_position directly through class friendship (no getters)
    m_camera.target.x += (m_player.m_position.x - m_camera.target.x) * cameraBlend;
    m_camera.target.y += (m_player.m_position.y - m_camera.target.y) * cameraBlend;

    // Critical-health camera: a sustained severity push-in (system
    // failure zoom) plus a subtle irregular tremor — system instability,
    // not a heartbeat. Zoom target = base * (1 + 0.45 * severity) where
    // severity floors at 0.40 so the effect is visible at the 10%
    // threshold and reaches ~2.2x at 2% health. The lerp always converges
    // on a fixed target — zoom can never accumulate or drift.
    constexpr float CAMERA_BASE_ZOOM = 1.5f;   // matches ctor value
    constexpr float ZOOM_LERP_SPEED  = 5.0f;   // cinematic ease in/out

    float zoomTarget = CAMERA_BASE_ZOOM;
    if (m_player.IsCriticalHealth())
    {
        m_cameraPulseTimer += dt;
        const float intensity = m_player.CriticalIntensity();
        const float severity  = 0.40f + 0.60f * intensity; // 0.40 @10% -> 1.0 @2%
        zoomTarget = CAMERA_BASE_ZOOM * (1.0f + 0.45f * severity);

        // Critical instability: small multi-frequency tremor applied to
        // the follow target AFTER the blend, so it reads as vibration
        // rather than lost tracking. Amplitude grows with severity
        // (~1.2 -> ~4.7 world units) — controlled, never seasick.
        const float t = m_cameraPulseTimer;
        const float jx = std::sin(t * 13.7f) * std::sin(t * 7.3f + 0.8f);
        const float jy = std::sin(t * 11.1f + 1.7f) * std::sin(t * 5.9f + 2.9f);
        const float amp = 1.2f + 3.5f * intensity;
        m_camera.target.x += jx * amp;
        m_camera.target.y += jy * amp;
    }
    else
    {
        m_cameraPulseTimer = 0.0f; // restart the tremor clock on re-entry
    }

    // Acceleration/boost zoom-out: a temporary offset subtracted from
    // whatever target the critical system produced — never a permanent
    // baseline change. Grows with real speed while thrusting, extends
    // further under boost, and is damped to 25% while critical health is
    // active so the critical push-in stays visually dominant.
    float accelTarget = 0.0f;
    if (m_player.m_isThrustingForward && !m_player.m_isDead)
    {
        const float spd = std::hypot(m_player.m_velocity.x, m_player.m_velocity.y);
        const float frac = std::min(1.0f,
            spd / std::max(m_player.m_speedCap, 1.0f));
        accelTarget = 0.10f + 0.10f * frac;   // 0.10..0.20 while thrusting
        if (m_player.m_isAccelerating)
        {
            accelTarget += 0.15f;              // boost extends to ~0.35
        }
        if (m_player.IsCriticalHealth())
        {
            accelTarget *= 0.25f;              // critical zoom-in dominates
        }
    }
    // ~0.5 s cinematic ease toward the target; self-centering on 0 when
    // thrust stops, so repeated boosts can never accumulate zoom-out.
    m_accelZoomOut += (accelTarget - m_accelZoomOut) *
                      (1.0f - std::exp(-2.0f * dt));
    zoomTarget = std::max(0.6f, zoomTarget - m_accelZoomOut);

    const float zoomBlend = 1.0f - std::exp(-ZOOM_LERP_SPEED * dt);
    m_camera.zoom += (zoomTarget - m_camera.zoom) * zoomBlend;

    // Camera shake: amplitude decays exponentially toward zero; while
    // active, a smooth two-axis jitter (summed incommensurate sines —
    // no per-frame randomness) offsets the follow target. Applied LAST so
    // it layers on top of follow + critical tremor without fighting them,
    // and dies out completely — the camera always returns to exact follow.
    m_shakeAmp *= std::exp(-SHAKE_DECAY * dt);
    if (m_shakeAmp < 0.05f)
    {
        m_shakeAmp = 0.0f;
    }
    if (m_shakeAmp > 0.0f)
    {
        m_shakeTime += dt;
        const float jx = std::sin(m_shakeTime * 47.0f) +
                         0.6f * std::sin(m_shakeTime * 31.0f + 1.3f);
        const float jy = std::sin(m_shakeTime * 41.0f + 2.1f) +
                         0.6f * std::sin(m_shakeTime * 29.0f + 0.7f);
        m_camera.target.x += jx * m_shakeAmp * 0.4f;
        m_camera.target.y += jy * m_shakeAmp * 0.4f;
    }
}

void Game::AddCameraShake(float intensity)
{
    // Events add amplitude but the total is clamped — simultaneous impacts
    // can never produce runaway shake, only a capped stronger jolt.
    m_shakeAmp = std::min(m_shakeAmp + intensity, SHAKE_MAX);
}

// ----------------------------------------------------------------------------
// FindAutoTargetEnemy
// Close-range firing assist: the closest LIVE, enabled enemy within
// AUTO_TARGET_RANGE of the player ship wins. Destroyed enemies and
// disabled forms are never candidates; the Bomber counts only while
// BomberActive(). Called once per shot trigger — the player's aim is
// never steered, only the fresh projectile's launch direction.
// ----------------------------------------------------------------------------
bool Game::FindAutoTargetEnemy(Vector2& outPos) const
{
    float bestDist = AUTO_TARGET_RANGE;
    bool found = false;

    auto consider = [&](const auto& enemy, bool enabled)
    {
        if (!enabled || enemy.IsDestroyed())
        {
            return;
        }
        const float d = enemy.DistanceTo(m_player.m_position);
        if (d < bestDist)
        {
            bestDist = d;
            outPos = enemy.position;
            found = true;
        }
    };

    consider(m_testEnemy,      m_enemy1Enabled);
    consider(m_frigate,        m_frigateEnabled);
    consider(m_torpedoShip,    m_torpedoEnabled);
    consider(m_testEnemy2,     m_enemy2Enabled);
    consider(m_enemy2Frigate,  m_enemy2FrigateEnabled);
    consider(m_enemy2Fighter,  m_enemy2FighterEnabled);
    if (BomberActive())
    {
        consider(m_bomber, true);
    }

    return found;
}

void Game::SpawnPlayerBullet()
{
    // No weapon selected -> no projectile (startup/respawn standalone hull).
    if (m_player.m_weapon == Player::WeaponType::None)
    {
        return;
    }

    // Weapons always fire along the ship's facing direction (nose forward).
    // Each bullet spawns at its own muzzle port so multi-barrel weapons
    // (Rocket burst, Zapper twin prongs) emerge from the right barrels.
    const Vector2 facing = { std::cos(m_player.m_rotation), std::sin(m_player.m_rotation) };
    const Vector2 shipVelocity = m_player.m_velocity;

    // Close-range auto-target: evaluated ONCE per shot. If a valid enemy
    // sits inside AUTO_TARGET_RANGE, every barrel of this volley aims from
    // its own muzzle straight at it; otherwise shots keep the ship's
    // facing exactly as before. No homing — the projectile flies a fixed
    // line and can never keep tracking a target that dies mid-flight.
    Vector2 targetPos;
    // Orbit Splash bypasses auto-target: the spiral pattern only exists if
    // every volley flies along the ship's spinning facing — homing would
    // collapse it into ordinary aimed shots.
    const bool orbitMode = (m_orbitSplashTimer > 0.0f);
    const bool hasTarget = !orbitMode && FindAutoTargetEnemy(targetPos);
    // Orbit Splash projectiles fly much faster than normal shots so the
    // spiral arms expand quickly and read as dense energy streams.
    const float projSpeed = BULLET_SPEED *
        (orbitMode ? ORBIT_SPLASH_BULLET_SPEED_MULT : 1.0f);

    auto shotVelocity = [&](Vector2 muzzle) -> Vector2
    {
        Vector2 dir = facing;
        if (hasTarget)
        {
            const float dx = targetPos.x - muzzle.x;
            const float dy = targetPos.y - muzzle.y;
            const float len = std::hypot(dx, dy);
            if (len > 0.0001f)
            {
                dir = { dx / len, dy / len };
            }
        }
        return { dir.x * projSpeed + shipVelocity.x,
                 dir.y * projSpeed + shipVelocity.y };
    };

    // Projectile sprite follows the selected weapon (Player owns the textures)
    const int weaponIndex = static_cast<int>(m_player.m_weapon);
    const Texture2D* projSprite = &m_player.m_projectileTextures[weaponIndex];
    const int projFrames = projSprite->width / static_cast<int>(BULLET_CELL);
    // Damage Booster: while active, every weapon's per-projectile damage
    // is multiplied — covers ALL weapons incl. Rocket (same bulletDamage
    // feeds every barrel of every volley).
    const float bulletDamage = PLAYER_WEAPON_DAMAGE[weaponIndex] *
        (m_damageBoostTimer > 0.0f ? W4_DAMAGE_BOOST_MULT : 1.0f);

    Vector2 muzzles[6];
    const int muzzleCount = m_player.MuzzleWorldPositions(muzzles, 6);

    if (m_player.m_weapon == Player::WeaponType::Rocket)
    {
        // Paired bursts: m_shotBarrel selects the port pair; the left and
        // right rockets of the pair fire simultaneously from their own
        // muzzles. Ports are ordered [L1,R1, L2,R2, L3,R3]. Each rocket
        // carries the weapon's per-projectile damage independently.
        const int pair = std::min(m_player.m_shotBarrel, 2);
        m_bullets.emplace_back(muzzles[pair * 2],     shotVelocity(muzzles[pair * 2]),     projSprite, projFrames, bulletDamage, orbitMode);
        m_bullets.emplace_back(muzzles[pair * 2 + 1], shotVelocity(muzzles[pair * 2 + 1]), projSprite, projFrames, bulletDamage, orbitMode);
    }
    else
    {
        // Zapper fires both prongs in the same event; single-port weapons
        // fire one bullet from their center muzzle.
        for (int i = 0; i < muzzleCount; ++i)
        {
            m_bullets.emplace_back(muzzles[i], shotVelocity(muzzles[i]), projSprite, projFrames, bulletDamage, orbitMode);
        }
    }

    // Per-weapon camera kick: only the heavy gun and rockets register —
    // Zapper and AutoCannon produce no shake. AddCameraShake clamps overlaps.
    // Orbit Splash suppresses it: ~80 volleys/second would pin the shake
    // at maximum for the whole ability.
    if (!orbitMode)
    {
        switch (m_player.m_weapon)
        {
        case Player::WeaponType::BigSpaceGun: AddCameraShake(SHAKE_BIG_GUN); break;
        case Player::WeaponType::Rocket:      AddCameraShake(SHAKE_ROCKET);  break;
        default: break; // Zapper + AutoCannon: no shake
        }
    }
}

void Game::UpdateBullets(float dt)
{
    for (Bullet& bullet : m_bullets)
    {
        bullet.Update(dt);
    }

    // Remove expired bullets without invalidating iteration
    m_bullets.erase(std::remove_if(m_bullets.begin(), m_bullets.end(),
        [](const Bullet& bullet) { return bullet.IsExpired(); }),
        m_bullets.end());
}

// ----------------------------------------------------------------------------
// Healing Stones
// ----------------------------------------------------------------------------

void Game::TrySpawnHealingStone()
{
    // Spawn rules scale with current player health (Game is a Player friend)
    const float health = m_player.m_health;

    if (health > 50.0f)
    {
        // Above 50%: no spawning. Re-check soon so spawning resumes
        // promptly when health drops to 50% or below.
        m_stoneSpawnTimer = HEALING_STONE_SPAWN_RECHECK_INTERVAL;
        return;
    }

    float interval = HEALING_STONE_SPAWN_INTERVAL_MID; // 31%-50%
    if (health <= 30.0f)
    {
        interval = HEALING_STONE_SPAWN_INTERVAL_LOW;
    }
    m_stoneSpawnTimer = interval;

    Vector2 spawnPos;
    if (TryFindStoneSpawnPos(spawnPos))
    {
        m_healingStones.emplace_back(spawnPos);
    }
    // If no valid spot was found, this spawn attempt is safely skipped
}

bool Game::TryFindStoneSpawnPos(Vector2& outPos) const
{
    // Infinite world: spawn anywhere inside the camera's visible rect —
    // no world-bounds intersection needed.
    const float halfViewW = (m_screenWidth * 0.5f) / m_camera.zoom;
    const float halfViewH = (m_screenHeight * 0.5f) / m_camera.zoom;

    const float minX = m_camera.target.x - halfViewW;
    const float maxX = m_camera.target.x + halfViewW;
    const float minY = m_camera.target.y - halfViewH;
    const float maxY = m_camera.target.y + halfViewH;

    if (maxX <= minX || maxY <= minY)
    {
        return false;
    }

    const float minDistSq = HEALING_STONE_MIN_PLAYER_DISTANCE * HEALING_STONE_MIN_PLAYER_DISTANCE;

    // Limited attempts: give up rather than risk an infinite loop
    for (int attempt = 0; attempt < HEALING_STONE_MAX_SPAWN_ATTEMPTS; ++attempt)
    {
        const float rx = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
        const float ry = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;

        const float x = minX + rx * (maxX - minX);
        const float y = minY + ry * (maxY - minY);

        const float dx = x - m_player.m_position.x;
        const float dy = y - m_player.m_position.y;
        if (dx * dx + dy * dy >= minDistSq)
        {
            // Keep stones off galaxy centers — every galaxy is a portal.
            float gx, gy;
            if (GalaxyField::GalaxyCenterNear(x, y, GALAXY_ENTITY_CLEAR, gx, gy))
            {
                continue;
            }
            outPos = { x, y };
            return true;
        }
    }

    return false;
}

// ----------------------------------------------------------------------------
// Wave-5 Completion Rewards (Final Round only)
// ----------------------------------------------------------------------------
// UpdateBossRewards owns both redeem rewards' lifecycles: the Magnet
// Stone's 20s spawn cycle / 6s lifetime / 10s attraction effect, and the
// Teleport Galaxy's one-shot spawn at boss <=25% HP plus collection.
// Everything is gated on the Final Round live stages and the session
// unlocks granted at genuine Wave-5 completion — Waves 1-5 never reach
// this code.
// ----------------------------------------------------------------------------
void Game::UpdateBossRewards(float dt)
{
    // Attraction timer always ticks — it can only be armed during the
    // Final Round anyway, and expiry mid-fight simply ends the pull.
    if (m_magnetTimer > 0.0f)
    {
        m_magnetTimer -= dt;
        if (m_magnetTimer < 0.0f) m_magnetTimer = 0.0f;
    }

    const bool rewardsLive =
        (m_finalRoundStage == FinalRoundStage::Intro ||
         m_finalRoundStage == FinalRoundStage::Active) &&
        !m_player.m_isDead;

    // --- Magnet Stone: fixed 20s spawn cycle, at most one in the arena,
    // 6s lifetime, collected on touch -> 10s attraction effect. ---
    if (rewardsLive &&
        m_unlocks.IsUnlocked(SessionReward::MagnetStone))
    {
        m_magnetStoneSpawnTimer -= dt;
        if (m_magnetStoneSpawnTimer <= 0.0f)
        {
            // The cycle restarts on schedule whether or not the previous
            // stone was collected — collection can never delay a spawn.
            m_magnetStoneSpawnTimer = MAGNET_STONE_SPAWN_INTERVAL;
            if (m_magnetStones.empty())
            {
                Vector2 pos;
                if (TryFindStoneSpawnPos(pos))
                {
                    m_magnetStones.emplace_back(pos);
                }
            }
        }

        for (auto it = m_magnetStones.begin(); it != m_magnetStones.end(); )
        {
            it->Update(dt);
            if (it->IsExpired())
            {
                it = m_magnetStones.erase(it);
                continue;
            }
            if (it->Overlaps(m_player.m_position, SHIP_COLLISION_RADIUS))
            {
                // Same pickup package as a Healing Stone: identical
                // collection sound + collect effect, then consumed —
                // a single collection can never re-trigger.
                m_magnetTimer = MAGNET_EFFECT_DURATION;
                m_player.PlayHealingStoneSounds();
                SpawnStoneCollectEffect(it->position);
                it = m_magnetStones.erase(it);
                continue;
            }
            ++it;
        }
    }

    // --- Teleport Galaxy: appears once when the boss falls to <=25%
    // HP. Single-use — collection consumes it permanently. ---
    if (rewardsLive &&
        m_unlocks.IsUnlocked(SessionReward::TeleportGalaxy) &&
        !m_bossGalaxySpawned && m_boss.IsAlive() &&
        m_boss.HealthFraction() <= GALAXY_HP_THRESHOLD)
    {
        m_bossGalaxySpawned = true;
        Vector2 pos;
        if (TryFindGalaxySpawnPos(pos))
        {
            m_bossGalaxies.emplace_back(pos);
        }
        // No valid spot: the one-shot is still spent — same consume-once
        // semantics as every other reward trigger.
    }

    for (auto it = m_bossGalaxies.begin(); it != m_bossGalaxies.end(); )
    {
        it->Update(dt);
        if (it->Overlaps(m_player.m_position, SHIP_COLLISION_RADIUS))
        {
            CollectTeleportGalaxy();
            it = m_bossGalaxies.erase(it);
            continue;
        }
        ++it;
    }
}

// ----------------------------------------------------------------------------
// ApplyMagnetPull — repositions one collectible stone toward the player.
// Accelerating reel-in (Subway-Surfers style visible flight); inside the
// snap distance the stone lands exactly on the ship so the caller's
// normal Overlaps check collects it the same frame — no tunneling, no
// double collection, and each stone still redeems through its own
// existing collection path (heal/charge/boost + sound + FX).
// ----------------------------------------------------------------------------
void Game::ApplyMagnetPull(Vector2& stonePos, float dt) const
{
    const float dx = m_player.m_position.x - stonePos.x;
    const float dy = m_player.m_position.y - stonePos.y;
    const float dist = std::sqrt(dx * dx + dy * dy);
    if (dist <= MAGNET_PULL_SNAP_DIST)
    {
        stonePos = m_player.m_position;
        return;
    }
    const float speed = std::min(dist * 8.0f, MAGNET_PULL_MAX_SPEED);
    const float step = speed * dt;
    const float s = (step >= dist) ? 1.0f : step / dist;
    stonePos.x += dx * s;
    stonePos.y += dy * s;
}

// ----------------------------------------------------------------------------
// TryFindGalaxySpawnPos — safe in-view spawn for the Teleport Galaxy.
// Same sampling rules as the stone spawner (visible rect, minimum player
// distance, galaxy-center keep-out) plus two boss-fight keep-outs: clear
// of the protected zone and of every live combatant.
// ----------------------------------------------------------------------------
bool Game::TryFindGalaxySpawnPos(Vector2& outPos) const
{
    const float halfViewW = (m_screenWidth * 0.5f) / m_camera.zoom;
    const float halfViewH = (m_screenHeight * 0.5f) / m_camera.zoom;

    const float minX = m_camera.target.x - halfViewW;
    const float maxX = m_camera.target.x + halfViewW;
    const float minY = m_camera.target.y - halfViewH;
    const float maxY = m_camera.target.y + halfViewH;
    if (maxX <= minX || maxY <= minY)
    {
        return false;
    }

    const float minPlayerSq = GALAXY_SPAWN_MIN_PLAYER * GALAXY_SPAWN_MIN_PLAYER;
    const float bossClearSq = GALAXY_BOSS_SPAWN_CLEAR * GALAXY_BOSS_SPAWN_CLEAR;
    const float enemyClearSq = 260.0f * 260.0f;

    // Live combatant positions the galaxy must not sit on.
    std::vector<Vector2> hostiles;
    for (const W3EnemySlot& s : m_bossRoster)
    {
        if (s.state != 1) continue;
        if (s.t1 && !s.t1->IsDestroyed())      hostiles.push_back(s.t1->position);
        else if (s.t2 && !s.t2->IsDestroyed()) hostiles.push_back(s.t2->position);
    }
    if (!m_bomber.IsDestroyed()) hostiles.push_back(m_bomber.position);

    for (int attempt = 0; attempt < 60; ++attempt)
    {
        const float rx = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
        const float ry = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
        const float x = minX + rx * (maxX - minX);
        const float y = minY + ry * (maxY - minY);

        const float pdx = x - m_player.m_position.x;
        const float pdy = y - m_player.m_position.y;
        if (pdx * pdx + pdy * pdy < minPlayerSq) continue;

        const float bdx = x - m_boss.m_position.x;
        const float bdy = y - m_boss.m_position.y;
        if (bdx * bdx + bdy * bdy < bossClearSq) continue;

        bool blocked = false;
        for (const Vector2& h : hostiles)
        {
            const float hx = x - h.x, hy = y - h.y;
            if (hx * hx + hy * hy < enemyClearSq) { blocked = true; break; }
        }
        if (blocked) continue;

        float gx, gy;
        if (GalaxyField::GalaxyCenterNear(x, y, GALAXY_ENTITY_CLEAR, gx, gy))
        {
            continue;
        }

        outPos = { x, y };
        return true;
    }
    return false;
}

// ----------------------------------------------------------------------------
// TryFindGalaxyTeleportDestination — resolves the far-side teleport.
// The intended target is the player's position reflected through the
// boss's center (point symmetry -> opposite side). The exact reflection
// is tried first; failing that, jittered candidates on expanding rings
// preserve the same side while dodging hazards. Returns false only when
// nothing safe exists — the caller then cancels safely (player stays).
// ----------------------------------------------------------------------------
bool Game::TryFindGalaxyTeleportDestination(Vector2& outPos) const
{
    const Vector2& bossPos = m_boss.m_position;
    const Vector2 base = {
        bossPos.x + (bossPos.x - m_player.m_position.x),
        bossPos.y + (bossPos.y - m_player.m_position.y) };

    const float zoneClear = Boss::BOSS_ZONE_RADIUS +
                            SHIP_COLLISION_RADIUS + GALAXY_TELEPORT_ZONE_CLEAR;
    const float zoneClearSq = zoneClear * zoneClear;

    auto valid = [&](const Vector2& pos) -> bool
    {
        // Never land inside the boss's protected zone.
        const float bdx = pos.x - bossPos.x;
        const float bdy = pos.y - bossPos.y;
        if (bdx * bdx + bdy * bdy < zoneClearSq) return false;

        // Galaxy centers are portals — landing on one re-triggers travel.
        float gx, gy;
        if (GalaxyField::GalaxyCenterNear(pos.x, pos.y,
                                          GALAXY_DEST_CLEAR, gx, gy))
        {
            return false;
        }

        // Asteroids (field rocks AND meteors).
        for (const Asteroid& a : m_asteroids)
        {
            if (a.IsDestroyed()) continue;
            const float reach = a.collisionRadius + SHIP_COLLISION_RADIUS +
                                TRANSPORT_CLEARANCE;
            const float adx = pos.x - a.position.x;
            const float ady = pos.y - a.position.y;
            if (adx * adx + ady * ady < reach * reach) return false;
        }

        // Live boss-fight enemies: roster members + the Type 3 bomber.
        const float enemyClearSq = TRANSPORT_CLEARANCE * TRANSPORT_CLEARANCE;
        auto nearSlot = [&](const W3EnemySlot& s) -> bool
        {
            if (s.state != 1) return false;
            Vector2 p{ 0.0f, 0.0f };
            bool live = false;
            if (s.t1 && !s.t1->IsDestroyed())      { p = s.t1->position; live = true; }
            else if (s.t2 && !s.t2->IsDestroyed()) { p = s.t2->position; live = true; }
            if (!live) return false;
            const float edx = pos.x - p.x;
            const float edy = pos.y - p.y;
            return edx * edx + edy * edy < enemyClearSq;
        };
        for (const W3EnemySlot& s : m_bossRoster)
        {
            if (nearSlot(s)) return false;
        }
        if (!m_bomber.IsDestroyed())
        {
            const float edx = pos.x - m_bomber.position.x;
            const float edy = pos.y - m_bomber.position.y;
            if (edx * edx + edy * edy < enemyClearSq) return false;
        }

        // World bounds sanity clamp (infinite world — effectively a no-op).
        if (std::fabs(pos.x) > WORLD_EXTENT - 100.0f ||
            std::fabs(pos.y) > WORLD_EXTENT - 100.0f)
        {
            return false;
        }
        return true;
    };

    // Exact reflection first — the pure opposite-side landing.
    if (valid(base))
    {
        outPos = base;
        return true;
    }

    // Expanding jitter rings around the reflection point.
    for (int i = 0; i < GALAXY_TELEPORT_MAX_ATTEMPTS; ++i)
    {
        const float t = static_cast<float>(i) /
                        static_cast<float>(GALAXY_TELEPORT_MAX_ATTEMPTS - 1);
        const float radius = 60.0f +
            (GALAXY_TELEPORT_JITTER_MAX - 60.0f) * t;
        const float angle = static_cast<float>(GetRandomValue(0, 628)) / 100.0f;
        const Vector2 pos = {
            base.x + std::cos(angle) * radius,
            base.y + std::sin(angle) * radius };
        if (valid(pos))
        {
            outPos = pos;
            return true;
        }
    }
    return false;
}

// ----------------------------------------------------------------------------
// CollectTeleportGalaxy — consumes the pickup and relocates the player to
// the boss's far side. Reuses the exact black-hole portal relocation
// package: position + camera snap, respawn materialization FX + sting,
// engine restart, and the cosmic gathering layer — every gameplay state
// (health, weapons, abilities, energy) is preserved.
// ----------------------------------------------------------------------------
void Game::CollectTeleportGalaxy()
{
    Vector2 destination;
    if (!TryFindGalaxyTeleportDestination(destination))
    {
        return; // safe cancel — the galaxy is still consumed
    }

    m_player.m_position = destination;
    m_camera.target     = destination;
    m_player.ArmRespawnFX();
    m_player.PlayRespawnSound();
    m_player.StopEngineSound();
    m_player.StartEngineSound();

    // 1s full-screen white flash over the transition — same ease-out
    // envelope as the black-hole flash, drawn above world + HUD.
    m_galaxyFlashTimer = GALAXY_FLASH_DURATION;

    // Arm the cosmic gathering layer on top of the materialization.
    m_cosmicGatherTimer = COSMIC_GATHER_DURATION;
    m_cosmicMotes.clear();
}

void Game::UpdateHealingStones(float dt)
{
    // While the player is dead the whole system freezes: no spawning,
    // no lifetime countdown, no collection. Stones keep their positions
    // and resume normally after respawn.
    if (m_player.m_isDead)
    {
        return;
    }

    // Spawn countdown; interval is re-evaluated from health at each spawn
    m_stoneSpawnTimer -= dt;
    if (m_stoneSpawnTimer <= 0.0f)
    {
        TrySpawnHealingStone();
    }

    // Age stones, handle collection, and remove expired/collected safely
    for (auto it = m_healingStones.begin(); it != m_healingStones.end(); )
    {
        it->Update(dt);

        // Magnet Stone effect (Final Round): while active, every
        // collectible stone is reeled toward the player regardless of
        // distance — it keeps animating but cannot expire mid-flight,
        // and the normal Overlaps check below redeems it on arrival.
        if (m_magnetTimer > 0.0f)
        {
            ApplyMagnetPull(it->position, dt);
        }
        else if (it->IsExpired())
        {
            it = m_healingStones.erase(it);
            continue;
        }

        // Collection: stone radius + ship collision radius overlap
        if (it->Overlaps(m_player.m_position, SHIP_COLLISION_RADIUS))
        {
            // Restore exactly 1% instantly (Heal clamps at max),
            // then arm the stone shield bubble with an empty heal pool —
            // the shield's 10s asteroid protection and visuals are unchanged,
            // but no trickle heal is added on top of the instant restore.
            // (The gradual pool delivery made stones useless at critical
            // health: +0.1%/s could never outpace the meteor rain.)
            // Final Round: each stone restores 5 HP instead of 1 — the
            // boss fight is the longest sustained battle, so pickups are
            // the main recovery tool. Scoped to the live boss stages;
            // Waves 1-5 keep HEALING_AMOUNT. Heal() still clamps at max,
            // so overheal is discarded and a single collection can never
            // stack or double-apply (the stone is erased on pickup).
            m_player.Heal(
                (m_finalRoundStage == FinalRoundStage::Intro ||
                 m_finalRoundStage == FinalRoundStage::Active)
                    ? BOSS_HEALING_AMOUNT : HEALING_AMOUNT);
            m_player.ActivateStoneShield(0.0f);
            m_player.PlayHealingStoneSounds();
            SpawnStoneCollectEffect(it->position);
            it = m_healingStones.erase(it);
            continue;
        }

        ++it;
    }
}

void Game::Draw()
{
    BeginDrawing();

    // Main Menu is a real state: draw ONLY the menu and skip the entire
    // gameplay scene/HUD pipeline so nothing behind it can show through.
    if (m_mainMenuOpen)
    {
        m_mainMenu.Draw();
        EndDrawing();
        return;
    }

    // Permanent scene post-process: the ENTIRE gameplay scene — gradient
    // backdrop included — always renders into an offscreen texture that
    // is then blitted through the scene shader. The shader applies the
    // permanent cinematic vignette every frame plus the Time Slow
    // grayscale/zoom while the ability is active. Both effect factors
    // are smoothed values folded into this pass only — gameplay logic
    // (which reads m_camera.zoom during Update) and the HUD below are
    // completely unaffected.
    const bool timeSlowFx = (m_timeSlowTimer > 0.0f);
    const float frameDt = GetFrameTime();
    const float fxLerp = frameDt * 8.0f;
    const float fxK = (fxLerp < 1.0f ? fxLerp : 1.0f);
    m_timeSlowZoom += ((timeSlowFx ? W5_TIMESLOW_ZOOM : 1.0f) - m_timeSlowZoom) * fxK;
    m_timeSlowGray += ((timeSlowFx ? 1.0f : 0.0f) - m_timeSlowGray) * fxK;

    EnsureTimeSlowResources();
    BeginTextureMode(m_timeSlowTarget);

    // Blue space gradient backdrop (screen space, covers entire window)
    DrawRectangleGradientV(0, 0, m_screenWidth, m_screenHeight,
        Color{ 10, 25, 70, 255 },   // deep space blue at top
        Color{ 25, 70, 140, 255 }); // brighter horizon blue at bottom

    // --------------------------------------------------------------------
    // 1. World Space (Inside Camera2D Transformation)
    // --------------------------------------------------------------------
    Camera2D worldCamera = m_camera;
    worldCamera.zoom *= m_timeSlowZoom;
    BeginMode2D(worldCamera);

    // Hybrid infinite backdrop: tiled atmosphere + star layer with parallax,
    // then fixed nebula/planet decor — all behind gameplay.
    m_background.Draw(m_camera);

    // Starfield — infinite world: tiny dots generated deterministically
    // per 1024wu chunk around the camera (ChunkRand), so revisiting an
    // area shows the identical stars with zero storage.
    {
        const float halfViewW = m_camera.offset.x / m_camera.zoom;
        const float halfViewH = m_camera.offset.y / m_camera.zoom;
        const float cx = m_camera.target.x;
        const float cy = m_camera.target.y;
        const float reach = (halfViewW > halfViewH ? halfViewW : halfViewH)
                            + STAR_CHUNK_MARGIN;

        const int sx0 = static_cast<int>(std::floor((cx - reach) / STAR_CHUNK_SIZE));
        const int sx1 = static_cast<int>(std::floor((cx + reach) / STAR_CHUNK_SIZE));
        const int sy0 = static_cast<int>(std::floor((cy - reach) / STAR_CHUNK_SIZE));
        const int sy1 = static_cast<int>(std::floor((cy + reach) / STAR_CHUNK_SIZE));

        for (int gx = sx0; gx <= sx1; ++gx)
        {
            for (int gy = sy0; gy <= sy1; ++gy)
            {
                uint64_t rng = ChunkRand::Hash(gx, gy, STAR_CHUNK_SALT);
                // ~19-20 stars per chunk on average — restores the density
                // of the old 8000-star field (1 per ~54k wu^2) that the
                // infinite conversion initially made ~3.5x too sparse.
                const int count = 14 + ChunkRand::Range(rng, 12);
                for (int i = 0; i < count; ++i)
                {
                    const Vector2 pos = {
                        static_cast<float>(gx) * STAR_CHUNK_SIZE +
                            ChunkRand::Unit(rng) * STAR_CHUNK_SIZE,
                        static_cast<float>(gy) * STAR_CHUNK_SIZE +
                            ChunkRand::Unit(rng) * STAR_CHUNK_SIZE
                    };
                    const float radius = 0.5f + ChunkRand::Unit(rng) * 2.0f;
                    const unsigned char alpha = static_cast<unsigned char>(
                        80.0f + ChunkRand::Unit(rng) * 127.0f);
                    DrawCircleV(pos, radius, Color{ 190, 215, 255, alpha });
                }
            }
        }
    }

    // (Aiming reticle is drawn in screen space during the HUD pass —
    // see DrawReticle — so it stays glued to the cursor at any zoom.)

    // Meteor flame trails render behind the rocks themselves
    DrawMeteorFlames();

    // Asteroids: world-wide field, frustum-culled so only rocks inside
    // (or near) the view are submitted to the GPU each frame.
    {
        const float halfViewW = m_camera.offset.x / m_camera.zoom + 120.0f;
        const float halfViewH = m_camera.offset.y / m_camera.zoom + 120.0f;
        const float aMinX = m_camera.target.x - halfViewW;
        const float aMaxX = m_camera.target.x + halfViewW;
        const float aMinY = m_camera.target.y - halfViewH;
        const float aMaxY = m_camera.target.y + halfViewH;
        for (const Asteroid& asteroid : m_asteroids)
        {
            if (asteroid.position.x < aMinX || asteroid.position.x > aMaxX ||
                asteroid.position.y < aMinY || asteroid.position.y > aMaxY)
            {
                continue;
            }
            asteroid.Draw();
        }
    }

    // Asteroid debris + blast shockwaves + animated explosions
    DrawAsteroidDebris();
    DrawAsteroidBlasts();
    DrawAsteroidExplosions();
    DrawEnemyExplosions();

    // Healing glow behind the ship (GameFX.cpp)
    DrawHealGlow();

    // Spaceship (includes respawn materialization FX via Player::Draw)
    m_player.Draw();

    // Cosmic energy motes gathering into the ship (black-hole teleport)
    DrawCosmicGather();

    // Player projectiles
    for (const Bullet& bullet : m_bullets)
    {
        bullet.Draw();
    }

    // Healing stones
    for (const HealingStone& stone : m_healingStones)
    {
        stone.Draw();
    }

    // Wave-4 stones (Damage Booster + Energy pickups)
    for (const Wave4Stone& stone : m_w4Stones)
    {
        stone.Draw();
    }

    // Wave-5 completion rewards: the Teleport Galaxy renders through the
    // background's own galaxy sprite (identical to procedural galaxies)
    // with a slow pickup pulse; the Magnet Stone draws its keyed sprite.
    for (const TeleportGalaxy& galaxy : m_bossGalaxies)
    {
        const float pulse = 1.0f + 0.06f *
            std::sin(galaxy.animTimer * 2.2f);
        m_background.DrawGalaxySprite(galaxy.position,
                                      TELEPORT_GALAXY_SIZE * pulse);
    }
    for (const MagnetStone& stone : m_magnetStones)
    {
        stone.Draw();
    }

    // Damage Booster aura: restrained BLUE ring + soft glow around the
    // ship while the x2 boost is active. Removed the instant the timer
    // ends or the player dies (timer is force-cleared on death).
    if (m_damageBoostTimer > 0.0f && !m_player.m_isDead)
    {
        const float pulse = static_cast<float>(
            4.0 + 2.0 * std::sin(GetTime() * 6.0));
        DrawCircleV(m_player.m_position,
                    SHIP_COLLISION_RADIUS + 10.0f + pulse * 0.5f,
                    Color{ 60, 160, 255, 28 });
        DrawCircleLinesV(m_player.m_position,
                         SHIP_COLLISION_RADIUS + 8.0f + pulse * 0.5f,
                         Color{ 90, 190, 255, 255 });
    }

    // Energy Wave cast ring: expands from the activation point and fades.
    if (m_energyWaveFxTimer > 0.0f)
    {
        const float progress = 1.0f -
            (m_energyWaveFxTimer / W4_ENERGY_WAVE_FX_TIME);
        const float radius = W4_ENERGY_WAVE_RADIUS * progress;
        const unsigned char alpha = static_cast<unsigned char>(
            220.0f * (1.0f - progress));
        DrawRing(m_energyWaveOrigin,
                 radius - 14.0f, radius + 14.0f, 0.0f, 360.0f, 48,
                 Color{ 90, 200, 255, alpha });
        DrawRing(m_energyWaveOrigin,
                 radius - 4.0f, radius + 4.0f, 0.0f, 360.0f, 64,
                 Color{ 200, 240, 255, alpha });
    }

    // Energy Wave hold-Q charging ring: grows smoothly around the ship
    // (visual only — same blue palette as the cast ring, no damage yet).
    if (m_energyWaveCharging)
    {
        const float r = m_energyWaveChargeRadius;
        DrawRing(m_player.m_position, r - 3.0f, r + 3.0f,
                 0.0f, 360.0f, 48, Color{ 90, 200, 255, 220 });
        DrawRing(m_player.m_position, r - 1.0f, r + 1.0f,
                 0.0f, 360.0f, 64, Color{ 200, 240, 255, 160 });
    }

    // Collection FX: gold bursts + homing motes (GameFX.cpp)
    DrawCollectEffects();

    // Shield impacts: brief bright flash, then an expanding ripple that
    DrawShieldImpacts();

    // Test enemy (world space — moves correctly with the camera)
    if (m_enemy1Enabled && !m_testEnemy.IsDestroyed())
    {
        m_testEnemy.Draw();
    }

    // Type 1 forms: Frigate + Torpedo Ship
    if (m_frigateEnabled && !m_frigate.IsDestroyed())
    {
        m_frigate.Draw();
    }
    if (m_torpedoEnabled && !m_torpedoShip.IsDestroyed())
    {
        m_torpedoShip.Draw();
    }

    // Front interceptor (orange placeholder)
    if (m_enemy2Enabled && !m_testEnemy2.IsDestroyed())
    {
        m_testEnemy2.Draw();
    }

    // Type 2 forms: Frigate + Fighter
    if (m_enemy2FrigateEnabled && !m_enemy2Frigate.IsDestroyed())
    {
        m_enemy2Frigate.Draw();
    }
    if (m_enemy2FighterEnabled && !m_enemy2Fighter.IsDestroyed())
    {
        m_enemy2Fighter.Draw();
    }

    // Bomber (Nautolan hull) — hidden outside its active stages so earlier
    // wave phases show exactly their own enemies.
    if (BomberActive() && !m_bomber.IsDestroyed())
    {
        m_bomber.Draw();
    }

    // Wave 3: roster enemies + targeted bomber.
    if (m_wave3Stage == Wave3Stage::Active)
    {
        for (const W3EnemySlot& s : m_w3Roster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())      s.t1->Draw();
            else if (s.t2 && !s.t2->IsDestroyed()) s.t2->Draw();
        }
        if (!m_bomber2.IsDestroyed())
        {
            m_bomber2.Draw();
        }
    }

    // Wave 4: roster enemies + the second tactical bomber (m_bomber
    // draws via the generic BomberActive block above).
    if (m_wave4Stage == Wave4Stage::Active)
    {
        for (const W3EnemySlot& s : m_w4Roster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())      s.t1->Draw();
            else if (s.t2 && !s.t2->IsDestroyed()) s.t2->Draw();
        }
        if (!m_bomber2.IsDestroyed())
        {
            m_bomber2.Draw();
        }
    }

    // Wave 5: roster enemies (m_bomber draws via the generic
    // BomberActive block above).
    if (m_wave5Stage == Wave5Stage::Active)
    {
        for (const W3EnemySlot& s : m_w5Roster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())      s.t1->Draw();
            else if (s.t2 && !s.t2->IsDestroyed()) s.t2->Draw();
        }
    }

    // Final Round: boss mini-wave roster (m_bomber draws via the
    // generic BomberActive block above).
    if (m_finalRoundStage == FinalRoundStage::Intro ||
        m_finalRoundStage == FinalRoundStage::Active)
    {
        for (const W3EnemySlot& s : m_bossRoster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())      s.t1->Draw();
            else if (s.t2 && !s.t2->IsDestroyed()) s.t2->Draw();
        }
    }

    // Final Round boss: hull, animated shield bubble (only while the
    // shield is actually absorbing), and the slow death strip during
    // the Defeat stage. Drawn after the wave-5 roster so it sits on
    // top of any residual enemies, before ordnance and the player FX.
    if (m_finalRoundStage == FinalRoundStage::Intro ||
        m_finalRoundStage == FinalRoundStage::Active ||
        m_finalRoundStage == FinalRoundStage::Defeat)
    {
        if (m_finalRoundStage == FinalRoundStage::Defeat)
        {
            m_boss.DrawDeath();
        }
        else
        {
            m_boss.Draw();
            if (m_boss.ShieldUp())
            {
                m_boss.DrawShield();
            }
        }
    }

    // Enemy projectiles (world space — animated sprites)
    for (const EnemyProjectile& proj : m_enemyProjectiles)
    {
        proj.Draw();
    }

    // Projectile impact bursts (world space — one-shot hit animations)
    for (const ProjectileImpact& impact : m_projImpacts)
    {
        impact.Draw();
    }

    // Bomber bombs (world space — white projectile, then destination FX)
    for (const Bomb& bomb : m_bombs)
    {
        bomb.Draw();
    }

    // Player-hit spark bursts (boss ordnance + protected-zone contact)
    DrawHitSparks();

    EndMode2D();
    EndTextureMode();

    // Blit the captured scene fullscreen through the scene shader:
    // permanent vignette always, Time Slow grayscale via the smoothed
    // factor. Render-texture images are stored upside down, so the
    // source height is negated (standard raylib idiom). Everything
    // below this point — heartbeat, notices, HUD — stays in full
    // color and is never touched by either effect.
    if (m_timeSlowShader.id != 0)
    {
        BeginShaderMode(m_timeSlowShader);
        if (m_timeSlowLocGray >= 0)
        {
            SetShaderValue(m_timeSlowShader, m_timeSlowLocGray,
                           &m_timeSlowGray, SHADER_UNIFORM_FLOAT);
        }
        if (m_timeSlowLocVignette >= 0)
        {
            const float vignette = SCENE_VIGNETTE;
            SetShaderValue(m_timeSlowShader, m_timeSlowLocVignette,
                           &vignette, SHADER_UNIFORM_FLOAT);
        }
    }
    DrawTexturePro(m_timeSlowTarget.texture,
        { 0.0f, 0.0f,
          static_cast<float>(m_timeSlowTarget.texture.width),
          -static_cast<float>(m_timeSlowTarget.texture.height) },
        { 0.0f, 0.0f,
          static_cast<float>(m_screenWidth),
          static_cast<float>(m_screenHeight) },
        { 0.0f, 0.0f }, 0.0f, WHITE);
    if (m_timeSlowShader.id != 0)
    {
        EndShaderMode();
    }

    // Critical-health heartbeat: dims the world briefly each beat.
    // Drawn before the HUD so bars/text stay fully readable.
    m_player.DrawCriticalHealthFX();

    // Wave-5 Bomb Apocalypse warning: pulsing red screen wash during the
    // ~1.5s alarm — restricted to the W5 event's warning phase.
    if (m_wave5Stage == Wave5Stage::Active && m_w5ApocRedTimer > 0.0f)
    {
        const float frac = m_w5ApocRedTimer / W5_APOC_WARNING_TIME;
        const float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(GetTime() * 12.0));
        DrawRectangle(0, 0, m_screenWidth, m_screenHeight,
                      Fade(RED, frac * (0.10f + 0.18f * pulse)));
    }

    // --------------------------------------------------------------------
    // 2. Screen Space (HUD / UI Outside Camera Mode)
    // --------------------------------------------------------------------
    // Storyline intro: the card floats over the living backdrop, so the
    // whole gameplay HUD pass (logo, wave banner, bars, icons, hearts,
    // weapon column, boss bar) stays hidden for its 4 seconds.
    if (m_storylineTimer <= 0.0f)
    {
    // Title logo: full-menus artwork (kit pixel-font fallback inside).
    DrawHudLogo();

    // Wave/final-battle introduction banners: "full waves transition.png"
    // sprites over a darkened frozen scene (pixel-font fallback inside).
    // Wave 1 shows it during its announcement stage, Waves 2-5 during
    // their preparation holds, FINAL BATTLE during the boss Intro's
    // banner hold — each intro runs exactly once.
    DrawWaveIntro();

    // (The old plain-text wave-reward banners — "NEW SHIELD UNLOCKED!",
    // "W5/ACCELERATION UNLOCKED", "DAMAGE AND ENERGY STONES UNLOCKED",
    // "Time Slow & Orbit Splash & Weapon 4 Unlocked!" — were retired:
    // wave rewards are now presented by the RedeemScreen card overlay.)

    // --------------------------------------------------------------------
    // HUD — bottom-right stack (Starship Hull kit)
    //   SCORE readout, then the player health bar, then the compact
    //   acceleration meter directly below (all drawn by Player).
    // --------------------------------------------------------------------
    constexpr Color HUD_TXT = { 255, 215, 80, 255 };

    // SCORE readout: top-centre, above the boss health bar's reserved
    // space below it.
    const char* scoreText = TextFormat("SCORE %06d", m_score);
    DrawPixelText(scoreText,
                  (m_screenWidth - PixelTextWidth(scoreText, 2)) / 2,
                  16, 2, HUD_TXT);

    // Player health bar + acceleration meter — bottom-right column.
    m_player.DrawHealthBar();
    m_player.DrawEnergyBar();

    // Energy Wave segmented charge — bottom-left, only once the
    // Wave-4 session unlock is held (nothing drawn before that).
    DrawEnergyWaveHud();

    // Pause button — extreme top-right corner, with the ability/status
    // icon column directly beneath it.
    DrawPauseIcon();
    DrawHudIconColumn();

    // Blinking alarm icon — critical health / Bomb Apocalypse only.
    DrawAlarmIcon();

    // 3-Life HUD: heart icons — visible in every stage including the
    // Final Boss; a lost heart blinks briefly before staying dark.
    DrawLifeHearts();

    // Weapon selector column under the hearts (left side).
    DrawWeaponColumn();

    // Final Boss health bar: top-centre, only while the Final Round
    // encounter is live (intro, active fight, or death sequence).
    if (m_finalRoundStage == FinalRoundStage::Intro ||
        m_finalRoundStage == FinalRoundStage::Active ||
        m_finalRoundStage == FinalRoundStage::Defeat)
    {
        m_boss.DrawHealthBar(m_screenWidth);
    }
    } // m_storylineTimer <= 0.0f — HUD hidden during the intro card

    // TRY AGAIN life-state sprite: shown only while a respawnable death
    // is in its first RESPAWN_DELAY - RESPAWN_COUNTDOWN seconds — the
    // final countdown seconds below stay pixel-identical to before.
    DrawTryAgain();

    // Auto-respawn countdown: simple placeholder 3-2-1 during the
    // final RESPAWN_COUNTDOWN_SECONDS of the 5s death delay.
    DrawRespawnCountdown();

    // Game Over menu: frozen world + asset-driven tab strip.
    if (m_gameOver)
    {
        m_gameOverMenu.Draw();
    }

    // Victory menu: same overlay contract — drawn whenever the victory
    // block above owns the screen (natural completion or CODE VICTORY).
    if (m_victoryOverride ||
        (m_wave5Stage == Wave5Stage::Complete &&
         m_finalRoundStage == FinalRoundStage::Complete))
    {
        m_victoryMenu.Draw();
    }

    // (The old CONTROLS legend and enemy enable-state readouts were
    // retired with the cockpit HUD — weapon/ability state now lives in
    // the panels above, and key help belongs to the Testing Menu.)

    // Aiming reticle: last HUD element before the GAME OVER overlay so it
    // stays on top of world + HUD but never covers the death message.
    // Suppressed while paused or while the redeem screen owns the pointer
    // — those states show the real OS cursor instead, and two pointers
    // would fight for attention.
    if (!m_player.m_isDead && !m_paused && !m_redeem.IsOpen() &&
        m_storylineTimer <= 0.0f)
    {
        DrawReticle();
    }

    // (No written GAME OVER text during death: the terminal case is
    // covered by DrawGameOver() under m_gameOver, and respawnable
    // deaths show the TRY AGAIN sprite instead.)

    // Galaxy warp overlay: covers world + HUD at peak, drawn last so the
    // transition reads as a full-screen event. Hidden again at t=1.
    DrawTransportWarp();

    // Black-hole contact flash: full-screen, drawn last so it covers
    // world + HUD for exactly its 1s lifetime.
    DrawBlackHoleFlash();

    // Galaxy-collect flash: same full-screen slot, pure white.
    DrawGalaxyFlash();

    // Developer testing menu panel (F10) — drawn over the frozen scene.
    if (m_devMenuOpen)
    {
        DrawDevMenu();
    }

    // Pause Menu overlay — topmost element while m_paused: dimmed frozen
    // scene + centred RESUME/OPTIONS/MAIN MENU (own panels on top).
    if (m_paused)
    {
        m_pauseMenu.Draw();
    }

    // Redeem reward screen — modal overlay while open (cards / info).
    if (m_redeem.IsOpen())
    {
        m_redeem.Draw();
    }

    // Storyline intro card — topmost while armed (fresh-run opening only).
    if (m_storylineTimer > 0.0f && m_storyline.id != 0)
    {
        DrawStoryline();
    }

    // Storyline -> Wave-1 fade: black veil lifting over the running
    // Wave-1 announcement (same ease-out envelope as the other flashes).
    DrawScreenFlash(m_storylineFadeTimer, STORYLINE_FADE_DURATION,
                    Color{ 0, 0, 0, 255 });

    EndDrawing();
}

// ----------------------------------------------------------------------------
// Enemy (Re)spawn Positioning
// ----------------------------------------------------------------------------

// Finds a random spawn position inside the camera view (centered on
// viewCenter) intersected with world bounds. Avoids the player and any
// positions in avoidPos by at least ENEMY_SPAWN_MIN_* distances.
bool Game::TryFindEnemySpawnPos(Vector2 viewCenter, const std::vector<Vector2>& avoidPos,
                                Vector2& outPos, float asteroidClearance) const
{
    // Infinite world: the spawn rect is the camera view itself — no
    // world-edge clamping.
    const float halfViewW = m_camera.offset.x / m_camera.zoom;
    const float halfViewH = m_camera.offset.y / m_camera.zoom;

    const float minX = viewCenter.x - halfViewW;
    const float maxX = viewCenter.x + halfViewW;
    const float minY = viewCenter.y - halfViewH;
    const float maxY = viewCenter.y + halfViewH;

    if (maxX <= minX || maxY <= minY)
    {
        return false;
    }

    const float minPlayerDistSq = ENEMY_SPAWN_MIN_PLAYER_DIST * ENEMY_SPAWN_MIN_PLAYER_DIST;
    const float minEnemyDistSq  = ENEMY_SPAWN_MIN_ENEMY_DIST * ENEMY_SPAWN_MIN_ENEMY_DIST;

    for (int attempt = 0; attempt < ENEMY_SPAWN_MAX_ATTEMPTS; ++attempt)
    {
        const float rx = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
        const float ry = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;

        const float x = minX + rx * (maxX - minX);
        const float y = minY + ry * (maxY - minY);

        const float pdx = x - m_player.m_position.x;
        const float pdy = y - m_player.m_position.y;
        if (pdx * pdx + pdy * pdy < minPlayerDistSq)
        {
            continue;
        }

        bool tooClose = false;
        for (const Vector2& avoid : avoidPos)
        {
            const float adx = x - avoid.x;
            const float ady = y - avoid.y;
            if (adx * adx + ady * ady < minEnemyDistSq)
            {
                tooClose = true;
                break;
            }
        }
        if (tooClose)
        {
            continue;
        }

        // Keep entities off galaxy centers — every galaxy is a portal.
        float gx, gy;
        if (GalaxyField::GalaxyCenterNear(x, y, GALAXY_ENTITY_CLEAR, gx, gy))
        {
            continue;
        }

        // Optional asteroid clearance (Bomber spawn only): a position
        // inside or beside a rock would be an instant mutual-destruction
        // kill. Other enemies pass 0 and are unaffected.
        if (asteroidClearance > 0.0f)
        {
            bool rockOverlap = false;
            for (const Asteroid& a : m_asteroids)
            {
                if (a.IsDestroyed())
                {
                    continue;
                }
                const float reach = a.collisionRadius + asteroidClearance;
                const float adx = x - a.position.x;
                const float ady = y - a.position.y;
                if (adx * adx + ady * ady < reach * reach)
                {
                    rockOverlap = true;
                    break;
                }
            }
            if (rockOverlap)
            {
                continue;
            }
        }

        outPos = { x, y };
        return true;
    }

    return false;
}

void Game::RepositionEnemiesInView()
{
    // Reposition the EXISTING two enemies at independent random positions
    // inside the visible camera area. Uses the player's position as the
    // view center — the camera converges there (at Init they coincide).
    const Vector2 viewCenter = m_player.m_position;
    std::vector<Vector2> used;
    Vector2 pos;

    // Destroyed enemies are NOT revived or repositioned — they stay gone
    if (m_enemy1Enabled && !m_testEnemy.IsDestroyed() &&
        TryFindEnemySpawnPos(viewCenter, used, pos))
    {
        m_testEnemy.ResetTo(pos);
        used.push_back(pos);
    }
    if (m_frigateEnabled && !m_frigate.IsDestroyed() &&
        TryFindEnemySpawnPos(viewCenter, used, pos))
    {
        m_frigate.ResetTo(pos);
        used.push_back(pos);
    }
    if (m_torpedoEnabled && !m_torpedoShip.IsDestroyed() &&
        TryFindEnemySpawnPos(viewCenter, used, pos))
    {
        m_torpedoShip.ResetTo(pos);
        used.push_back(pos);
    }
    if (m_enemy2Enabled && !m_testEnemy2.IsDestroyed() &&
        TryFindEnemySpawnPos(viewCenter, used, pos))
    {
        m_testEnemy2.ResetTo(pos);
        used.push_back(pos);
    }
    if (m_enemy2FrigateEnabled && !m_enemy2Frigate.IsDestroyed() &&
        TryFindEnemySpawnPos(viewCenter, used, pos))
    {
        m_enemy2Frigate.ResetTo(pos);
        used.push_back(pos);
    }
    if (m_enemy2FighterEnabled && !m_enemy2Fighter.IsDestroyed() &&
        TryFindEnemySpawnPos(viewCenter, used, pos))
    {
        m_enemy2Fighter.ResetTo(pos);
        used.push_back(pos);
    }
}

// ----------------------------------------------------------------------------
// Enemy-Player Accidental Contact
// ----------------------------------------------------------------------------
// Contact is a CONSEQUENCE, not a movement objective: the follow-behind AI
// steers around the player's separation boundary, so a touch means the
// avoidance was beaten. On contact the player takes damage once through the
// normal shield-aware damage path (any active shield that blocks the ram
// direction prevents it — including the stone bubble's 360-degree cover)
// and the enemy detonates immediately via the shared explosion strips.
// The !IsDestroyed() guard makes registration single-shot — a destroyed
// enemy can never damage again, and the respawn timer brings a fresh one
// later. A ram death is NOT a player kill: no score or kill credit is
// awarded here — only CheckBulletEnemyHits confirms genuine defeats, so
// wave stages keep waiting for the shooting kill while the victim
// respawns through the normal timers.
// ----------------------------------------------------------------------------
void Game::CheckEnemyPlayerContacts()
{
    // Respawn preparation: contact resolution is fully suspended during the
    // post-respawn hold — no player damage AND no ram-destruction of the
    // enemy, so the 3s window cannot be bypassed by a touching ship.
    if (m_player.m_isDead || m_transportTimer > 0.0f || m_enemiesSuppressed ||
        m_respawnPrepTimer > 0.0f)
    {
        return;
    }

    // Orbit Splash: enemies are immune to player attacks for the ability's
    // duration. Contact still resolves player damage through the normal
    // shield/iframe path, but the touched hull is NOT destroyed and no
    // death FX play — the enemy survives the ram untouched.
    const bool orbitSplash = (m_orbitSplashTimer > 0.0f);

    if (m_enemy1Enabled && !m_testEnemy.IsDestroyed() &&
        m_testEnemy.Touches(m_player.m_position, SHIP_COLLISION_RADIUS))
    {
        const Vector2 ramDir = { m_player.m_position.x - m_testEnemy.position.x,
                                 m_player.m_position.y - m_testEnemy.position.y };
        if (!m_player.ShieldBlocksThreat(ramDir))
        {
            m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
        }
        if (!orbitSplash)
        {
            SpawnEnemyExplosion(m_testEnemy.position, 1, m_testEnemy.m_visualVariant,
                                ENEMY_DRAW_SIZE);
            TriggerAsteroidExplosionSound();
            m_testEnemy.Destroy();
        }
    }

    // Frigate / Torpedo Ship contacts: identical rule — shield-aware
    // damage once, then the hull-matched destruction strip via variant.
    if (m_frigateEnabled && !m_frigate.IsDestroyed() &&
        m_frigate.Touches(m_player.m_position, SHIP_COLLISION_RADIUS))
    {
        const Vector2 ramDir = { m_player.m_position.x - m_frigate.position.x,
                                 m_player.m_position.y - m_frigate.position.y };
        if (!m_player.ShieldBlocksThreat(ramDir))
        {
            m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
        }
        if (!orbitSplash)
        {
            SpawnEnemyExplosion(m_frigate.position, 1, m_frigate.m_visualVariant,
                                ENEMY_DRAW_SIZE);
            TriggerAsteroidExplosionSound();
            m_frigate.Destroy();
        }
    }
    if (m_torpedoEnabled && !m_torpedoShip.IsDestroyed() &&
        m_torpedoShip.Touches(m_player.m_position, SHIP_COLLISION_RADIUS))
    {
        const Vector2 ramDir = { m_player.m_position.x - m_torpedoShip.position.x,
                                 m_player.m_position.y - m_torpedoShip.position.y };
        if (!m_player.ShieldBlocksThreat(ramDir))
        {
            m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
        }
        if (!orbitSplash)
        {
            SpawnEnemyExplosion(m_torpedoShip.position, 1, m_torpedoShip.m_visualVariant,
                                ENEMY_DRAW_SIZE);
            TriggerAsteroidExplosionSound();
            m_torpedoShip.Destroy();
        }
    }

    if (m_enemy2Enabled && !m_testEnemy2.IsDestroyed() &&
        m_testEnemy2.Touches(m_player.m_position, SHIP_COLLISION_RADIUS))
    {
        const Vector2 ramDir = { m_player.m_position.x - m_testEnemy2.position.x,
                                 m_player.m_position.y - m_testEnemy2.position.y };
        if (!m_player.ShieldBlocksThreat(ramDir))
        {
            m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
        }
        if (!orbitSplash)
        {
            SpawnEnemyExplosion(m_testEnemy2.position, 2, m_testEnemy2.m_visualVariant,
                                ENEMY2_DRAW_SIZE);
            TriggerAsteroidExplosionSound();
            m_testEnemy2.Destroy();
        }
    }

    // Type 2 Frigate / Fighter contacts: identical rule — shield-aware
    // damage once, then the hull-matched Nairan destruction strip.
    if (m_enemy2FrigateEnabled && !m_enemy2Frigate.IsDestroyed() &&
        m_enemy2Frigate.Touches(m_player.m_position, SHIP_COLLISION_RADIUS))
    {
        const Vector2 ramDir = { m_player.m_position.x - m_enemy2Frigate.position.x,
                                 m_player.m_position.y - m_enemy2Frigate.position.y };
        if (!m_player.ShieldBlocksThreat(ramDir))
        {
            m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
        }
        if (!orbitSplash)
        {
            SpawnEnemyExplosion(m_enemy2Frigate.position, 2, m_enemy2Frigate.m_visualVariant,
                                ENEMY2_DRAW_SIZE);
            TriggerAsteroidExplosionSound();
            m_enemy2Frigate.Destroy();
        }
    }
    if (m_enemy2FighterEnabled && !m_enemy2Fighter.IsDestroyed() &&
        m_enemy2Fighter.Touches(m_player.m_position, SHIP_COLLISION_RADIUS))
    {
        const Vector2 ramDir = { m_player.m_position.x - m_enemy2Fighter.position.x,
                                 m_player.m_position.y - m_enemy2Fighter.position.y };
        if (!m_player.ShieldBlocksThreat(ramDir))
        {
            m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
        }
        if (!orbitSplash)
        {
            SpawnEnemyExplosion(m_enemy2Fighter.position, 2, m_enemy2Fighter.m_visualVariant,
                                ENEMY2_DRAW_SIZE);
            TriggerAsteroidExplosionSound();
            m_enemy2Fighter.Destroy();
        }
    }

    // Type 3 (Bomber): same contact rule as Types 1/2 — any active shield
    // that blocks the ram direction prevents player damage while the
    // Bomber still detonates. Destroyed bombers are skipped, so the
    // explosion/damage pair can only fire once per enemy. Active from the
    // Fighter stage onward and in the post-wave sandbox (BomberActive()).
    if (BomberActive() &&
        !m_bomber.IsDestroyed() &&
        m_bomber.Touches(m_player.m_position, SHIP_COLLISION_RADIUS))
    {
        const Vector2 ramDir = { m_player.m_position.x - m_bomber.position.x,
                                 m_player.m_position.y - m_bomber.position.y };
        if (!m_player.ShieldBlocksThreat(ramDir))
        {
            m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
        }
        if (!orbitSplash)
        {
            SpawnEnemyExplosion(m_bomber.position, 3, m_bomber.m_visualVariant,
                                ENEMY3_DRAW_SIZE);
            TriggerAsteroidExplosionSound();
            m_bomber.Destroy();
        }
    }

    // Wave 3: roster enemies and the targeted bomber follow the same
    // ram rule — shielded contact prevents damage but still detonates
    // the hull; unshielded contact damages the player once per enemy.
    if (m_wave3Stage == Wave3Stage::Active)
    {
        for (W3EnemySlot& s : m_w3Roster)
        {
            if (s.state != 1) continue;
            bool touch = false;
            Vector2 pos{ 0.0f, 0.0f };
            if (s.t1 && !s.t1->IsDestroyed())
            {
                touch = s.t1->Touches(m_player.m_position, SHIP_COLLISION_RADIUS);
                pos = s.t1->position;
            }
            else if (s.t2 && !s.t2->IsDestroyed())
            {
                touch = s.t2->Touches(m_player.m_position, SHIP_COLLISION_RADIUS);
                pos = s.t2->position;
            }
            if (!touch) continue;
            const Vector2 ramDir = { m_player.m_position.x - pos.x,
                                     m_player.m_position.y - pos.y };
            if (!m_player.ShieldBlocksThreat(ramDir))
            {
                m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
            }
            if (!orbitSplash)
            {
                SpawnEnemyExplosion(pos, s.type, s.form,
                                    s.type == 1 ? ENEMY_DRAW_SIZE : ENEMY2_DRAW_SIZE);
                TriggerAsteroidExplosionSound();
                if (s.t1) s.t1->Destroy(); else s.t2->Destroy();
            }
        }
        if (!m_bomber2.IsDestroyed() &&
            m_bomber2.Touches(m_player.m_position, SHIP_COLLISION_RADIUS))
        {
            const Vector2 ramDir = { m_player.m_position.x - m_bomber2.position.x,
                                     m_player.m_position.y - m_bomber2.position.y };
            if (!m_player.ShieldBlocksThreat(ramDir))
            {
                m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
            }
            if (!orbitSplash)
            {
                SpawnEnemyExplosion(m_bomber2.position, 3,
                                    m_bomber2.m_visualVariant, ENEMY3_DRAW_SIZE);
                TriggerAsteroidExplosionSound();
                m_bomber2.Destroy();
            }
        }
    }

    // Wave 5: roster enemies follow the same ram rule (m_bomber's own
    // ram is covered by the generic BomberActive block above).
    if (m_wave5Stage == Wave5Stage::Active)
    {
        for (W3EnemySlot& s : m_w5Roster)
        {
            if (s.state != 1) continue;
            bool touch = false;
            Vector2 pos{ 0.0f, 0.0f };
            if (s.t1 && !s.t1->IsDestroyed())
            {
                touch = s.t1->Touches(m_player.m_position, SHIP_COLLISION_RADIUS);
                pos = s.t1->position;
            }
            else if (s.t2 && !s.t2->IsDestroyed())
            {
                touch = s.t2->Touches(m_player.m_position, SHIP_COLLISION_RADIUS);
                pos = s.t2->position;
            }
            if (!touch) continue;
            const Vector2 ramDir = { m_player.m_position.x - pos.x,
                                     m_player.m_position.y - pos.y };
            if (!m_player.ShieldBlocksThreat(ramDir))
            {
                m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
            }
            if (!orbitSplash)
            {
                SpawnEnemyExplosion(pos, s.type, s.form,
                                    s.type == 1 ? ENEMY_DRAW_SIZE : ENEMY2_DRAW_SIZE);
                TriggerAsteroidExplosionSound();
                if (s.t1) s.t1->Destroy(); else s.t2->Destroy();
            }
        }
    }

    // Wave 4: roster enemies follow the same ram rule (m_bomber's own ram
    // is already covered by the generic BomberActive block above).
    if (m_wave4Stage == Wave4Stage::Active)
    {
        for (W3EnemySlot& s : m_w4Roster)
        {
            if (s.state != 1) continue;
            bool touch = false;
            Vector2 pos{ 0.0f, 0.0f };
            if (s.t1 && !s.t1->IsDestroyed())
            {
                touch = s.t1->Touches(m_player.m_position, SHIP_COLLISION_RADIUS);
                pos = s.t1->position;
            }
            else if (s.t2 && !s.t2->IsDestroyed())
            {
                touch = s.t2->Touches(m_player.m_position, SHIP_COLLISION_RADIUS);
                pos = s.t2->position;
            }
            if (!touch) continue;
            const Vector2 ramDir = { m_player.m_position.x - pos.x,
                                     m_player.m_position.y - pos.y };
            if (!m_player.ShieldBlocksThreat(ramDir))
            {
                m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
            }
            if (!orbitSplash)
            {
                SpawnEnemyExplosion(pos, s.type, s.form,
                                    s.type == 1 ? ENEMY_DRAW_SIZE : ENEMY2_DRAW_SIZE);
                TriggerAsteroidExplosionSound();
                if (s.t1) s.t1->Destroy(); else s.t2->Destroy();
            }
        }
        // Second tactical bomber: same ram rule as Wave 3's (m_bomber's
        // own ram is covered by the generic BomberActive block above).
        if (!m_bomber2.IsDestroyed() &&
            m_bomber2.Touches(m_player.m_position, SHIP_COLLISION_RADIUS))
        {
            const Vector2 ramDir = { m_player.m_position.x - m_bomber2.position.x,
                                     m_player.m_position.y - m_bomber2.position.y };
            if (!m_player.ShieldBlocksThreat(ramDir))
            {
                m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
            }
            if (!orbitSplash)
            {
                SpawnEnemyExplosion(m_bomber2.position, 3,
                                    m_bomber2.m_visualVariant, ENEMY3_DRAW_SIZE);
                TriggerAsteroidExplosionSound();
                m_bomber2.Destroy();
            }
        }
    }

    // Final Round: boss roster enemies follow the same ram rule
    // (m_bomber's own ram is covered by the generic BomberActive block).
    if (m_finalRoundStage == FinalRoundStage::Intro ||
        m_finalRoundStage == FinalRoundStage::Active)
    {
        for (W3EnemySlot& s : m_bossRoster)
        {
            if (s.state != 1) continue;
            bool touch = false;
            Vector2 pos{ 0.0f, 0.0f };
            if (s.t1 && !s.t1->IsDestroyed())
            {
                touch = s.t1->Touches(m_player.m_position, SHIP_COLLISION_RADIUS);
                pos = s.t1->position;
            }
            else if (s.t2 && !s.t2->IsDestroyed())
            {
                touch = s.t2->Touches(m_player.m_position, SHIP_COLLISION_RADIUS);
                pos = s.t2->position;
            }
            if (!touch) continue;
            const Vector2 ramDir = { m_player.m_position.x - pos.x,
                                     m_player.m_position.y - pos.y };
            if (!m_player.ShieldBlocksThreat(ramDir))
            {
                m_player.TakeDamage(ENEMY_CONTACT_DAMAGE);
            }
            if (!orbitSplash)
            {
                SpawnEnemyExplosion(pos, s.type, s.form,
                                    s.type == 1 ? ENEMY_DRAW_SIZE : ENEMY2_DRAW_SIZE);
                TriggerAsteroidExplosionSound();
                if (s.t1) s.t1->Destroy(); else s.t2->Destroy();
            }
        }
    }
}

// ----------------------------------------------------------------------------
// Bomber Mutual Destruction
// ----------------------------------------------------------------------------
// Type 3 rule: a live Bomber touching ANY other enemy or an asteroid
// destroys both parties — each hull pops its own matched destruction
// strip and the shared blast SFX plays once per entity, exactly like the
// player-contact path. These are ENVIRONMENTAL deaths: no score or kill
// credit is awarded and no wave flag is set — every victim respawns
// through the normal timers, so the wave keeps waiting for the player's
// shooting kills. The Bomber's own death is deferred until every contact
// this frame has resolved, so a multi-contact frame kills all touchers;
// the !IsDestroyed() guards keep every event single-shot.
// Suspended under the same conditions as player contact (dead player,
// warp, suppression, respawn preparation) so safe periods stay safe.
// ----------------------------------------------------------------------------
void Game::ResolveBomberMutualDestruction()
{
    if (!BomberActive() || m_bomber.IsDestroyed() ||
        m_player.m_isDead || m_transportTimer > 0.0f ||
        m_enemiesSuppressed || m_respawnPrepTimer > 0.0f)
    {
        return;
    }

    bool bomberDoomed = false;

    // Bomber vs other enemies. Enemy and EnemyInterceptor share the same
    // duck-typed surface (position/radius/Touches/TakeDamage/IsDestroyed/
    // m_visualVariant), so one generic lambda covers both families.
    // Destroy() marks the hull lost without zeroing health — accumulated
    // player damage survives the respawn. No score or kill credit —
    // mutual destruction is environmental, not a player kill; the victim
    // respawns via UpdateEnemyRespawns.
    auto destroyTouchingEnemy = [&](auto& enemy, bool enabled, int kind,
                                    float drawSize)
    {
        if (!enabled || enemy.IsDestroyed() ||
            !enemy.Touches(m_bomber.position, m_bomber.radius))
        {
            return;
        }
        SpawnEnemyExplosion(enemy.position, kind, enemy.m_visualVariant,
                            drawSize);
        TriggerAsteroidExplosionSound();
        enemy.Destroy();
        bomberDoomed = true;
    };

    destroyTouchingEnemy(m_testEnemy,       m_enemy1Enabled,       1, ENEMY_DRAW_SIZE);
    destroyTouchingEnemy(m_frigate,         m_frigateEnabled,      1, ENEMY_DRAW_SIZE);
    destroyTouchingEnemy(m_torpedoShip,     m_torpedoEnabled,      1, ENEMY_DRAW_SIZE);
    destroyTouchingEnemy(m_testEnemy2,      m_enemy2Enabled,       2, ENEMY2_DRAW_SIZE);
    destroyTouchingEnemy(m_enemy2Frigate,   m_enemy2FrigateEnabled,2, ENEMY2_DRAW_SIZE);
    destroyTouchingEnemy(m_enemy2Fighter,   m_enemy2FighterEnabled,2, ENEMY2_DRAW_SIZE);

    // Bomber vs asteroids: same mutual rule — rock and ship both die in
    // one blast at the contact point, reusing the asteroid-pair effects.
    for (Asteroid& asteroid : m_asteroids)
    {
        if (asteroid.IsDestroyed())
        {
            continue;
        }
        const float reach = asteroid.collisionRadius + m_bomber.radius;
        const float dx = m_bomber.position.x - asteroid.position.x;
        const float dy = m_bomber.position.y - asteroid.position.y;
        const float distSq = dx * dx + dy * dy;
        if (distSq >= reach * reach)
        {
            continue;
        }

        const float dist = std::sqrt(distSq);
        Vector2 contact = { (m_bomber.position.x + asteroid.position.x) * 0.5f,
                            (m_bomber.position.y + asteroid.position.y) * 0.5f };
        if (dist > 0.001f)
        {
            // Surface point on the rock toward the Bomber.
            contact.x = asteroid.position.x +
                        (m_bomber.position.x - asteroid.position.x) / dist *
                        asteroid.collisionRadius;
            contact.y = asteroid.position.y +
                        (m_bomber.position.y - asteroid.position.y) / dist *
                        asteroid.collisionRadius;
        }
        const float blastRadius = reach * 0.5f;
        SpawnAsteroidExplosion(contact, reach);
        SpawnAsteroidBlast(contact, blastRadius);
        SpawnAsteroidDebris(contact, blastRadius);
        TriggerAsteroidExplosionSound();
        asteroid.TakeDamage(99999.0f);
        bomberDoomed = true;
    }

    // The Bomber dies once, after every contact this frame has resolved —
    // environmental death: no score, no wave flag; it respawns through
    // UpdateBomberRespawn and resumes its bomb behavior.
    if (bomberDoomed)
    {
        SpawnEnemyExplosion(m_bomber.position, 3, m_bomber.m_visualVariant,
                            ENEMY3_DRAW_SIZE);
        TriggerAsteroidExplosionSound();
        m_bomber.Destroy();
    }
}

// ----------------------------------------------------------------------------
// Bullet vs Enemy Combat
// ----------------------------------------------------------------------------

void Game::CheckBulletEnemyHits()
{
    for (Bullet& bullet : m_bullets)
    {
        if (bullet.IsExpired())
        {
            continue;
        }

        // Bullet world center from its collision bounds (no position getter)
        const Rectangle bounds = bullet.GetBounds();
        const Vector2 bulletCenter = { bounds.x + bounds.width * 0.5f,
                                       bounds.y + bounds.height * 0.5f };

        // Find which enemy this bullet actually overlaps. When both enemies
        // overlap the bullet (they can overlap each other), the CLOSEST one
        // takes the hit — otherwise Type 1 would always soak hits meant for
        // Type 2 and kills would be misattributed.
        int hitKind = 0; // 0 = none, 1 = Fighter, 2 = Type 2 Torpedo,
                         // 3 = Bomber, 4 = asteroid, 5 = Frigate (T1),
                         // 6 = Torpedo Ship (T1), 7 = Frigate (T2),
                         // 8 = Fighter (T2)
        float bestDist = 1.0e9f;

        if (m_enemy1Enabled && !m_testEnemy.IsDestroyed() &&
            m_testEnemy.Touches(bulletCenter, BULLET_RADIUS))
        {
            hitKind = 1;
            bestDist = m_testEnemy.DistanceTo(bulletCenter);
        }
        if (m_frigateEnabled && !m_frigate.IsDestroyed() &&
            m_frigate.Touches(bulletCenter, BULLET_RADIUS))
        {
            const float d = m_frigate.DistanceTo(bulletCenter);
            if (d < bestDist)
            {
                hitKind = 5;
                bestDist = d;
            }
        }
        if (m_torpedoEnabled && !m_torpedoShip.IsDestroyed() &&
            m_torpedoShip.Touches(bulletCenter, BULLET_RADIUS))
        {
            const float d = m_torpedoShip.DistanceTo(bulletCenter);
            if (d < bestDist)
            {
                hitKind = 6;
                bestDist = d;
            }
        }
        if (m_enemy2Enabled && !m_testEnemy2.IsDestroyed() &&
            m_testEnemy2.Touches(bulletCenter, BULLET_RADIUS))
        {
            const float d = m_testEnemy2.DistanceTo(bulletCenter);
            if (d < bestDist)
            {
                hitKind = 2;
                bestDist = d;
            }
        }
        if (m_enemy2FrigateEnabled && !m_enemy2Frigate.IsDestroyed() &&
            m_enemy2Frigate.Touches(bulletCenter, BULLET_RADIUS))
        {
            const float d = m_enemy2Frigate.DistanceTo(bulletCenter);
            if (d < bestDist)
            {
                hitKind = 7;
                bestDist = d;
            }
        }
        if (m_enemy2FighterEnabled && !m_enemy2Fighter.IsDestroyed() &&
            m_enemy2Fighter.Touches(bulletCenter, BULLET_RADIUS))
        {
            const float d = m_enemy2Fighter.DistanceTo(bulletCenter);
            if (d < bestDist)
            {
                hitKind = 8;
                bestDist = d;
            }
        }
        // Bomber is a valid bullet target too (hitKind 3); like the others
        // it takes damage, and a killing blow awards the Type 3 bonus.
        // Active from the Fighter stage onward and post-wave (BomberActive()).
        if (BomberActive() &&
            !m_bomber.IsDestroyed() &&
            m_bomber.Touches(bulletCenter, BULLET_RADIUS))
        {
            const float d = m_bomber.DistanceTo(bulletCenter);
            if (d < bestDist)
            {
                hitKind = 3;
                bestDist = d;
            }
        }
        // Wave-3 targets: the targeted bomber (hitKind 9) and each live
        // roster enemy (hitKind 100 + roster index). Same closest-target
        // rule; all are genuine-kill capable like every other enemy.
        int hitW3Slot = -1;
        if (m_wave3Stage == Wave3Stage::Active)
        {
            if (!m_bomber2.IsDestroyed() &&
                m_bomber2.Touches(bulletCenter, BULLET_RADIUS))
            {
                const float d = m_bomber2.DistanceTo(bulletCenter);
                if (d < bestDist)
                {
                    hitKind = 9;
                    bestDist = d;
                }
            }
            for (int i = 0; i < static_cast<int>(m_w3Roster.size()); ++i)
            {
                const W3EnemySlot& s = m_w3Roster[i];
                if (s.state != 1) continue;
                const bool touch = s.t1 ? (!s.t1->IsDestroyed() &&
                            s.t1->Touches(bulletCenter, BULLET_RADIUS))
                          : (!s.t2->IsDestroyed() &&
                             s.t2->Touches(bulletCenter, BULLET_RADIUS));
                if (!touch) continue;
                const float d = s.t1 ? s.t1->DistanceTo(bulletCenter)
                                     : s.t2->DistanceTo(bulletCenter);
                if (d < bestDist)
                {
                    hitKind = 100 + i;
                    hitW3Slot = i;
                    bestDist = d;
                }
            }
        }
        (void)hitW3Slot;

        // Wave-4 targets: the second tactical bomber (hitKind 10) and
        // each live roster enemy (hitKind 200 + roster index). m_bomber
        // is already covered by hitKind 3 — the shared Type 3 scan.
        if (m_wave4Stage == Wave4Stage::Active)
        {
            if (!m_bomber2.IsDestroyed() &&
                m_bomber2.Touches(bulletCenter, BULLET_RADIUS))
            {
                const float d = m_bomber2.DistanceTo(bulletCenter);
                if (d < bestDist)
                {
                    hitKind = 10;
                    bestDist = d;
                }
            }
            for (int i = 0; i < static_cast<int>(m_w4Roster.size()); ++i)
            {
                const W3EnemySlot& s = m_w4Roster[i];
                if (s.state != 1) continue;
                const bool touch = s.t1 ? (!s.t1->IsDestroyed() &&
                            s.t1->Touches(bulletCenter, BULLET_RADIUS))
                          : (!s.t2->IsDestroyed() &&
                             s.t2->Touches(bulletCenter, BULLET_RADIUS));
                if (!touch) continue;
                const float d = s.t1 ? s.t1->DistanceTo(bulletCenter)
                                     : s.t2->DistanceTo(bulletCenter);
                if (d < bestDist)
                {
                    hitKind = 200 + i;
                    bestDist = d;
                }
            }
        }

        // Wave-5 targets: each live roster enemy (hitKind 300 + roster
        // index). m_bomber is already covered by hitKind 3 — the shared
        // Type 3 scan.
        if (m_wave5Stage == Wave5Stage::Active)
        {
            for (int i = 0; i < static_cast<int>(m_w5Roster.size()); ++i)
            {
                const W3EnemySlot& s = m_w5Roster[i];
                if (s.state != 1) continue;
                const bool touch = s.t1 ? (!s.t1->IsDestroyed() &&
                            s.t1->Touches(bulletCenter, BULLET_RADIUS))
                          : (!s.t2->IsDestroyed() &&
                             s.t2->Touches(bulletCenter, BULLET_RADIUS));
                if (!touch) continue;
                const float d = s.t1 ? s.t1->DistanceTo(bulletCenter)
                                     : s.t2->DistanceTo(bulletCenter);
                if (d < bestDist)
                {
                    hitKind = 300 + i;
                    bestDist = d;
                }
            }
        }

        // Final Round targets: each live boss-roster enemy (hitKind
        // 400 + roster index). m_bomber is already covered by the
        // shared hitKind-3 Type 3 scan above.
        if (m_finalRoundStage == FinalRoundStage::Intro ||
            m_finalRoundStage == FinalRoundStage::Active)
        {
            for (int i = 0; i < static_cast<int>(m_bossRoster.size()); ++i)
            {
                const W3EnemySlot& s = m_bossRoster[i];
                if (s.state != 1) continue;
                const bool touch = s.t1 ? (!s.t1->IsDestroyed() &&
                            s.t1->Touches(bulletCenter, BULLET_RADIUS))
                          : (!s.t2->IsDestroyed() &&
                             s.t2->Touches(bulletCenter, BULLET_RADIUS));
                if (!touch) continue;
                const float d = s.t1 ? s.t1->DistanceTo(bulletCenter)
                                     : s.t2->DistanceTo(bulletCenter);
                if (d < bestDist)
                {
                    hitKind = 400 + i;
                    bestDist = d;
                }
            }
        }

        // Asteroids are valid bullet targets too (hitKind 4). The closest
        // asteroid wins the hit, same closest-target rule as the enemies.
        int hitAsteroid = -1;
        for (int i = 0; i < static_cast<int>(m_asteroids.size()); ++i)
        {
            const Asteroid& asteroid = m_asteroids[i];
            if (asteroid.Touches(bulletCenter, BULLET_RADIUS))
            {
                const float d = asteroid.DistanceTo(bulletCenter);
                if (d < bestDist)
                {
                    hitKind = 4;
                    hitAsteroid = i;
                    bestDist = d;
                }
            }
        }

        // Orbit Splash: every enemy is invulnerable for the ability's
        // whole duration — enemy hits are discarded so the bolt keeps
        // flying (it can still hit asteroids via hitKind 4 behind them).
        // AI, movement, and attacks are untouched; health never changes.
        // The timer gates every exit path, so invulnerability cannot
        // outlive the ability.
        if (m_orbitSplashTimer > 0.0f && hitKind != 0 && hitKind != 4)
        {
            hitKind = 0;
            hitAsteroid = -1;
        }

        // A bullet damages at most ONE target (enemy or asteroid), then is destroyed
        if (hitKind == 1)
        {
            m_testEnemy.TakeDamage(bullet.damage);
            bullet.Destroy();
            // Killing blow: award score + kill counter exactly once
            // (destroyed enemies are skipped by future hit checks) and
            // play the hull-matched destruction strip where it died.
            if (m_testEnemy.IsDestroyed())
            {
                m_score += ENEMY1_KILL_SCORE;
                ++m_t1Kills;
                m_t1Defeated = true; // genuine player kill — wave may advance
                if (m_wave2Stage == Wave2Stage::MiniWave1)
                {
                    m_w2M1T1Defeated = true; // Wave-2 Mini-Wave-1 Fighter down
                }
                SpawnEnemyExplosion(m_testEnemy.position, 1, m_testEnemy.m_visualVariant,
                                    ENEMY_DRAW_SIZE);
            }
            else
            {
                // Non-lethal hit: brief white sprite flash only — the
                // destruction strip stays exclusive to killing blows.
                m_testEnemy.NotifyHit();
            }
        }
        else if (hitKind == 2)
        {
            m_testEnemy2.TakeDamage(bullet.damage);
            bullet.Destroy();
            if (m_testEnemy2.IsDestroyed())
            {
                m_score += ENEMY2_KILL_SCORE;
                ++m_t2Kills;
                m_t2Defeated = true; // genuine player kill — wave may advance
                if (m_wave2Stage == Wave2Stage::MiniWave1)
                {
                    m_w2M1T2Defeated = true; // Wave-2 Mini-Wave-1 Torpedo down
                }
                SpawnEnemyExplosion(m_testEnemy2.position, 2, m_testEnemy2.m_visualVariant,
                                    ENEMY2_DRAW_SIZE);
            }
            else
            {
                m_testEnemy2.NotifyHit();
            }
        }
        else if (hitKind == 7)
        {
            m_enemy2Frigate.TakeDamage(bullet.damage);
            bullet.Destroy();
            if (m_enemy2Frigate.IsDestroyed())
            {
                m_score += ENEMY2_KILL_SCORE;
                ++m_t2Kills;
                SpawnEnemyExplosion(m_enemy2Frigate.position, 2, m_enemy2Frigate.m_visualVariant,
                                    ENEMY2_DRAW_SIZE);
            }
            else
            {
                m_enemy2Frigate.NotifyHit();
            }
        }
        else if (hitKind == 8)
        {
            m_enemy2Fighter.TakeDamage(bullet.damage);
            bullet.Destroy();
            if (m_enemy2Fighter.IsDestroyed())
            {
                m_score += ENEMY2_KILL_SCORE;
                ++m_t2Kills;
                if (m_wave2Stage == Wave2Stage::MiniWave2)
                {
                    m_w2M2T2Defeated = true; // Wave-2 Mini-Wave-2 Fighter down
                }
                SpawnEnemyExplosion(m_enemy2Fighter.position, 2, m_enemy2Fighter.m_visualVariant,
                                    ENEMY2_DRAW_SIZE);
            }
            else
            {
                m_enemy2Fighter.NotifyHit();
            }
        }
        else if (hitKind == 5)
        {
            m_frigate.TakeDamage(bullet.damage);
            bullet.Destroy();
            if (m_frigate.IsDestroyed())
            {
                m_score += ENEMY1_KILL_SCORE;
                ++m_t1Kills;
                if (m_wave2Stage == Wave2Stage::MiniWave2)
                {
                    m_w2M2T1Defeated = true; // Wave-2 Mini-Wave-2 Frigate down
                }
                SpawnEnemyExplosion(m_frigate.position, 1, m_frigate.m_visualVariant,
                                    ENEMY_DRAW_SIZE);
            }
            else
            {
                m_frigate.NotifyHit();
            }
        }
        else if (hitKind == 6)
        {
            m_torpedoShip.TakeDamage(bullet.damage);
            bullet.Destroy();
            if (m_torpedoShip.IsDestroyed())
            {
                m_score += ENEMY1_KILL_SCORE;
                ++m_t1Kills;
                SpawnEnemyExplosion(m_torpedoShip.position, 1, m_torpedoShip.m_visualVariant,
                                    ENEMY_DRAW_SIZE);
            }
            else
            {
                m_torpedoShip.NotifyHit();
            }
        }
        else if (hitKind == 3)
        {
            // Wave-4/5 Damage Booster: a damaging hit is its own drop roll
            // — independent of the death-edge drop, once per bullet impact.
            // m_bomber is shared: Wave 4 and Wave 5 each field it, and the
            // session unlock is guaranteed in genuine play but not on a
            // dev-menu jump, so the roll respects the unlock bit.
            if ((m_wave4Stage == Wave4Stage::Active ||
                 m_wave5Stage == Wave5Stage::Active ||
                 m_finalRoundStage == FinalRoundStage::Intro ||
                 m_finalRoundStage == FinalRoundStage::Active) &&
                m_unlocks.IsUnlocked(SessionReward::DamageStones))
            {
                MaybeDropStone(m_bomber.position,
                               Wave4StoneKind::DamageBooster,
                               W4_HIT_DROP_CHANCE);
            }
            m_bomber.TakeDamage(bullet.damage);
            bullet.Destroy();
            // Killing blow: award the Bomber bonus exactly once
            // (destroyed enemies are skipped by future hit checks) and
            // play the hull-matched destruction strip where it died.
            if (m_bomber.IsDestroyed())
            {
                if (m_wave3Stage == Wave3Stage::Active)
                {
                    // Wave 3 environmental bomber: score once; the kill is
                    // FINAL only once all ten Type 1/2 are genuinely down —
                    // otherwise UpdateW3Respawns brings it back.
                    if (!m_w3T3EnvScored)
                    {
                        m_score += ENEMY3_KILL_SCORE;
                        m_w3T3EnvScored = true;
                    }
                    if (m_w3T1Kills >= W3_T1_REQUIRED &&
                        m_w3T2Kills >= W3_T2_REQUIRED)
                    {
                        m_w3T3EnvDefeated = true;
                    }
                    SpawnEnemyExplosion(m_bomber.position, 3,
                                        m_bomber.m_visualVariant, ENEMY3_DRAW_SIZE);
                }
                else if (m_wave4Stage == Wave4Stage::Active)
                {
                    // Wave 4 tactical bomber: score once; the kill is
                    // FINAL only once all twelve Type 1/2 are genuinely
                    // down — otherwise UpdateW4Respawns brings it back.
                    if (!m_w4T3Scored)
                    {
                        m_score += ENEMY3_KILL_SCORE;
                        m_w4T3Scored = true;
                    }
                    if (m_w4T1Kills >= W4_T1_REQUIRED &&
                        m_w4T2Kills >= W4_T2_REQUIRED)
                    {
                        m_w4T3Defeated = true;
                    }
                    SpawnEnemyExplosion(m_bomber.position, 3,
                                        m_bomber.m_visualVariant, ENEMY3_DRAW_SIZE);
                }
                else if (m_wave5Stage == Wave5Stage::Active)
                {
                    // Wave 5 tactical bomber: score once; the kill is
                    // FINAL only once all sixteen Type 1/2 are genuinely
                    // down — otherwise UpdateW5Respawns brings it back.
                    if (!m_w5T3Scored)
                    {
                        m_score += ENEMY3_KILL_SCORE;
                        m_w5T3Scored = true;
                    }
                    if (m_w5T1Kills >= W5_T1_REQUIRED &&
                        m_w5T2Kills >= W5_T2_REQUIRED)
                    {
                        m_w5T3Defeated = true;
                    }
                    SpawnEnemyExplosion(m_bomber.position, 3,
                                        m_bomber.m_visualVariant, ENEMY3_DRAW_SIZE);
                }
                else if (m_finalRoundStage == FinalRoundStage::Intro ||
                         m_finalRoundStage == FinalRoundStage::Active)
                {
                    // Final Round Type 3: score once; the kill is FINAL
                    // only once all six mini-waves are genuinely cleared —
                    // earlier kills respawn through UpdateBossBombers'
                    // 15s timer, and environmental deaths always return.
                    if (!m_bossT3Scored)
                    {
                        m_score += ENEMY3_KILL_SCORE;
                        m_bossT3Scored = true;
                    }
                    if (m_bossMiniWave >= 6)
                    {
                        m_bossT3Defeated = true;
                    }
                    SpawnEnemyExplosion(m_bomber.position, 3,
                                        m_bomber.m_visualVariant, ENEMY3_DRAW_SIZE);
                }
                else
                {
                    m_score += ENEMY3_KILL_SCORE;
                    m_t3Defeated = true; // genuine player kill — wave may complete
                    if (m_wave2Stage == Wave2Stage::MiniWave1 ||
                        m_wave2Stage == Wave2Stage::MiniWave2)
                    {
                        m_w2T3Defeated = true; // Wave-2 Bomber genuinely down
                    }
                    SpawnEnemyExplosion(m_bomber.position, 3, m_bomber.m_visualVariant,
                                        ENEMY3_DRAW_SIZE);
                }
            }
            else
            {
                m_bomber.NotifyHit();
            }
        }
        else if (hitKind == 9)
        {
            // Wave-3 targeted bomber — same genuine-kill rules as #1.
            m_bomber2.TakeDamage(bullet.damage);
            bullet.Destroy();
            if (m_bomber2.IsDestroyed())
            {
                if (!m_w3T3TgtScored)
                {
                    m_score += ENEMY3_KILL_SCORE;
                    m_w3T3TgtScored = true;
                }
                if (m_w3T1Kills >= W3_T1_REQUIRED &&
                    m_w3T2Kills >= W3_T2_REQUIRED)
                {
                    m_w3T3TgtDefeated = true;
                }
                SpawnEnemyExplosion(m_bomber2.position, 3,
                                    m_bomber2.m_visualVariant, ENEMY3_DRAW_SIZE);
            }
            else
            {
                m_bomber2.NotifyHit();
            }
        }
        else if (hitKind >= 100 && hitKind - 100 < static_cast<int>(m_w3Roster.size()))
        {
            // Wave-3 roster enemy — same genuine-kill bookkeeping as the
            // fixed Type 1/2 enemies, tracked per-slot instead of flags.
            W3EnemySlot& s = m_w3Roster[hitKind - 100];
            if (s.t1) s.t1->TakeDamage(bullet.damage);
            else     s.t2->TakeDamage(bullet.damage);
            bullet.Destroy();
            const bool dead = s.t1 ? s.t1->IsDestroyed() : s.t2->IsDestroyed();
            if (dead)
            {
                W3KillCredit(s);
            }
            else if (s.t1) s.t1->NotifyHit();
            else           s.t2->NotifyHit();
        }
        else if (hitKind >= 200 && hitKind - 200 < static_cast<int>(m_w4Roster.size()))
        {
            // Wave-4 roster enemy — same genuine-kill bookkeeping as the
            // fixed Type 1/2 enemies, tracked per-slot instead of flags.
            W3EnemySlot& s = m_w4Roster[hitKind - 200];
            // Wave-4 Damage Booster: damaging hits roll their own drop even
            // when the enemy survives — once per bullet impact.
            MaybeDropStone(s.t1 ? s.t1->position : s.t2->position,
                           Wave4StoneKind::DamageBooster,
                           W4_HIT_DROP_CHANCE);
            if (s.t1) s.t1->TakeDamage(bullet.damage);
            else     s.t2->TakeDamage(bullet.damage);
            bullet.Destroy();
            const bool dead = s.t1 ? s.t1->IsDestroyed() : s.t2->IsDestroyed();
            if (dead)
            {
                RosterKillCredit(s, m_w4T1Kills, m_w4T2Kills);
            }
            else if (s.t1) s.t1->NotifyHit();
            else           s.t2->NotifyHit();
        }
        else if (hitKind >= 300 && hitKind - 300 < static_cast<int>(m_w5Roster.size()))
        {
            // Wave-5 roster enemy — same genuine-kill bookkeeping as the
            // fixed Type 1/2 enemies, tracked per-slot instead of flags.
            W3EnemySlot& s = m_w5Roster[hitKind - 300];
            // Damage Booster persists into Wave 5: same per-hit drop roll
            // as Wave 4, gated on the session unlock (dev-W5 jumps do not
            // grant it, so testing skips never produce free boosters).
            if (m_unlocks.IsUnlocked(SessionReward::DamageStones))
            {
                MaybeDropStone(s.t1 ? s.t1->position : s.t2->position,
                               Wave4StoneKind::DamageBooster,
                               W4_HIT_DROP_CHANCE);
            }
            if (s.t1) s.t1->TakeDamage(bullet.damage);
            else     s.t2->TakeDamage(bullet.damage);
            bullet.Destroy();
            const bool dead = s.t1 ? s.t1->IsDestroyed() : s.t2->IsDestroyed();
            if (dead)
            {
                RosterKillCredit(s, m_w5T1Kills, m_w5T2Kills);
            }
            else if (s.t1) s.t1->NotifyHit();
            else           s.t2->NotifyHit();
        }
        else if (hitKind >= 400 && hitKind - 400 < static_cast<int>(m_bossRoster.size()))
        {
            // Final Round roster enemy — same genuine-kill bookkeeping as
            // the other roster waves, tracked per-slot.
            W3EnemySlot& s = m_bossRoster[hitKind - 400];
            // Damage Booster persists into the Final Round: same per-hit
            // drop roll as Wave 5, gated on the session unlock.
            if (m_unlocks.IsUnlocked(SessionReward::DamageStones))
            {
                MaybeDropStone(s.t1 ? s.t1->position : s.t2->position,
                               Wave4StoneKind::DamageBooster,
                               W4_HIT_DROP_CHANCE);
            }
            if (s.t1) s.t1->TakeDamage(bullet.damage);
            else     s.t2->TakeDamage(bullet.damage);
            bullet.Destroy();
            const bool dead = s.t1 ? s.t1->IsDestroyed() : s.t2->IsDestroyed();
            if (dead)
            {
                RosterKillCredit(s, m_bossT1Kills, m_bossT2Kills);
            }
            else if (s.t1) s.t1->NotifyHit();
            else           s.t2->NotifyHit();
        }
        else if (hitKind == 10)
        {
            // Wave-4 second tactical bomber — tracked separately from
            // m_bomber (hitKind 3): own score-once flag, own final-kill
            // flag that only sets after all twelve Type 1/2 are down.
            MaybeDropStone(m_bomber2.position,
                           Wave4StoneKind::DamageBooster,
                           W4_HIT_DROP_CHANCE);
            m_bomber2.TakeDamage(bullet.damage);
            bullet.Destroy();
            if (m_bomber2.IsDestroyed())
            {
                if (!m_w4T3bScored)
                {
                    m_score += ENEMY3_KILL_SCORE;
                    m_w4T3bScored = true;
                }
                if (m_w4T1Kills >= W4_T1_REQUIRED &&
                    m_w4T2Kills >= W4_T2_REQUIRED)
                {
                    m_w4T3bDefeated = true;
                }
                SpawnEnemyExplosion(m_bomber2.position, 3,
                                    m_bomber2.m_visualVariant, ENEMY3_DRAW_SIZE);
            }
            else
            {
                m_bomber2.NotifyHit();
            }
        }
        else if (hitKind == 4 && hitAsteroid >= 0)
        {
            Asteroid& asteroid = m_asteroids[hitAsteroid];
            // Capture FX data before the corpse is culled next update.
            const Vector2 debrisPos = asteroid.position;
            const float debrisRadius = asteroid.collisionRadius;
            asteroid.TakeDamage(bullet.damage);
            bullet.Destroy();
            if (asteroid.IsDestroyed())
            {
                // Full destruction package: animated strip + shockwave +
                // debris + explosion 1.wav (rate-limited inside).
                SpawnAsteroidExplosion(debrisPos, debrisRadius * 2.0f);
                SpawnAsteroidBlast(debrisPos, debrisRadius);
                SpawnAsteroidDebris(debrisPos, debrisRadius);
            }
        }

        // Enemy hit feedback: every successful player-projectile hit on an
        // enemy plays the shield-impact sound — the exact same asset and
        // playback path used when an enemy shot strikes the player's
        // shield. Fires once per bullet (the bullet is destroyed on
        // contact); asteroids (hitKind 4) and misses are excluded, and
        // destroyed enemies are never hit targets.
        if (hitKind != 0 && hitKind != 4)
        {
            m_player.PlayShieldImpactSound();
        }
    }
}

// ----------------------------------------------------------------------------
// Critical-Health Enemy Suppression
// ----------------------------------------------------------------------------
// State machine: health <= CRITICAL_HEALTH_THRESHOLD (10%) suppresses all
// enemies immediately and holds the recovery timer at zero. Above the
// threshold the timer accumulates dt; only ENEMY_RECOVERY_DELAY seconds of
// UNINTERRUPTED good health releases suppression. Any drop back to <=10%
// re-enters the first branch and resets the timer — the two states can
// never run simultaneously because they share one flag + one timer.
// ----------------------------------------------------------------------------
void Game::UpdateEnemySuppression(float dt)
{
    if (m_player.m_health <= CRITICAL_HEALTH_THRESHOLD)
    {
        m_enemiesSuppressed = true;
        m_recoveryTimer = 0.0f;
        return;
    }

    if (m_enemiesSuppressed)
    {
        m_recoveryTimer += dt;
        if (m_recoveryTimer >= ENEMY_RECOVERY_DELAY)
        {
            m_enemiesSuppressed = false;
            m_recoveryTimer = 0.0f;
        }
    }
}

// ----------------------------------------------------------------------------
// Enemy Retreat Movement
// ----------------------------------------------------------------------------
// While suppressed, enemy AI is suspended and each living enemy is pushed
// directly away from the camera center until it sits fully outside the
// view rect (plus ENEMY_RETREAT_MARGIN). Once outside it holds position;
// if the camera later pans over it, the same push resumes — enemies can
// never re-enter the view during the safe period. Movement is dt-scaled
// and world-clamped, so retreat is smooth and never teleports.
// ----------------------------------------------------------------------------
namespace
{
    // Pushes one enemy out of the inflated camera view. Returns early
    // (no movement) when the enemy is already clear of the view.
    void PushEnemyOutOfView(Vector2& pos, float radius, Vector2& facing,
                            const Camera2D& camera, float worldExtent, float dt)
    {
        const float halfViewW = camera.offset.x / camera.zoom;
        const float halfViewH = camera.offset.y / camera.zoom;

        // Forbidden zone: the visible rect inflated by the retreat margin.
        const float minX = camera.target.x - halfViewW - ENEMY_RETREAT_MARGIN;
        const float maxX = camera.target.x + halfViewW + ENEMY_RETREAT_MARGIN;
        const float minY = camera.target.y - halfViewH - ENEMY_RETREAT_MARGIN;
        const float maxY = camera.target.y + halfViewH + ENEMY_RETREAT_MARGIN;

        if (pos.x >= minX && pos.x <= maxX && pos.y >= minY && pos.y <= maxY)
        {
            // Inside the safe zone — move directly away from view center.
            float dx = pos.x - camera.target.x;
            float dy = pos.y - camera.target.y;
            const float len = std::hypot(dx, dy);
            if (len > 0.001f)
            {
                dx /= len;
                dy /= len;
            }
            else
            {
                dx = 1.0f; // degenerate: exactly on center — push +X
                dy = 0.0f;
            }

            pos.x += dx * ENEMY_RETREAT_SPEED * dt;
            pos.y += dy * ENEMY_RETREAT_SPEED * dt;
            facing = { dx, dy }; // sprite faces the retreat direction

            // Hard clamp inside the world (radius inset), same convention
            // the enemy classes use for their own movement.
            pos.x = std::max(-worldExtent + radius, std::min(pos.x, worldExtent - radius));
            pos.y = std::max(-worldExtent + radius, std::min(pos.y, worldExtent - radius));
        }
    }
}

void Game::UpdateEnemyRetreat(float dt)
{
    if (m_enemy1Enabled && !m_testEnemy.IsDestroyed())
    {
        PushEnemyOutOfView(m_testEnemy.position, m_testEnemy.radius,
                           m_testEnemy.m_facing, m_camera, WORLD_EXTENT, dt);
    }
    if (m_frigateEnabled && !m_frigate.IsDestroyed())
    {
        PushEnemyOutOfView(m_frigate.position, m_frigate.radius,
                           m_frigate.m_facing, m_camera, WORLD_EXTENT, dt);
    }
    if (m_torpedoEnabled && !m_torpedoShip.IsDestroyed())
    {
        PushEnemyOutOfView(m_torpedoShip.position, m_torpedoShip.radius,
                           m_torpedoShip.m_facing, m_camera, WORLD_EXTENT, dt);
    }
    if (m_enemy2Enabled && !m_testEnemy2.IsDestroyed())
    {
        PushEnemyOutOfView(m_testEnemy2.position, m_testEnemy2.radius,
                           m_testEnemy2.m_facing, m_camera, WORLD_EXTENT, dt);
    }
    if (m_enemy2FrigateEnabled && !m_enemy2Frigate.IsDestroyed())
    {
        PushEnemyOutOfView(m_enemy2Frigate.position, m_enemy2Frigate.radius,
                           m_enemy2Frigate.m_facing, m_camera, WORLD_EXTENT, dt);
    }
    if (m_enemy2FighterEnabled && !m_enemy2Fighter.IsDestroyed())
    {
        PushEnemyOutOfView(m_enemy2Fighter.position, m_enemy2Fighter.radius,
                           m_enemy2Fighter.m_facing, m_camera, WORLD_EXTENT, dt);
    }
    if (BomberActive() && !m_bomber.IsDestroyed())
    {
        PushEnemyOutOfView(m_bomber.position, m_bomber.radius,
                           m_bomber.m_facing, m_camera, WORLD_EXTENT, dt);
    }
    // Wave 3 roster + targeted bomber get the same out-of-view hold.
    if (m_wave3Stage == Wave3Stage::Active)
    {
        for (W3EnemySlot& s : m_w3Roster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())
            {
                PushEnemyOutOfView(s.t1->position, s.t1->radius,
                                   s.t1->m_facing, m_camera, WORLD_EXTENT, dt);
            }
            else if (s.t2 && !s.t2->IsDestroyed())
            {
                PushEnemyOutOfView(s.t2->position, s.t2->radius,
                                   s.t2->m_facing, m_camera, WORLD_EXTENT, dt);
            }
        }
        if (!m_bomber2.IsDestroyed())
        {
            PushEnemyOutOfView(m_bomber2.position, m_bomber2.radius,
                               m_bomber2.m_facing, m_camera, WORLD_EXTENT, dt);
        }
    }
    // Wave 4 roster + second tactical bomber get the same out-of-view
    // hold (m_bomber is covered by the generic BomberActive block above).
    if (m_wave4Stage == Wave4Stage::Active)
    {
        for (W3EnemySlot& s : m_w4Roster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())
            {
                PushEnemyOutOfView(s.t1->position, s.t1->radius,
                                   s.t1->m_facing, m_camera, WORLD_EXTENT, dt);
            }
            else if (s.t2 && !s.t2->IsDestroyed())
            {
                PushEnemyOutOfView(s.t2->position, s.t2->radius,
                                   s.t2->m_facing, m_camera, WORLD_EXTENT, dt);
            }
        }
        if (!m_bomber2.IsDestroyed())
        {
            PushEnemyOutOfView(m_bomber2.position, m_bomber2.radius,
                               m_bomber2.m_facing, m_camera, WORLD_EXTENT, dt);
        }
    }
    // Wave 5 roster gets the same out-of-view hold (m_bomber is covered
    // by the generic BomberActive block above).
    if (m_wave5Stage == Wave5Stage::Active)
    {
        for (W3EnemySlot& s : m_w5Roster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())
            {
                PushEnemyOutOfView(s.t1->position, s.t1->radius,
                                   s.t1->m_facing, m_camera, WORLD_EXTENT, dt);
            }
            else if (s.t2 && !s.t2->IsDestroyed())
            {
                PushEnemyOutOfView(s.t2->position, s.t2->radius,
                                   s.t2->m_facing, m_camera, WORLD_EXTENT, dt);
            }
        }
    }
    // Final Round roster gets the same out-of-view hold (m_bomber is
    // covered by the generic BomberActive block above).
    if (m_finalRoundStage == FinalRoundStage::Intro ||
        m_finalRoundStage == FinalRoundStage::Active)
    {
        for (W3EnemySlot& s : m_bossRoster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())
            {
                PushEnemyOutOfView(s.t1->position, s.t1->radius,
                                   s.t1->m_facing, m_camera, WORLD_EXTENT, dt);
            }
            else if (s.t2 && !s.t2->IsDestroyed())
            {
                PushEnemyOutOfView(s.t2->position, s.t2->radius,
                                   s.t2->m_facing, m_camera, WORLD_EXTENT, dt);
            }
        }
    }
}

void Game::UpdateEnemyProjectiles(float dt)
{
    for (EnemyProjectile& proj : m_enemyProjectiles)
    {
        proj.Update(dt, WORLD_EXTENT, WORLD_EXTENT);
    }

    // Player collision — skipped while dead, mid-warp, or while enemies
    // are suppressed (critical health safe period: in-flight shots still
    // fly and expire but cannot damage the player).
    if (!m_enemiesSuppressed && !m_player.m_isDead && m_transportTimer <= 0.0f &&
        m_respawnPrepTimer <= 0.0f)
    {
        for (EnemyProjectile& proj : m_enemyProjectiles)
        {
            if (!proj.IsExpired() &&
                proj.Touches(m_player.m_position, SHIP_COLLISION_RADIUS))
            {
                // One impact burst per projectile-player contact, at the
                // point where the shot meets the ship's collision circle.
                m_projImpacts.emplace_back(
                    proj.ContactPointOnShip(m_player.m_position, SHIP_COLLISION_RADIUS),
                    proj.m_impactSkin);

                PlayerShieldKind blockedBy = PlayerShieldKind::None;
                proj.ApplyToPlayer(m_player, &blockedBy); // carries its own damage

                // Boss shots get the Spark hit effect + a subtle shake on
                // a successful player contact — visual feedback only; the
                // damage itself already flowed through TakeDamage above.
                if (proj.IsBossShot() &&
                    proj.Touches(m_player.m_position, SHIP_COLLISION_RADIUS))
                {
                    SpawnHitSpark(proj.ContactPointOnShip(
                        m_player.m_position, SHIP_COLLISION_RADIUS));
                    AddCameraShake(SHAKE_BOSS_HIT);
                }

                if (blockedBy != PlayerShieldKind::None)
                {
                    // Shield ate the shot: flash + ripple at the contact
                    // point, tinted by whichever shield layer blocked it.
                    m_shieldImpacts.push_back({
                        proj.ContactPointOnShip(m_player.m_position, SHIP_COLLISION_RADIUS),
                        ShieldImpactColor(blockedBy), 0.0f });
                    m_player.PlayShieldImpactSound();
                }
                proj.Destroy();
            }
        }
    }

    // Remove expired shots without invalidating iteration
    m_enemyProjectiles.erase(std::remove_if(m_enemyProjectiles.begin(), m_enemyProjectiles.end(),
        [](const EnemyProjectile& proj) { return proj.IsExpired(); }),
        m_enemyProjectiles.end());
}

// ----------------------------------------------------------------------------
// Projectile Impact Bursts
// ----------------------------------------------------------------------------
// One-shot hit animations spawned by the projectile collision sweep. They
// age independently and remove themselves when the strip finishes.
// ----------------------------------------------------------------------------
void Game::UpdateProjectileImpacts(float dt)
{
    for (ProjectileImpact& impact : m_projImpacts)
    {
        impact.Update(dt);
    }
    m_projImpacts.erase(std::remove_if(m_projImpacts.begin(), m_projImpacts.end(),
        [](const ProjectileImpact& impact) { return impact.IsFinished(); }),
        m_projImpacts.end());
}

// ----------------------------------------------------------------------------
// Type 1 Projectile Firing (shared by Fighter / Frigate / Torpedo Ship)
// ----------------------------------------------------------------------------
// The enemy has already chosen the aim point; Game only launches toward it.
// secondShotDelay > 0 queues an identical follow-up shot (Torpedo Ship's
// two-shot sequence) instead of firing both at once.
// ----------------------------------------------------------------------------
void Game::FireEnemyProjectile(Enemy& enemy, const ProjectileSkin* skin,
                               const ProjectileSkin* impactSkin, float projSpeed,
                               float damage, Color color, float secondShotDelay)
{
    const float fdx = enemy.m_shotAimPoint.x - enemy.position.x;
    const float fdy = enemy.m_shotAimPoint.y - enemy.position.y;
    const float flen = std::hypot(fdx, fdy);
    if (flen <= 1.0f)
    {
        return;
    }

    const Vector2 dir = { fdx / flen, fdy / flen };
    const Vector2 spawnPos = { enemy.position.x + dir.x * 24.0f,
                               enemy.position.y + dir.y * 24.0f };
    const Vector2 velocity = { dir.x * projSpeed, dir.y * projSpeed };
    m_enemyProjectiles.emplace_back(spawnPos, velocity, color, damage,
                                    skin, impactSkin);
    PlayEnemyShootSound(); // shared enemy fire SFX — once per trigger

    if (secondShotDelay > 0.0f)
    {
        m_pendingShots.push_back({ spawnPos, velocity, color, damage,
                                   skin, impactSkin, secondShotDelay,
                                   enemy.m_visualVariant });
    }
}

// ----------------------------------------------------------------------------
// Type 2 Projectile Firing (shared by Torpedo Ship / Frigate / Fighter)
// ----------------------------------------------------------------------------
// The enemy has already decided to shoot; Game launches the first shot
// immediately toward the player and queues (burstCount - 1) identical
// follow-ups through the pending-shot queue. Pending form ids are namespaced
// 10 + visualVariant so a form toggle can cancel only its own queue.
// ----------------------------------------------------------------------------
void Game::FireInterceptorProjectile(EnemyInterceptor& enemy,
                                     const ProjectileSkin* skin,
                                     const ProjectileSkin* impactSkin,
                                     float projSpeed, float damage, Color color,
                                     int burstCount)
{
    // Wave-5 level 7 and Final Round levels 8-13 use the enemy's
    // predicted aim point (computed at fire time inside Update); every
    // other level keeps aiming at the player's live position.
    const Vector2 aimPoint =
        (enemy.m_waveLevel >= 7)
            ? enemy.m_shotAimPoint
            : Vector2{ m_player.m_position.x, m_player.m_position.y };
    const float fdx = aimPoint.x - enemy.position.x;
    const float fdy = aimPoint.y - enemy.position.y;
    const float flen = std::hypot(fdx, fdy);
    if (flen <= 1.0f)
    {
        return;
    }

    const Vector2 dir = { fdx / flen, fdy / flen };
    const Vector2 spawnPos = { enemy.position.x + dir.x * 24.0f,
                               enemy.position.y + dir.y * 24.0f };
    const Vector2 velocity = { dir.x * projSpeed, dir.y * projSpeed };
    m_enemyProjectiles.emplace_back(spawnPos, velocity, color, damage,
                                    skin, impactSkin);
    PlayEnemyShootSound(); // once per trigger — burst follow-ups stay silent

    for (int i = 1; i < burstCount; ++i)
    {
        m_pendingShots.push_back({ spawnPos, velocity, color, damage,
                                   skin, impactSkin,
                                   static_cast<float>(i) * T2_BURST_STAGGER,
                                   10 + enemy.m_visualVariant });
    }
}

// ----------------------------------------------------------------------------
// Pending Shots (delayed follow-up projectiles)
// ----------------------------------------------------------------------------
void Game::UpdatePendingShots(float dt)
{
    for (PendingEnemyShot& shot : m_pendingShots)
    {
        shot.timer -= dt;
    }

    for (auto it = m_pendingShots.begin(); it != m_pendingShots.end();)
    {
        if (it->timer <= 0.0f)
        {
            m_enemyProjectiles.emplace_back(it->spawnPos, it->velocity,
                                            it->color, it->damage,
                                            it->skin, it->impactSkin);
            it = m_pendingShots.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

// ----------------------------------------------------------------------------
// Enemy Respawn After Destruction
// ----------------------------------------------------------------------------

void Game::UpdateEnemyRespawns(float dt)
{
    // Type 1 Fighter: Wave 1 owns its lifecycle — it may only exist during
    // the Fighter stage, so the respawn path can never fire for it (the
    // stage flips to TorpedoShip the same frame it dies). Other Type 1
    // forms are disabled for Wave 1 and follow the same stage gating when
    // future waves reuse them.
    if (m_enemy1Enabled && m_testEnemy.IsDestroyed() &&
        (m_wave1Stage == WaveStage::Fighter ||
         ((m_wave2Stage == Wave2Stage::MiniWave1 ||
           m_wave2Stage == Wave2Stage::MiniWave2) && !m_w2M1T1Defeated)))
    {
        m_enemy1RespawnTimer -= dt;
        if (m_enemy1RespawnTimer <= 0.0f)
        {
            for (int attempt = 0; attempt < 10; ++attempt)
            {
                Vector2 pos;
                if (!TryFindEnemySpawnPos(m_camera.target, {}, pos))
                {
                    break; // no valid spot — retry next frame
                }
                // Keep separation from the other enemies when they're alive
                if ((!m_testEnemy2.IsDestroyed() &&
                     m_testEnemy2.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_enemy2Frigate.IsDestroyed() &&
                     m_enemy2Frigate.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_enemy2Fighter.IsDestroyed() &&
                     m_enemy2Fighter.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST))
                {
                    continue;
                }
                m_testEnemy.RespawnAt(pos);
                m_enemy1RespawnTimer = ENEMY_RESPAWN_DELAY;
                break;
            }
        }
    }
    else
    {
        m_enemy1RespawnTimer = ENEMY_RESPAWN_DELAY; // re-arm for next death
    }

    // Type 1 Frigate: ungated like the other non-wave forms, EXCEPT a
    // genuine Wave-2 Mini-Wave-2 kill retires it for good (the flag stays
    // set through Complete, matching the Wave-1 retirement rule).
    if (m_frigateEnabled && m_frigate.IsDestroyed() && !m_w2M2T1Defeated)
    {
        m_frigateRespawnTimer -= dt;
        if (m_frigateRespawnTimer <= 0.0f)
        {
            for (int attempt = 0; attempt < 10; ++attempt)
            {
                Vector2 pos;
                if (!TryFindEnemySpawnPos(m_camera.target, {}, pos))
                {
                    break;
                }
                if ((!m_testEnemy.IsDestroyed() &&
                     m_testEnemy.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_torpedoShip.IsDestroyed() &&
                     m_torpedoShip.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_testEnemy2.IsDestroyed() &&
                     m_testEnemy2.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_enemy2Frigate.IsDestroyed() &&
                     m_enemy2Frigate.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_enemy2Fighter.IsDestroyed() &&
                     m_enemy2Fighter.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST))
                {
                    continue;
                }
                m_frigate.RespawnAt(pos);
                m_frigateRespawnTimer = ENEMY_RESPAWN_DELAY;
                break;
            }
        }
    }
    else
    {
        m_frigateRespawnTimer = ENEMY_RESPAWN_DELAY;
    }

    if (m_torpedoEnabled && m_torpedoShip.IsDestroyed())
    {
        m_torpedoRespawnTimer -= dt;
        if (m_torpedoRespawnTimer <= 0.0f)
        {
            for (int attempt = 0; attempt < 10; ++attempt)
            {
                Vector2 pos;
                if (!TryFindEnemySpawnPos(m_camera.target, {}, pos))
                {
                    break;
                }
                if ((!m_testEnemy.IsDestroyed() &&
                     m_testEnemy.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_frigate.IsDestroyed() &&
                     m_frigate.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_testEnemy2.IsDestroyed() &&
                     m_testEnemy2.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_enemy2Frigate.IsDestroyed() &&
                     m_enemy2Frigate.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_enemy2Fighter.IsDestroyed() &&
                     m_enemy2Fighter.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST))
                {
                    continue;
                }
                m_torpedoShip.RespawnAt(pos);
                m_torpedoRespawnTimer = ENEMY_RESPAWN_DELAY;
                break;
            }
        }
    }
    else
    {
        m_torpedoRespawnTimer = ENEMY_RESPAWN_DELAY;
    }

    // Type 2 Torpedo Ship: same wave ownership — it lives only during the
    // TorpedoShip stage; death flips the stage to Finishing (Bomber still
    // up) or Complete the same frame, so this respawn path can never fire
    // for it either.
    if (m_enemy2Enabled && m_testEnemy2.IsDestroyed() &&
        (m_wave1Stage == WaveStage::TorpedoShip ||
         ((m_wave2Stage == Wave2Stage::MiniWave1 ||
           m_wave2Stage == Wave2Stage::MiniWave2) && !m_w2M1T2Defeated)))
    {
        m_enemy2RespawnTimer -= dt;
        if (m_enemy2RespawnTimer <= 0.0f)
        {
            for (int attempt = 0; attempt < 10; ++attempt)
            {
                Vector2 pos;
                if (!TryFindEnemySpawnPos(m_camera.target, {}, pos))
                {
                    break;
                }
                if ((!m_testEnemy.IsDestroyed() &&
                     m_testEnemy.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_enemy2Frigate.IsDestroyed() &&
                     m_enemy2Frigate.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_enemy2Fighter.IsDestroyed() &&
                     m_enemy2Fighter.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST))
                {
                    continue;
                }
                m_testEnemy2.RespawnAt(pos);
                m_enemy2RespawnTimer = ENEMY_RESPAWN_DELAY;
                break;
            }
        }
    }
    else
    {
        m_enemy2RespawnTimer = ENEMY_RESPAWN_DELAY;
    }

    // Type 2 forms: Frigate + Fighter follow the same respawn rules.
    if (m_enemy2FrigateEnabled && m_enemy2Frigate.IsDestroyed())
    {
        m_enemy2FrigateRespawnTimer -= dt;
        if (m_enemy2FrigateRespawnTimer <= 0.0f)
        {
            for (int attempt = 0; attempt < 10; ++attempt)
            {
                Vector2 pos;
                if (!TryFindEnemySpawnPos(m_camera.target, {}, pos))
                {
                    break;
                }
                if ((!m_testEnemy.IsDestroyed() &&
                     m_testEnemy.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_testEnemy2.IsDestroyed() &&
                     m_testEnemy2.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_enemy2Fighter.IsDestroyed() &&
                     m_enemy2Fighter.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST))
                {
                    continue;
                }
                m_enemy2Frigate.RespawnAt(pos);
                m_enemy2FrigateRespawnTimer = ENEMY_RESPAWN_DELAY;
                break;
            }
        }
    }
    else
    {
        m_enemy2FrigateRespawnTimer = ENEMY_RESPAWN_DELAY;
    }

    // Type 2 Fighter: same Wave-2 retirement rule as the Frigate — a
    // genuine Mini-Wave-2 kill sets the flag and it never respawns again.
    if (m_enemy2FighterEnabled && m_enemy2Fighter.IsDestroyed() && !m_w2M2T2Defeated)
    {
        m_enemy2FighterRespawnTimer -= dt;
        if (m_enemy2FighterRespawnTimer <= 0.0f)
        {
            for (int attempt = 0; attempt < 10; ++attempt)
            {
                Vector2 pos;
                if (!TryFindEnemySpawnPos(m_camera.target, {}, pos))
                {
                    break;
                }
                if ((!m_testEnemy.IsDestroyed() &&
                     m_testEnemy.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_testEnemy2.IsDestroyed() &&
                     m_testEnemy2.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST) ||
                    (!m_enemy2Frigate.IsDestroyed() &&
                     m_enemy2Frigate.DistanceTo(pos) < ENEMY_SPAWN_MIN_ENEMY_DIST))
                {
                    continue;
                }
                m_enemy2Fighter.RespawnAt(pos);
                m_enemy2FighterRespawnTimer = ENEMY_RESPAWN_DELAY;
                break;
            }
        }
    }
    else
    {
        m_enemy2FighterRespawnTimer = ENEMY_RESPAWN_DELAY;
    }
}

// ----------------------------------------------------------------------------
// CenterPlayerOnScreen — wave-start reposition ONLY: drops the ship on the
// exact screen centre (the camera target IS the screen centre, and the
// camera keeps lerping onto the ship so the world does not jump) at the
// moment each wave's transition countdown ends. This is NOT a respawn:
// health, lives, score, weapons, abilities, and resources are all
// preserved — only m_position changes.
// ----------------------------------------------------------------------------
void Game::CenterPlayerOnScreen()
{
    m_player.m_position = m_camera.target;
}

// ----------------------------------------------------------------------------
// Wave Progression
// ----------------------------------------------------------------------------
// Wave 1 fields three enemies: the centered "WAVE 1" announcement runs
// first (no enemies on the field), then the Type 1 Fighter AND the Type 3
// Bomber spawn together — the Bomber fights independently of the ship
// sequence. The Type 2 Torpedo Ship is enabled and spawned via the normal
// in-view spawn path the same frame the Fighter's GENUINE defeat is
// confirmed — only a player-projectile killing blow sets the defeated
// flags (m_t1Defeated/m_t2Defeated/m_t3Defeated in CheckBulletEnemyHits).
// Environmental deaths (player rams, Bomber mutual destruction) award no
// score and never advance the stage: the victim respawns through the
// normal timers and the wave keeps waiting for the shooting kill.
// The wave completes only when all three flags are set — whichever order
// the kills happen in. While a stage is active its sequential enemy can
// never auto-respawn on a genuine kill — UpdateEnemyRespawns gates on the
// stage, and post-wave the defeated wave enemies stay retired.
// The Finishing stage exists precisely for that guarantee: once the
// Torpedo Ship is genuinely defeated the stage leaves TorpedoShip even
// while the Bomber still fights, so its respawn gate can never re-arm.
// Wave completion is the terminal Complete stage; Wave 2 is not implemented.
// ----------------------------------------------------------------------------
void Game::UpdateWave1(float dt)
{
    switch (m_wave1Stage)
    {
    case WaveStage::Announcement:
        // Centered "WAVE n" intro: the timer runs once (armed in the ctor,
        // never re-armed), then TWO enemies spawn through the normal in-view
        // spawn path: the Type 1 Fighter AND the Type 3 Bomber together.
        // Both placements must succeed in the same frame — if either fails
        // the whole transition retries next frame so the wave can never
        // start with only half its roster. The Bomber then fights
        // independently of the Fighter -> Torpedo Ship sequence.
        m_waveAnnouncementTimer -= dt;
        if (m_waveAnnouncementTimer <= 0.0f)
        {
            Vector2 pos, bomberPos;
            if (TryFindEnemySpawnPos(m_camera.target, {}, pos) &&
                TryFindEnemySpawnPos(m_camera.target, { pos }, bomberPos,
                                     BOMBER_SPAWN_ASTEROID_CLEARANCE))
            {
                m_wave1Stage = WaveStage::Fighter;
                CenterPlayerOnScreen(); // wave-start reposition, no respawn
                // The run-wide playtimer arms ONCE — on the first
                // gameplay frame of a fresh run. A Wave-1 death restart
                // re-enters this transition with the clock already
                // running, so it must NOT be zeroed again.
                if (!m_gameTimerRunning)
                {
                    m_gameTimerRunning = true;
                    m_gameTimer = 0.0f;
                }
                // Level-start snapshot for the 3-Life restart rule.
                m_levelStartScore = m_score;
                m_enemy1Enabled = true;
                m_testEnemy.RespawnAt(pos);   // full health, fresh AI state
                m_bomber.SetWaveBehavior(1); // camera-bounded + 6s bombs
                m_bomber.RespawnAt(bomberPos);  // full health, fresh timer
            }
        }
        break;

    case WaveStage::Fighter:
        // Only a player-projectile kill advances the wave — a ram or
        // mutual-destruction death leaves the flag clear, the stage stays,
        // and UpdateEnemyRespawns brings the Fighter back to be shot.
        if (m_t1Defeated)
        {
            // Spawn only when a valid in-view spot exists — otherwise retry
            // next frame rather than placing the ship off-screen. The
            // Bomber is unaffected: it keeps wandering and bombing.
            Vector2 pos;
            if (TryFindEnemySpawnPos(m_camera.target, {}, pos))
            {
                m_wave1Stage = WaveStage::TorpedoShip;
                m_enemy2Enabled = true;
                m_testEnemy2.SetWaveBehavior(1); // same easy pacing + sway
                m_testEnemy2.RespawnAt(pos);
            }
        }
        break;

    case WaveStage::TorpedoShip:
        // The T1 -> T2 sequence ends only on the Torpedo Ship's GENUINE
        // defeat. The wave itself is NOT complete until the
        // independently-fighting Bomber is also genuinely defeated —
        // whichever order the shooting kills happen in. Dropping to
        // Finishing (rather than waiting in TorpedoShip) is what keeps
        // the defeated Torpedo out of UpdateEnemyRespawns: that path is
        // gated on stage == TorpedoShip, so without the stage change a
        // killed Torpedo could never respawn — and a merely-destroyed one
        // still respawns here because the stage has NOT advanced.
        if (m_t2Defeated)
        {
            if (m_t3Defeated)
            {
                // Both down — retire the wave configuration so the Bomber's
                // normal post-wave respawn returns the classic world-
                // wanderer (wide roam bounds, 3.5s interval, 900px range).
                m_bomber.SetWaveBehavior(0);
                m_wave1Stage = WaveStage::Complete;
                // Wave-1 reward: genuine completion unlocks Shield E once.
                m_player.UnlockDirectionalShield();
                m_redeem.Open(1); // Front Shield card
            }
            else
            {
                m_wave1Stage = WaveStage::Finishing;
            }
        }
        break;

    case WaveStage::Finishing:
        // Only the Bomber remains — its GENUINE defeat ends Wave 1. A
        // non-player death keeps the stage alive while UpdateBomberRespawn
        // returns it to the fight with its bomb behavior intact.
        if (m_t3Defeated)
        {
            m_bomber.SetWaveBehavior(0);
            m_wave1Stage = WaveStage::Complete;
            // Wave-1 reward: genuine completion unlocks Shield E once.
            m_player.UnlockDirectionalShield();
            m_redeem.Open(1); // Front Shield card
        }
        break;

    case WaveStage::Complete:
        break;
    }
}

// ----------------------------------------------------------------------------
// Wave 2 Progression
// ----------------------------------------------------------------------------
// Wave 1 Complete arms the shared 3s preparation hold (the same
// m_respawnPrepTimer used after player respawns — enemies hold position,
// cannot attack, and deal no contact damage). When it expires, Mini-Wave 1
// spawns the Type 1 Fighter + Type 2 Torpedo Ship together with the Type 3
// Bomber re-tasked to Wave-2 pacing (camera bounds, 5s bomb cadence). Only
// when BOTH Mini-Wave-1 enemies are genuinely defeated does Mini-Wave 2
// spawn the Type 2 Fighter + Type 1 Frigate. Wave 2 completes only when all
// four mini-wave kills AND the Bomber's genuine defeat are registered —
// environmental deaths respawn through UpdateEnemyRespawns/UpdateBomberRespawn
// and never set the flags, exactly like Wave 1. No Wave 3 is implemented.
// ----------------------------------------------------------------------------
void Game::UpdateWave2(float dt)
{
    switch (m_wave2Stage)
    {
    case Wave2Stage::Inactive:
        if (m_wave1Stage == WaveStage::Complete)
        {
            m_wave2Stage = Wave2Stage::Prep;
            m_waveNumber = 2;              // intro text reads "WAVE 2"
            ArmWavePrepHold();
            // 3-Life snapshot: Wave 2's start score — a death here
            // discards only Wave-2 earnings on restart.
            m_levelStartScore = m_score;
        }
        break;

    case Wave2Stage::Prep:
        if (m_respawnPrepTimer <= 0.0f)
        {
            // Three simultaneous in-view placements must all succeed —
            // otherwise the whole transition retries next frame so Wave 2
            // can never start with half its roster.
            Vector2 pos1, pos2, bomberPos;
            if (TryFindEnemySpawnPos(m_camera.target, {}, pos1) &&
                TryFindEnemySpawnPos(m_camera.target, { pos1 }, pos2) &&
                TryFindEnemySpawnPos(m_camera.target, { pos1, pos2 },
                                     bomberPos, BOMBER_SPAWN_ASTEROID_CLEARANCE))
            {
                m_wave2Stage = Wave2Stage::MiniWave1;
                CenterPlayerOnScreen(); // wave-start reposition, no respawn

                // Mini-Wave 1: Type 1 Fighter + Type 2 Torpedo Ship.
                // Wave-2 profile: normal behavior dialed down slightly —
                // 0.9x movement speed and 1.3x fire interval.
                m_enemy1Enabled = true;
                m_testEnemy.SetWaveBehavior(2);
                m_testEnemy.UseWhiteHitFlash();
                m_testEnemy.RespawnAt(pos1);

                m_enemy2Enabled = true;
                m_testEnemy2.SetWaveBehavior(2);
                m_testEnemy2.UseWhiteHitFlash();
                m_testEnemy2.RespawnAt(pos2);

                // Type 3: same ship, Wave-2 cadence (5s bombs). It is
                // repositioned into view once here and then fights
                // independently through both mini-waves.
                m_bomber.SetWaveBehavior(2);
                m_bomber.UseWhiteHitFlash();
                m_bomber.RespawnAt(bomberPos);
            }
        }
        break;

    case Wave2Stage::MiniWave1:
        // Both enemies must be GENUINELY defeated — environmental deaths
        // leave the flags clear and the stage waits while they respawn.
        // Once both are down a fixed 2s hold runs before Mini-Wave 2
        // spawns: the player keeps fighting the Bomber, lives/health and
        // the wave timer are untouched.
        if (m_w2M1T1Defeated && m_w2M1T2Defeated)
        {
            if (m_w2MiniDelayTimer < 0.0f)
            {
                m_w2MiniDelayTimer = WAVE2_MINI_DELAY; // arm the hold
            }
            else if (m_w2MiniDelayTimer > 0.0f)
            {
                m_w2MiniDelayTimer -= dt;
            }
            if (m_w2MiniDelayTimer <= 0.0f)
            {
                Vector2 pos1, pos2;
                if (TryFindEnemySpawnPos(m_camera.target, {}, pos1) &&
                    TryFindEnemySpawnPos(m_camera.target, { pos1 }, pos2))
                {
                    m_w2MiniDelayTimer = -1.0f; // disarm — stage moves on
                    m_wave2Stage = Wave2Stage::MiniWave2;

                    // Mini-Wave 2: Type 2 Fighter + Type 1 Frigate.
                    m_enemy2FighterEnabled = true;
                    m_enemy2Fighter.SetWaveBehavior(2);
                    m_enemy2Fighter.UseWhiteHitFlash();
                    m_enemy2Fighter.RespawnAt(pos1);

                    m_frigateEnabled = true;
                    m_frigate.SetWaveBehavior(2);
                    m_frigate.UseWhiteHitFlash();
                    m_frigate.RespawnAt(pos2);
                }
            }
        }
        break;

    case Wave2Stage::MiniWave2:
        if (m_w2M2T1Defeated && m_w2M2T2Defeated && m_w2T3Defeated)
        {
            m_bomber.SetWaveBehavior(0); // back to the sandbox wanderer
            m_wave2Stage = Wave2Stage::Complete;
            // Wave-2 rewards: genuine completion unlocks Weapon 5 and
            // the Acceleration Bar for the rest of THIS session only —
            // the registry holds no disk state, so a new session starts
            // locked again. The stage transition runs exactly once per
            // session, so the banner can never repeat within the same
            // completion event. Player reads the same registry to gate
            // the acceleration mechanic.
            m_unlocks.Unlock(SessionReward::Weapon5);
            m_unlocks.Unlock(SessionReward::AccelerationBar);
            m_redeem.Open(2); // Rocket + Acceleration cards
        }
        break;

    case Wave2Stage::Complete:
        break;
    }
}

// ----------------------------------------------------------------------------
// Wave 3 Progression
// ----------------------------------------------------------------------------
// Inactive -> Prep when Wave 2 completes (shared 3s hold + "WAVE 3" intro).
// Prep -> Active spawns BOTH Type 3 bombers and parks the post-wave sandbox
// roster so Wave 3 fields exactly its own twelve combatants. Active runs
// the spawn director (random groups of 2-3, max 4 Type 1/2 alive) until
// all ten are introduced; completion needs 5 genuine T1 + 5 genuine T2
// kills plus both bombers' FINAL genuine kills — early bomber kills
// respawn and never count. No Wave 4 is implemented.
// ----------------------------------------------------------------------------
void Game::UpdateWave3(float dt)
{
    switch (m_wave3Stage)
    {
    case Wave3Stage::Inactive:
        if (m_wave2Stage == Wave2Stage::Complete)
        {
            m_wave3Stage = Wave3Stage::Prep;
            m_waveNumber = 3;                  // intro text reads "WAVE 3"
            ArmWavePrepHold();
            m_levelStartScore = m_score;
            BuildW3Roster();
        }
        break;

    case Wave3Stage::Prep:
        if (m_respawnPrepTimer <= 0.0f)
        {
            // Both bombers must find in-view spots in the same frame —
            // otherwise the transition retries next frame.
            Vector2 envPos, tgtPos;
            if (TryFindEnemySpawnPos(m_camera.target, {}, envPos) &&
                TryFindEnemySpawnPos(m_camera.target, { envPos }, tgtPos))
            {
                m_bomber.SetWaveBehavior(3);  // environmental: 4s random bombs
                m_bomber.UseWhiteHitFlash();
                m_bomber.RespawnAt(envPos);

                m_bomber2.SetWaveBehavior(4); // targeted: 3-bomb seq / 6s
                m_bomber2.UseWhiteHitFlash();
                m_bomber2.RespawnAt(tgtPos);

                // Park the post-wave sandbox roster — Wave 3 fields only
                // its own ten Type 1/2 + two Type 3. Re-enabled at Complete.
                m_enemy1Enabled = false;
                m_frigateEnabled = false;
                m_torpedoEnabled = false;
                m_enemy2Enabled = false;
                m_enemy2FrigateEnabled = false;
                m_enemy2FighterEnabled = false;

                m_wave3Stage = Wave3Stage::Active;
                CenterPlayerOnScreen(); // wave-start reposition, no respawn
                m_w3MiniWave = 0;      // first mini-wave (2 enemies)
                m_w3SpawnClock = 0.0f;
            }
        }
        break;

    case Wave3Stage::Active:
        // All twelve required genuine kills — the bomber flags can only
        // have been set after the ten Type 1/2 kills (see bullet dispatch).
        if (m_w3T1Kills >= W3_T1_REQUIRED && m_w3T2Kills >= W3_T2_REQUIRED &&
            m_w3T3EnvDefeated && m_w3T3TgtDefeated)
        {
            m_bomber.SetWaveBehavior(0);
            m_bomber2.SetWaveBehavior(0);
            m_enemy1Enabled = true;
            m_frigateEnabled = true;
            m_torpedoEnabled = true;
            m_enemy2Enabled = true;
            m_enemy2FrigateEnabled = true;
            m_enemy2FighterEnabled = true;
            m_wave3Stage = Wave3Stage::Complete;
            m_redeem.Open(3); // Damage Booster + Energy Wave cards
        }
        break;

    case Wave3Stage::Complete:
        break;
    }
}

// ----------------------------------------------------------------------------
// BuildW3Roster — Wave-3 entry point: resets Wave-3 progress, then runs the
// shared roster construction (identical composition rules for both waves).
// ----------------------------------------------------------------------------
void Game::BuildW3Roster()
{
    m_w3T1Kills = 0;
    m_w3T2Kills = 0;
    m_w3T3EnvDefeated = m_w3T3TgtDefeated = false;
    m_w3T3EnvScored = m_w3T3TgtScored = false;
    m_w3T3EnvRespawnTimer = m_w3T3TgtRespawnTimer = -1.0f;
    static const int kMiniWaveSizes[4] = { 2, 2, 3, 3 };
    BuildWaveRoster(m_w3Roster, W3_T1_REQUIRED, W3_T2_REQUIRED,
                    kMiniWaveSizes, 4);
}

// ----------------------------------------------------------------------------
// BuildWaveRoster — the shared roster construction used by Waves 3 and 4.
// t1Count/t2Count give the per-type enemy totals; miniWaveSizes[4] gives
// the four-phase grouping (must sum to t1Count + t2Count). Every one of
// the three forms per type appears at least once; remaining slots are
// random. Forms are shuffled into the roster, then the roster is shuffled
// again so arrival order is fully random. Members of each mini-wave
// arrive W3_MEMBER_GAP apart on that mini-wave's own clock.
// ----------------------------------------------------------------------------
void Game::BuildWaveRoster(std::vector<W3EnemySlot>& roster,
                           int t1Count, int t2Count,
                           const int* miniWaveSizes, int miniWaveCount)
{
    roster.clear();

    // Forms for one type: all three variants once, then random fills.
    auto pickForms = [](int count)
    {
        std::vector<int> forms = { 0, 1, 2 };
        while (static_cast<int>(forms.size()) < count)
        {
            forms.push_back(GetRandomValue(0, 2));
        }
        for (int i = count - 1; i > 0; --i)
        {
            const int j = GetRandomValue(0, i);
            std::swap(forms[i], forms[j]);
        }
        return forms;
    };
    const std::vector<int> t1Forms = pickForms(t1Count);
    const std::vector<int> t2Forms = pickForms(t2Count);

    for (int i = 0; i < t1Count; ++i)
    {
        W3EnemySlot s{};
        s.type = 1;
        s.form = t1Forms[i];
        s.t1 = std::make_unique<Enemy>(Vector2{ 0.0f, 0.0f }, 20.0f, 0.0f, s.form);
        roster.push_back(std::move(s));
    }
    for (int i = 0; i < t2Count; ++i)
    {
        W3EnemySlot s{};
        s.type = 2;
        s.form = t2Forms[i];
        s.t2 = std::make_unique<EnemyInterceptor>(Vector2{ 0.0f, 0.0f },
                                                20.0f, 0.0f, s.form);
        roster.push_back(std::move(s));
    }
    // Shuffle arrival order — types and forms interleave randomly.
    for (int i = static_cast<int>(roster.size()) - 1; i > 0; --i)
    {
        const int j = GetRandomValue(0, i);
        std::swap(roster[i], roster[j]);
    }

    // Fixed mini-wave structure: the shuffled roster is dealt into the
    // four phases given by miniWaveSizes. Within each mini-wave, members
    // arrive W3_MEMBER_GAP apart on that mini-wave's own clock.
    int idx = 0;
    for (int mw = 0; mw < miniWaveCount; ++mw)
    {
        for (int m = 0; m < miniWaveSizes[mw]; ++m, ++idx)
        {
            W3EnemySlot& s = roster[idx];
            s.miniWave = mw;
            s.spawnDelay = static_cast<float>(m) * W3_MEMBER_GAP;
            s.state = 0;          // pending
            s.respawnTimer = -1.0f;
            s.counted = false;
        }
    }
}

// ----------------------------------------------------------------------------
// UpdateW3Spawns — the mini-wave spawn controller
// Wave 3 runs four sequential phases of 2, 2, 3, 3 enemies. The next
// mini-wave begins ONLY after every member of the current one has been
// GENUINELY defeated (state 2 — set exclusively by player-projectile
// kills). Environmental deaths keep state 1 and respawn through
// UpdateW3Respawns, so they can never advance the wave. Pending members
// spawn with W3_MEMBER_GAP stagger on the mini-wave's own clock, still
// capped at W3_MAX_ACTIVE live Type 1/2 enemies — overdue members simply
// wait for a free slot and are never skipped or duplicated.
// ----------------------------------------------------------------------------
void Game::UpdateW3Spawns(float dt)
{
    UpdateSpawnDirector(dt, m_w3Roster, m_w3MiniWave, m_w3SpawnClock, 3, 4);
}

// ----------------------------------------------------------------------------
// UpdateSpawnDirector — the shared mini-wave spawn controller for Waves 3
// and 4. Four sequential phases of 2, 2, 3, 3 enemies. The next mini-wave
// begins ONLY after every member of the current one has been GENUINELY
// defeated (state 2 — set exclusively by player-projectile kills).
// Environmental deaths keep state 1 and respawn through the roster
// respawn pass, so they can never advance the wave. Pending members spawn
// with W3_MEMBER_GAP stagger on the mini-wave's own clock, still capped at
// W3_MAX_ACTIVE live Type 1/2 enemies — overdue members simply wait for a
// free slot and are never skipped or duplicated.
// ----------------------------------------------------------------------------
void Game::UpdateSpawnDirector(float dt, std::vector<W3EnemySlot>& roster,
                               int& miniWave, float& spawnClock,
                               int waveLevel, int miniWaveCount,
                               int levelStep, const Vector2* viewCenter)
{
    // Spawn anchor: waves 3-5 pass nullptr and keep the camera view;
    // the Final Round passes a point behind the boss instead.
    const Vector2 center = viewCenter ? *viewCenter : m_camera.target;
    spawnClock += dt;

    // Advance past every cleared mini-wave (normally just one per frame,
    // but a cleared wave chain collapses correctly if several finished).
    auto miniWaveCleared = [&](int mw)
    {
        for (const W3EnemySlot& s : roster)
        {
            if (s.miniWave == mw && s.state != 2) return false;
        }
        return true;
    };
    while (miniWave < miniWaveCount && miniWaveCleared(miniWave))
    {
        ++miniWave;
        spawnClock = 0.0f; // each mini-wave gets its own arrival clock
    }
    if (miniWave >= miniWaveCount)
    {
        return; // every roster member introduced and genuinely defeated
    }

    // Live positions every new arrival must avoid (roster + both bombers;
    // a destroyed bomber is skipped automatically).
    std::vector<Vector2> live;
    auto addLive = [&](const auto& e, bool on)
    {
        if (on && !e.IsDestroyed()) live.push_back(e.position);
    };
    for (const W3EnemySlot& s : roster)
    {
        if (s.state == 1)
        {
            if (s.t1) addLive(*s.t1, true);
            else if (s.t2) addLive(*s.t2, true);
        }
    }
    addLive(m_bomber,  true);
    addLive(m_bomber2, true);

    int active = 0;
    for (const W3EnemySlot& s : roster)
    {
        if (s.state == 1)
        {
            const bool alive = (s.t1 && !s.t1->IsDestroyed()) ||
                               (s.t2 && !s.t2->IsDestroyed());
            if (alive) ++active;
        }
    }

    for (W3EnemySlot& s : roster)
    {
        if (s.state != 0 || s.miniWave != miniWave ||
            spawnClock < s.spawnDelay || active >= W3_MAX_ACTIVE)
        {
            continue;
        }
        Vector2 pos;
        if (!TryFindEnemySpawnPos(center, live, pos))
        {
            continue; // no valid spot this frame — retry next frame
        }
        // levelStep ramps the per-mini-wave difficulty profile (Final
        // Round only — Waves 3-5 pass 0 and keep their fixed level).
        const int memberLevel = waveLevel + levelStep * s.miniWave;
        if (s.t1)
        {
            s.t1->SetWaveBehavior(memberLevel); // per-wave pacing profile
            s.t1->UseWhiteHitFlash();         // (W3: 3, W4: 6)
            s.t1->RespawnAt(pos);
        }
        else
        {
            s.t2->SetWaveBehavior(memberLevel);
            s.t2->UseWhiteHitFlash();
            s.t2->RespawnAt(pos);
        }
        s.state = 1;
        s.respawnTimer = -1.0f;
        live.push_back(pos);
        ++active;
    }
}

// ----------------------------------------------------------------------------
// UpdateW3Enemies — roster AI updates + projectile fire
// Same Update signature and fire helpers as the fixed enemies; projectile
// visuals/speeds/damage are dispatched per form exactly like Waves 1/2.
// ----------------------------------------------------------------------------
void Game::UpdateW3Enemies(float dt)
{
    UpdateRosterEnemies(dt, m_w3Roster);
}

// ----------------------------------------------------------------------------
// UpdateRosterEnemies — shared roster AI updates + projectile fire for
// Waves 3 and 4. Same Update signature and fire helpers as the fixed
// enemies; projectile visuals/speeds/damage are dispatched per form
// exactly like Waves 1/2.
// ----------------------------------------------------------------------------
void Game::UpdateRosterEnemies(float dt, std::vector<W3EnemySlot>& roster,
                               float projDamageScale)
{
    const Vector2 playerFacing = { std::cos(m_player.m_rotation),
                                   std::sin(m_player.m_rotation) };

    // Nearest-live-sibling for separation steering. Same convention as
    // the fixed enemies: separation only considers members of the SAME
    // type family — never cross-type enemies and never the bombers.
    // Considering all twelve combatants let the nearest-candidate flip
    // between frames (and let the huge bombers drag small ships around),
    // which read as jitter; same-family-only keeps the steering target
    // stable exactly like Waves 1/2.
    auto nearestOther = [&](const W3EnemySlot& self, Vector2 selfPos,
                            Vector2& outPos) -> bool
    {
        float best = 1.0e9f;
        bool found = false;
        outPos = { 0.0f, 0.0f };
        auto consider = [&](Vector2 p)
        {
            const float d = std::hypot(p.x - selfPos.x, p.y - selfPos.y);
            if (d < best) { best = d; outPos = p; found = true; }
        };
        for (const W3EnemySlot& o : roster)
        {
            if (&o == &self || o.state != 1 || o.type != self.type) continue;
            if (o.t1 && !o.t1->IsDestroyed())      consider(o.t1->position);
            else if (o.t2 && !o.t2->IsDestroyed()) consider(o.t2->position);
        }
        return found;
    };

    for (W3EnemySlot& s : roster)
    {
        if (s.state != 1) continue;

        Vector2 selfPos, sepTarget{ 0.0f, 0.0f };
        bool sepActive = false;
        if (s.t1 && !s.t1->IsDestroyed())
        {
            selfPos = s.t1->position;
            sepActive = nearestOther(s, selfPos, sepTarget);
            s.t1->Update(dt, m_player.m_position, playerFacing,
                         m_player.m_velocity, m_camera,
                         WORLD_EXTENT, WORLD_EXTENT,
                         m_player.m_isAccelerating, m_player.m_isDead,
                         sepTarget, sepActive);
            if (s.t1->m_shotRequested)
            {
                s.t1->m_shotRequested = false;
                if (s.form == 1)
                {
                    FireEnemyProjectile(*s.t1, &m_projSkinFrigate,
                                        &m_impactSkinFrigate, FRIGATE_PROJ_SPEED,
                                        FRIGATE_PROJ_DAMAGE * projDamageScale,
                                        FRIGATE_PROJ_COLOR, 0.0f);
                }
                else if (s.form == 2)
                {
                    FireEnemyProjectile(*s.t1, &m_projSkinTorpedo,
                                        &m_impactSkinTorpedo, TORPEDO_PROJ_SPEED,
                                        TORPEDO_PROJ_DAMAGE * projDamageScale,
                                        TORPEDO_PROJ_COLOR,
                                        TORPEDO_SECOND_SHOT_DELAY);
                }
                else
                {
                    FireEnemyProjectile(*s.t1, &m_projSkinType1,
                                        &m_impactSkinType1, ENEMY_PROJ_SPEED,
                                        ENEMY1_PROJ_DAMAGE * projDamageScale,
                                        ENEMY1_PROJ_COLOR, 0.0f);
                }
            }
        }
        else if (s.t2 && !s.t2->IsDestroyed())
        {
            selfPos = s.t2->position;
            sepActive = nearestOther(s, selfPos, sepTarget);
            s.t2->Update(dt, m_player.m_position, playerFacing,
                         m_player.m_velocity, m_camera,
                         WORLD_EXTENT, WORLD_EXTENT,
                         m_player.m_isAccelerating, m_player.m_isDead,
                         sepTarget, sepActive);
            if (s.t2->m_shotRequested)
            {
                s.t2->m_shotRequested = false;
                if (s.form == 1)
                {
                    FireInterceptorProjectile(*s.t2, &m_projSkinT2Frigate,
                                              &m_impactSkinT2Frigate,
                                              T2FRIGATE_PROJ_SPEED,
                                              T2FRIGATE_PROJ_DAMAGE * projDamageScale,
                                              T2FRIGATE_PROJ_COLOR, T2FRIGATE_BURST_COUNT);
                }
                else if (s.form == 2)
                {
                    FireInterceptorProjectile(*s.t2, &m_projSkinT2Fighter,
                                              &m_impactSkinT2Fighter,
                                              T2FIGHTER_PROJ_SPEED,
                                              T2FIGHTER_PROJ_DAMAGE * projDamageScale,
                                              T2FIGHTER_PROJ_COLOR, 1);
                }
                else
                {
                    FireInterceptorProjectile(*s.t2, &m_projSkinType2,
                                              &m_impactSkinType2,
                                              ENEMY2_PROJ_SPEED,
                                              ENEMY2_PROJ_DAMAGE * projDamageScale,
                                              ENEMY2_PROJ_COLOR, 1);
                }
            }
        }
    }
}

// ----------------------------------------------------------------------------
// UpdateW3Bombers — both Type 3 bombers + their bomb launches
// m_bomber's Update already runs through the shared BomberActive path;
// here it gets its Wave-3 environmental launches (random in-view target,
// 2s fuse). m_bomber2 gets its own Update (same wander rules, asteroid +
// roster avoidance) and targeted launches (player position at launch,
// 2s fuse). The two schedules are fully independent.
// ----------------------------------------------------------------------------
void Game::UpdateW3Bombers(float dt)
{
    // Targeted bomber Update with the same hazard-avoidance hint the
    // environmental bomber receives (asteroids + roster + m_bomber).
    Vector2 avoid = { 0.0f, 0.0f };
    if (!m_bomber2.IsDestroyed())
    {
        for (const Asteroid& asteroid : m_asteroids)
        {
            if (!asteroid.IsDestroyed())
            {
                AccumulateBomberAvoidance(avoid, m_bomber2.position,
                                          m_bomber2.radius, asteroid.position,
                                          asteroid.collisionRadius);
            }
        }
        for (const W3EnemySlot& s : m_w3Roster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())
            {
                AccumulateBomberAvoidance(avoid, m_bomber2.position,
                                          m_bomber2.radius, s.t1->position,
                                          s.t1->radius);
            }
            else if (s.t2 && !s.t2->IsDestroyed())
            {
                AccumulateBomberAvoidance(avoid, m_bomber2.position,
                                          m_bomber2.radius, s.t2->position,
                                          s.t2->radius);
            }
        }
        if (!m_bomber.IsDestroyed())
        {
            AccumulateBomberAvoidance(avoid, m_bomber2.position,
                                      m_bomber2.radius, m_bomber.position,
                                      m_bomber.radius);
        }
        const float avoidLen = std::hypot(avoid.x, avoid.y);
        if (avoidLen > BOMBER_AVOID_VECTOR_MAX && avoidLen > 0.0001f)
        {
            const float sc = BOMBER_AVOID_VECTOR_MAX / avoidLen;
            avoid.x *= sc;
            avoid.y *= sc;
        }
        m_bomber2.Update(dt, m_player.m_position, m_camera,
                         WORLD_EXTENT, WORLD_EXTENT, m_player.m_isDead, avoid);
    }

    // Environmental Bomber launch: random target anywhere in the visible
    // area — deliberately NOT the player's position.
    if (!m_bomber.IsDestroyed() && m_bomber.m_bombRequested)
    {
        m_bomber.m_bombRequested = false;
        const float halfViewW = m_camera.offset.x / m_camera.zoom;
        const float halfViewH = m_camera.offset.y / m_camera.zoom;
        const float rx = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
        const float ry = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
        const Vector2 target = {
            m_camera.target.x - halfViewW + rx * halfViewW * 2.0f,
            m_camera.target.y - halfViewH + ry * halfViewH * 2.0f };
        m_bombs.emplace_back(m_bomber.position, target, BOMB_SPEED,
                             ENEMY3_W3_BOMB_AIRTIME);
    }

    // Targeted Bomber launch: the player's position at THIS launch moment.
    // Bomb trajectory locks on construction — no tracking, no homing.
    if (!m_bomber2.IsDestroyed() && m_bomber2.m_bombRequested)
    {
        m_bomber2.m_bombRequested = false;
        const Vector2 target = {
            std::max(-WORLD_EXTENT, std::min(m_player.m_position.x, WORLD_EXTENT)),
            std::max(-WORLD_EXTENT, std::min(m_player.m_position.y, WORLD_EXTENT)) };
        m_bombs.emplace_back(m_bomber2.position, target, BOMB_SPEED,
                             ENEMY3_W3_BOMB_AIRTIME);
    }
}

// ----------------------------------------------------------------------------
// UpdateW3Respawns — environmental-death respawns for the whole roster
// A destroyed-but-not-defeated enemy returns in-view after
// ENEMY_RESPAWN_DELAY with its accumulated player damage preserved
// (RespawnAt keeps m_health unless a genuine kill zeroed it — and genuine
// kills set state = Defeated, so they can never reach this path).
// Both bombers follow the same rule: ANY death during Wave 3 respawns —
// early genuine kills included; only the post-ten kill is final.
// ----------------------------------------------------------------------------
void Game::UpdateW3Respawns(float dt)
{
    UpdateRosterRespawns(dt, m_w3Roster);

    // Both bombers: same in-view respawn, BOMBER_RESPAWN_DELAY cadence.
    // ANY death during Wave 3 respawns — early genuine kills included;
    // only the post-ten kill is final.
    auto bomberRespawn = [&](EnemyBomber& bomber, float& timer)
    {
        if (!bomber.IsDestroyed())
        {
            timer = -1.0f;
            return;
        }
        if (timer < 0.0f)
        {
            timer = BOMBER_RESPAWN_DELAY;
            return;
        }
        timer -= dt;
        if (timer <= 0.0f)
        {
            std::vector<Vector2> avoid;
            for (const W3EnemySlot& s : m_w3Roster)
            {
                if (s.state != 1) continue;
                if (s.t1 && !s.t1->IsDestroyed())      avoid.push_back(s.t1->position);
                else if (s.t2 && !s.t2->IsDestroyed()) avoid.push_back(s.t2->position);
            }
            const EnemyBomber& other = (&bomber == &m_bomber) ? m_bomber2 : m_bomber;
            if (!other.IsDestroyed()) avoid.push_back(other.position);
            Vector2 pos;
            if (TryFindEnemySpawnPos(m_camera.target, avoid, pos))
            {
                bomber.RespawnAt(pos);
            }
            timer = -1.0f;
        }
    };
    bomberRespawn(m_bomber,  m_w3T3EnvRespawnTimer);
    bomberRespawn(m_bomber2, m_w3T3TgtRespawnTimer);
}

// ----------------------------------------------------------------------------
// UpdateRosterRespawns — shared environmental-death respawns for the
// roster enemies of Waves 3 and 4. A destroyed-but-not-defeated enemy
// returns in-view after ENEMY_RESPAWN_DELAY with its accumulated player
// damage preserved (RespawnAt keeps m_health unless a genuine kill
// zeroed it — and genuine kills set state = Defeated, so they can never
// reach this path). Bomber respawns are wave-specific and handled by the
// callers.
// ----------------------------------------------------------------------------
void Game::UpdateRosterRespawns(float dt, std::vector<W3EnemySlot>& roster)
{
    // Live positions new arrivals must avoid.
    std::vector<Vector2> live;
    for (const W3EnemySlot& s : roster)
    {
        if (s.state == 1)
        {
            if (s.t1 && !s.t1->IsDestroyed())      live.push_back(s.t1->position);
            else if (s.t2 && !s.t2->IsDestroyed()) live.push_back(s.t2->position);
        }
    }
    if (!m_bomber.IsDestroyed())  live.push_back(m_bomber.position);
    if (!m_bomber2.IsDestroyed()) live.push_back(m_bomber2.position);

    auto withEnemy = [](W3EnemySlot& s, auto&& fn)
    {
        if (s.t1) fn(*s.t1); else fn(*s.t2);
    };

    for (W3EnemySlot& s : roster)
    {
        if (s.state != 1) continue;
        bool destroyed = false;
        withEnemy(s, [&](auto& enemy) { destroyed = enemy.IsDestroyed(); });
        if (!destroyed)
        {
            s.respawnTimer = -1.0f;
            continue;
        }
        if (s.respawnTimer < 0.0f)
        {
            s.respawnTimer = ENEMY_RESPAWN_DELAY;
            continue;
        }
        s.respawnTimer -= dt;
        if (s.respawnTimer <= 0.0f)
        {
            Vector2 pos;
            if (TryFindEnemySpawnPos(m_camera.target, live, pos))
            {
                withEnemy(s, [&](auto& enemy) { enemy.RespawnAt(pos); });
                live.push_back(pos);
            }
            s.respawnTimer = -1.0f;
        }
    }
}

// ----------------------------------------------------------------------------
// Wave-4 special abilities: Damage Booster + Energy Wave stones.
// Everything here is gated on Wave4Stage::Active — stones cannot spawn,
// drop, be collected, or trigger Q outside Wave 4, and Waves 1-3 never
// see this code path. Player death resets the boost timer and the whole
// Energy charge immediately (charge is never preserved across a death).
// ----------------------------------------------------------------------------
void Game::UpdateWave4Stones(float dt)
{
    // Death wipes both abilities instantly, whatever the wave stage.
    if (m_player.m_isDead)
    {
        m_damageBoostTimer = 0.0f;
        m_energyWaveCharge = 0;
        m_energyWaveCharging = false;
        m_energyWaveChargeRadius = 0.0f;
        return;
    }
    // Ability timers decay whenever they hold time — including after
    // Wave 4 ends, so a boost carried into Wave 5 still expires instead
    // of freezing (the timer is always 0 before Wave 4, so earlier waves
    // are unaffected).
    if (m_damageBoostTimer > 0.0f)
    {
        m_damageBoostTimer -= dt;
        if (m_damageBoostTimer < 0.0f) m_damageBoostTimer = 0.0f;
    }
    if (m_energyWaveFxTimer > 0.0f)
    {
        m_energyWaveFxTimer -= dt;
    }
    // Live during Wave 4, Wave 5, AND the Final Round: the session
    // unlocks persist for the whole run, so stones keep spawning,
    // dropping, aging, and charging through the boss fight too. Prep and
    // intro holds stay excluded exactly as before, and the inner
    // IsUnlocked gates keep pre-Wave-4 play inert.
    const bool stonesLive =
        m_wave4Stage == Wave4Stage::Active ||
        m_wave5Stage == Wave5Stage::Active ||
        m_finalRoundStage == FinalRoundStage::Intro ||
        m_finalRoundStage == FinalRoundStage::Active;
    if (!stonesLive)
    {
        return;
    }

    // --- Energy Stone: moderate-rate arena spawns, capped concurrency ---
    m_w4StoneSpawnTimer -= dt;
    if (m_w4StoneSpawnTimer <= 0.0f)
    {
        int arenaStones = 0;
        for (const Wave4Stone& s : m_w4Stones)
        {
            if (s.kind == Wave4StoneKind::Energy) ++arenaStones;
        }
        if (arenaStones < W4_MAX_ARENA_STONES &&
            m_unlocks.IsUnlocked(SessionReward::EnergyWave))
        {
            TrySpawnArenaStone();
        }
        m_w4StoneSpawnTimer = W4_ARENA_SPAWN_INTERVAL;
    }

    // --- Age stones, collect on touch, erase expired/collected -----------
    for (auto it = m_w4Stones.begin(); it != m_w4Stones.end(); )
    {
        it->Update(dt);

        // Magnet Stone effect (Final Round): same reel-in as healing
        // stones — attracted stones cannot expire mid-flight and are
        // redeemed by the normal Overlaps path below on arrival.
        if (m_magnetTimer > 0.0f)
        {
            ApplyMagnetPull(it->position, dt);
        }
        else if (it->IsExpired())
        {
            it = m_w4Stones.erase(it);
            continue;
        }

        if (it->Overlaps(m_player.m_position, SHIP_COLLISION_RADIUS))
        {
            if (it->kind == Wave4StoneKind::DamageBooster)
            {
                // Recollection EXTENDS by another full duration — the
                // multiplier itself never stacks past x2.
                m_damageBoostTimer += W4_DAMAGE_BOOST_TIME;
                m_player.PlayHealingStoneSounds();
            }
            else
            {
                // +1 charge, hard-capped: a full bar simply stays full.
                if (m_energyWaveCharge < W4_ENERGY_MAX_CHARGE)
                {
                    ++m_energyWaveCharge;
                }
                m_player.PlayHealingStoneSounds();
            }
            SpawnStoneCollectEffect(it->position);
            it = m_w4Stones.erase(it);
            continue;
        }

        ++it;
    }

    // --- Damage Booster drops: once per enemy death, rolled per event --
    if (m_unlocks.IsUnlocked(SessionReward::DamageStones))
    {
        auto bomberEdge = [&](EnemyBomber& b, bool& wasAlive)
        {
            const bool alive = !b.IsDestroyed();
            if (wasAlive && !alive)
            {
                MaybeDropStone(b.position, Wave4StoneKind::DamageBooster,
                               W4_DEATH_DROP_CHANCE);
            }
            wasAlive = alive;
        };
        // Each wave tracks only its own roster/bombers — the shared
        // m_bomber gets a separate alive-edge flag per stage so a death
        // in one wave can never double-drop through the other's tracker.
        if (m_wave4Stage == Wave4Stage::Active)
        {
            for (size_t i = 0; i < m_w4Roster.size() && i < m_w4DropWasAlive.size(); ++i)
            {
                W3EnemySlot& s = m_w4Roster[i];
                bool alive = false;
                Vector2 pos{ 0.0f, 0.0f };
                if (s.state == 1)
                {
                    if (s.t1 && !s.t1->IsDestroyed())      { alive = true; pos = s.t1->position; }
                    else if (s.t2 && !s.t2->IsDestroyed()) { alive = true; pos = s.t2->position; }
                }
                if (m_w4DropWasAlive[i] && !alive)
                {
                    MaybeDropStone(pos, Wave4StoneKind::DamageBooster,
                                   W4_DEATH_DROP_CHANCE);
                }
                m_w4DropWasAlive[i] = alive ? 1 : 0;
            }
            bomberEdge(m_bomber,  m_w4T3WasAlive);
            bomberEdge(m_bomber2, m_w4T3bWasAlive);
        }
        if (m_wave5Stage == Wave5Stage::Active)
        {
            for (size_t i = 0; i < m_w5Roster.size() && i < m_w5DropWasAlive.size(); ++i)
            {
                W3EnemySlot& s = m_w5Roster[i];
                bool alive = false;
                Vector2 pos{ 0.0f, 0.0f };
                if (s.state == 1)
                {
                    if (s.t1 && !s.t1->IsDestroyed())      { alive = true; pos = s.t1->position; }
                    else if (s.t2 && !s.t2->IsDestroyed()) { alive = true; pos = s.t2->position; }
                }
                if (m_w5DropWasAlive[i] && !alive)
                {
                    MaybeDropStone(pos, Wave4StoneKind::DamageBooster,
                                   W4_DEATH_DROP_CHANCE);
                }
                m_w5DropWasAlive[i] = alive ? 1 : 0;
            }
            // Wave 5 fields ONE tactical bomber (m_bomber at wave level 5);
            // m_bomber2 is parked and never tracked here.
            bomberEdge(m_bomber, m_w5T3WasAlive);
        }
        // Final Round: same death-edge drop tracking for the boss roster
        // and its single Type 3 (m_bomber2 is parked and untracked).
        if (m_finalRoundStage == FinalRoundStage::Intro ||
            m_finalRoundStage == FinalRoundStage::Active)
        {
            for (size_t i = 0; i < m_bossRoster.size() && i < m_bossDropWasAlive.size(); ++i)
            {
                W3EnemySlot& s = m_bossRoster[i];
                bool alive = false;
                Vector2 pos{ 0.0f, 0.0f };
                if (s.state == 1)
                {
                    if (s.t1 && !s.t1->IsDestroyed())      { alive = true; pos = s.t1->position; }
                    else if (s.t2 && !s.t2->IsDestroyed()) { alive = true; pos = s.t2->position; }
                }
                if (m_bossDropWasAlive[i] && !alive)
                {
                    MaybeDropStone(pos, Wave4StoneKind::DamageBooster,
                                   W4_DEATH_DROP_CHANCE);
                }
                m_bossDropWasAlive[i] = alive ? 1 : 0;
            }
            bomberEdge(m_bomber, m_bossT3WasAlive);
        }
    }

    // --- Q hold-to-charge: at a full 10/10 bar, holding Q grows a ring
    // around the ship; reaching MAX radius fires the wave automatically.
    // Releasing Q early cancels WITHOUT consuming the charge. IsKeyDown
    // is level-triggered, so holding never re-arms the sequence.
    const bool canCharge = m_energyWaveCharge >= W4_ENERGY_MAX_CHARGE &&
                           m_unlocks.IsUnlocked(SessionReward::EnergyWave);
    if (m_energyWaveCharging)
    {
        if (!canCharge || !IsKeyDown(KEY_Q))
        {
            m_energyWaveCharging = false;
            m_energyWaveChargeRadius = 0.0f;
        }
        else
        {
            m_energyWaveChargeRadius += W4_CHARGE_GROW_SPEED * dt;
            if (m_energyWaveChargeRadius >= W4_CHARGE_MAX_RADIUS)
            {
                m_energyWaveCharging = false;
                m_energyWaveChargeRadius = 0.0f;
                ActivateEnergyWave();
            }
        }
    }
    else if (canCharge && IsKeyDown(KEY_Q))
    {
        m_energyWaveCharging = true;
        m_energyWaveChargeRadius = W4_CHARGE_START_RADIUS;
    }
}

void Game::TrySpawnArenaStone()
{
    Vector2 spawnPos;
    if (TryFindStoneSpawnPos(spawnPos))
    {
        m_w4Stones.emplace_back(spawnPos, Wave4StoneKind::Energy);
    }
    // No valid spot this attempt -> safely skipped, next interval retries
}

void Game::MaybeDropStone(Vector2 pos, Wave4StoneKind kind, float chance)
{
    if (static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f >=
        chance)
    {
        return;
    }
    m_w4Stones.emplace_back(pos, kind);
}

void Game::ActivateEnergyWave()
{
    // Consume the whole charge up front — one activation per full bar,
    // and the charge can never partially refund.
    m_energyWaveCharge = 0;
    m_energyWaveOrigin = m_player.m_position;
    m_energyWaveFxTimer = W4_ENERGY_WAVE_FX_TIME;
    TriggerAsteroidExplosionSound();
    m_player.PlayHealingStoneSounds();

    const float r2 = W4_ENERGY_WAVE_RADIUS * W4_ENERGY_WAVE_RADIUS;
    auto inRadius = [&](Vector2 p)
    {
        const float dx = p.x - m_energyWaveOrigin.x;
        const float dy = p.y - m_energyWaveOrigin.y;
        return (dx * dx + dy * dy) <= r2;
    };

    // Roster enemies: genuine player kills — same credit path as a
    // projectile kill (score, counters, mini-wave progression).
    for (W3EnemySlot& s : m_w4Roster)
    {
        if (s.state != 1) continue;
        if (s.t1 && !s.t1->IsDestroyed() && inRadius(s.t1->position))
        {
            s.t1->Destroy();
            RosterKillCredit(s, m_w4T1Kills, m_w4T2Kills);
        }
        else if (s.t2 && !s.t2->IsDestroyed() && inRadius(s.t2->position))
        {
            s.t2->Destroy();
            RosterKillCredit(s, m_w4T1Kills, m_w4T2Kills);
        }
    }

    // Type 3 bombers take BOSS-style damage: massive but capped to leave
    // at least 1 HP — the wave can never destroy them, so the genuine-
    // kill flags and post-12-kills final-death rules stay untouched.
    auto bossHit = [&](EnemyBomber& b)
    {
        if (b.IsDestroyed() || !inRadius(b.position)) return;
        const float dmg = std::min(W4_ENERGY_WAVE_BOSS_DMG,
                                   std::max(0.0f, b.m_health - 1.0f));
        if (dmg > 0.0f) b.TakeDamage(dmg);
    };
    bossHit(m_bomber);
    bossHit(m_bomber2);

    // Enemy projectiles, bombs, and asteroids inside the radius are
    // destroyed outright — each affected exactly once, this frame only.
    for (EnemyProjectile& proj : m_enemyProjectiles)
    {
        if (!proj.IsExpired() && inRadius(proj.position))
        {
            proj.Destroy();
        }
    }
    for (Bomb& bomb : m_bombs)
    {
        if (!bomb.IsFinished() && bomb.WithinRadius(m_energyWaveOrigin,
                                                    W4_ENERGY_WAVE_RADIUS))
        {
            bomb.Destroy();
        }
    }
    for (Asteroid& asteroid : m_asteroids)
    {
        if (!asteroid.IsDestroyed() && inRadius(asteroid.position))
        {
            asteroid.TakeDamage(99999.0f);
        }
    }
}

// ----------------------------------------------------------------------------
// Wave 4 Progression
// ----------------------------------------------------------------------------
// Inactive -> Prep when Wave 3 completes (shared 3s hold + "WAVE 4"
// intro). Prep -> Active spawns TWO Type 3 tactical bombers (m_bomber +
// m_bomber2, both wave level 5) and parks the post-wave sandbox roster.
// Active runs the same shared spawn director / 4-active cap as Wave 3
// with Wave 4's own 2-3-3-4 mini-wave layout (twelve Type 1/2 total);
// completion needs 6 genuine T1 + 6 genuine T2 kills plus BOTH bombers'
// FINAL genuine kills — early bomber kills respawn and never count.
// Complete is terminal and permanent: Game::Update stops running all
// gameplay the moment this stage is reached, so no further Wave-4 (or
// any other) spawning, respawning, timers, attacks, or progression can
// occur. Wave 5 is not implemented and no announcement is shown.
// ----------------------------------------------------------------------------
void Game::UpdateWave4(float dt)
{
    switch (m_wave4Stage)
    {
    case Wave4Stage::Inactive:
        if (m_wave3Stage == Wave3Stage::Complete)
        {
            m_wave4Stage = Wave4Stage::Prep;
            m_waveNumber = 4;                  // intro text reads "WAVE 4"
            ArmWavePrepHold();
            m_levelStartScore = m_score;
            // Wave-4 session rewards: E Shield, Acceleration Bar, and
            // Rocket (Weapon 5) must all be usable for the whole wave no
            // matter how it was entered — normal progression or a
            // dev-menu jump. Every grant is idempotent: players who
            // earned them earlier keep them, and nothing re-fires the
            // unlock notifications (those are armed only inside their
            // own wave-completion cases). Session-only — a new process
            // starts fully locked again.
            m_unlocks.Unlock(SessionReward::Weapon5);
            m_unlocks.Unlock(SessionReward::AccelerationBar);
            m_player.UnlockDirectionalShield();
            // Wave-4 special abilities unlock here — the same Inactive
            // transition serves normal progression AND dev-menu jumps.
            m_unlocks.Unlock(SessionReward::DamageStones);
            m_unlocks.Unlock(SessionReward::EnergyWave);
            BuildW4Roster();
        }
        break;

    case Wave4Stage::Prep:
        if (m_respawnPrepTimer <= 0.0f)
        {
            // Both tactical bombers must find in-view spots in the same
            // frame — otherwise the transition retries next frame.
            Vector2 bomberPos, bomber2Pos;
            if (TryFindEnemySpawnPos(m_camera.target, {}, bomberPos) &&
                TryFindEnemySpawnPos(m_camera.target, { bomberPos },
                                     bomber2Pos))
            {
                m_bomber.SetWaveBehavior(5);  // tactical: 3s A/B targeting
                m_bomber.UseWhiteHitFlash();
                m_bomber.RespawnAt(bomberPos);

                m_bomber2.SetWaveBehavior(5); // second tactical bomber
                m_bomber2.UseWhiteHitFlash();
                m_bomber2.RespawnAt(bomber2Pos);
                // Both bombers share the same 3s cadence — without a
                // phase offset their salvos would fire in lockstep
                // forever (identical interval = zero drift). Shift the
                // second bomber half a cycle so attacks interleave.
                m_bomber2.DelayNextAttack(W4_T3_PHASE_OFFSET);

                // Park the post-wave sandbox roster — Wave 4 fields only
                // its own twelve Type 1/2 + two Type 3. Re-enabled at Complete.
                m_enemy1Enabled = false;
                m_frigateEnabled = false;
                m_torpedoEnabled = false;
                m_enemy2Enabled = false;
                m_enemy2FrigateEnabled = false;
                m_enemy2FighterEnabled = false;

                m_wave4Stage = Wave4Stage::Active;
                CenterPlayerOnScreen(); // wave-start reposition, no respawn
                m_w4MiniWave = 0;      // first mini-wave (2 enemies)
                m_w4SpawnClock = 0.0f;
            }
        }
        break;

    case Wave4Stage::Active:
        // All fourteen required genuine kills — each bomber flag can
        // only have been set after the twelve Type 1/2 kills (see bullet
        // dispatch). Complete is permanent: counters, timers, respawns,
        // and attack scheduling all halt here and never reset.
        if (m_w4T1Kills >= W4_T1_REQUIRED && m_w4T2Kills >= W4_T2_REQUIRED &&
            m_w4T3Defeated && m_w4T3bDefeated)
        {
            m_bomber.SetWaveBehavior(0);
            m_bomber2.SetWaveBehavior(0);
            m_enemy1Enabled = true;
            m_frigateEnabled = true;
            m_torpedoEnabled = true;
            m_enemy2Enabled = true;
            m_enemy2FrigateEnabled = true;
            m_enemy2FighterEnabled = true;
            m_wave4Stage = Wave4Stage::Complete;
            // Genuine Wave-4 completion grants the session-scoped Time Slow
            // unlock. DevMenu jumps set Complete directly and never reach
            // this case, so skipping Wave 4 cannot unlock it through
            // progression — the dev menu grants it explicitly instead.
            m_unlocks.Unlock(SessionReward::TimeSlow);
            m_unlocks.Unlock(SessionReward::OrbitSplash);
            m_redeem.Open(4); // Time Slow + Orbit Splash + Zapper cards
        }
        break;

    case Wave4Stage::Complete:
        break;
    }
}

// ----------------------------------------------------------------------------
// Wave 5 Progression
// ----------------------------------------------------------------------------
// Inactive -> Prep when Wave 4 completes (shared 3s hold + "WAVE 5"
// intro). Prep -> Active spawns ONE Type 3 tactical bomber (m_bomber at
// wave level 5, predicted-position targeting) and parks the post-wave
// sandbox roster. Active runs the shared spawn director with Wave 5's
// own SIX-mini-wave layout (2-2-2-3-3-4 = sixteen Type 1/2 total);
// completion needs 8 genuine T1 + 8 genuine T2 kills plus the bomber's
// FINAL genuine kill — early bomber kills respawn and never count.
// Complete is terminal and permanent: Game::Update stops running all
// gameplay the moment this stage is reached. Completion opens the
// RedeemScreen (Teleport + Auto Cannon + Magnus cards) before the
// Final Round intro begins.
// ----------------------------------------------------------------------------
void Game::UpdateWave5(float dt)
{
    switch (m_wave5Stage)
    {
    case Wave5Stage::Inactive:
        if (m_wave4Stage == Wave4Stage::Complete)
        {
            m_wave5Stage = Wave5Stage::Prep;
            m_waveNumber = 5;                  // intro text reads "WAVE 5"
            ArmWavePrepHold();
            m_levelStartScore = m_score;
            BuildW5Roster();
        }
        break;

    case Wave5Stage::Prep:
        if (m_respawnPrepTimer <= 0.0f)
        {
            Vector2 bomberPos;
            if (TryFindEnemySpawnPos(m_camera.target, {}, bomberPos))
            {
                m_bomber.SetWaveBehavior(5);  // tactical: 3s predicted A/B
                m_bomber.UseWhiteHitFlash();
                m_bomber.RespawnAt(bomberPos);

                // Park the post-wave sandbox roster — Wave 5 fields only
                // its own sixteen Type 1/2 + one Type 3. Re-enabled at Complete.
                m_enemy1Enabled = false;
                m_frigateEnabled = false;
                m_torpedoEnabled = false;
                m_enemy2Enabled = false;
                m_enemy2FrigateEnabled = false;
                m_enemy2FighterEnabled = false;

                m_wave5Stage = Wave5Stage::Active;
                CenterPlayerOnScreen(); // wave-start reposition, no respawn
                m_w5MiniWave = 0;      // first mini-wave (2 enemies)
                m_w5SpawnClock = 0.0f;
            }
        }
        break;

    case Wave5Stage::Active:
        // All seventeen required genuine kills — the bomber flag can
        // only have been set after the sixteen Type 1/2 kills (see
        // bullet dispatch). Complete is permanent.
        if (m_w5T1Kills >= W5_T1_REQUIRED && m_w5T2Kills >= W5_T2_REQUIRED &&
            m_w5T3Defeated)
        {
            m_bomber.SetWaveBehavior(0);
            m_enemy1Enabled = true;
            m_frigateEnabled = true;
            m_torpedoEnabled = true;
            m_enemy2Enabled = true;
            m_enemy2FrigateEnabled = true;
            m_enemy2FighterEnabled = true;
            m_wave5Stage = Wave5Stage::Complete;
            // Wave end ends Time Slow immediately and fully resets it —
            // it is ready again the moment the next stage begins.
            m_timeSlowTimer = 0.0f;
            m_timeSlowCooldown = 0.0f;
            // Same for Orbit Splash: stop spin/fire mode, restore the
            // pre-ability weapon, and reset — ready for the next stage.
            EndOrbitSplash();
            m_orbitSplashCooldown = 0.0f;

            // Final Round: Wave 5's genuine completion arms the boss
            // battle AND unlocks its two redeem rewards — the Teleport
            // Galaxy and the Magnet Stone are Final-Round-only pickups.
            m_unlocks.Unlock(SessionReward::TeleportGalaxy);
            m_unlocks.Unlock(SessionReward::MagnetStone);
            m_redeem.Open(5); // Teleport + Auto Cannon + Magnus cards
            m_finalRoundStage = FinalRoundStage::Intro;
            m_finalRoundTimer = 0.0f;
            PrepareFinalRound();
        }
        break;

    case Wave5Stage::Complete:
        break;
    }
}

// ----------------------------------------------------------------------------
// BuildW5Roster — Wave-5 entry point: resets Wave-5 progress, then runs
// the SAME shared roster construction as Waves 3/4 with Wave 5's own
// six-phase mini-wave layout (2-2-2-3-3-4).
// ----------------------------------------------------------------------------
void Game::BuildW5Roster()
{
    m_w5T1Kills = 0;
    m_w5T2Kills = 0;
    m_w5T3Defeated = false;
    m_w5T3Scored = false;
    m_w5T3RespawnTimer = -1.0f;
    // Bomb Apocalypse: fresh state each wave entry — first event lands
    // on the same random 10-20s cadence as every later one.
    m_w5ApocWarnTimer = 0.0f;
    m_w5ApocCooldown = 0.0f;
    m_w5ApocRedTimer = 0.0f;
    m_w5ApocAnchorPos = m_player.m_position;
    m_w5ApocReactiveTimer = 0.0f;
    m_w5ApocReactiveCount = 0;
    m_w5ApocTimer = W5_APOC_MIN_INTERVAL +
        static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
        (W5_APOC_MAX_INTERVAL - W5_APOC_MIN_INTERVAL);
    m_w5T3WasAlive = false;
    static const int kMiniWaveSizes[6] = { 2, 2, 2, 3, 3, 4 };
    BuildWaveRoster(m_w5Roster, W5_T1_REQUIRED, W5_T2_REQUIRED,
                    kMiniWaveSizes, 6);
    m_w5DropWasAlive.assign(m_w5Roster.size(), 0);
}

// ----------------------------------------------------------------------------
// PrepareFinalRound — parks every sandbox combatant and arms the boss.
// Runs once when Wave 5 genuinely completes (and on dev-menu FINAL BOSS
// jumps). Nothing from Waves 1-5 may attack during the boss fight.
// ----------------------------------------------------------------------------
void Game::PrepareFinalRound()
{
    // Park the post-wave sandbox: the six fixed enemies and both tactical
    // bombers are destroyed and their enable flags cleared.
    m_enemy1Enabled = m_frigateEnabled = m_torpedoEnabled = false;
    m_enemy2Enabled = m_enemy2FrigateEnabled = m_enemy2FighterEnabled = false;
    m_testEnemy.Destroy();       m_frigate.Destroy();       m_torpedoShip.Destroy();
    m_testEnemy2.Destroy();      m_enemy2Frigate.Destroy(); m_enemy2Fighter.Destroy();
    m_bomber2.Destroy();          // the boss fight fields ONE Type 3
    m_w5Roster.clear();          // slots are already dead; frees the roster
    m_w5DropWasAlive.clear();

    // Final Round roster: six mini-waves of 2-2-3-3-4-4 mixed Type 1/2.
    BuildBossRoster();

    // Type 3 is present from the start — no intro wait. m_bomber (the
    // W5 tactical hull was genuinely killed to reach this point) returns
    // at wave level 9: W4 movement, W4 bomb speed/damage, near-continuous
    // predicted-position bombing through UpdateBossBombers.
    {
        Vector2 t3Pos = m_camera.target;
        std::vector<Vector2> avoid;
        for (const W3EnemySlot& s : m_bossRoster)
        {
            if (s.state == 1 && s.t1) avoid.push_back(s.t1->position);
            else if (s.state == 1 && s.t2) avoid.push_back(s.t2->position);
        }
        TryFindEnemySpawnPos(m_camera.target, avoid, t3Pos);
        m_bomber.SetWaveBehavior(9);
        m_bomber.UseWhiteHitFlash();
        m_bomber.RespawnAt(t3Pos);
    }

    // Fresh arena for the boss fight: no ordnance or boss shots in flight.
    m_enemyProjectiles.clear();
    m_bombs.clear();
    m_pendingShots.clear();
    m_hitSparks.clear();

    // A half-held Q charge belongs to the wave that just ended.
    m_energyWaveCharging = false;
    m_energyWaveChargeRadius = 0.0f;

    // Wave-5 completion rewards: fresh state each battle — the galaxy
    // may spawn once at <=25% boss HP, the magnet runs its own 20s cycle.
    m_bossGalaxies.clear();
    m_bossGalaxySpawned = false;
    m_magnetStones.clear();
    m_magnetStoneSpawnTimer = MAGNET_STONE_SPAWN_INTERVAL;
    m_magnetTimer = 0.0f;

    // Boss entrance above the player's position; it flies in during Intro.
    m_boss.Init({ m_player.m_position.x, m_player.m_position.y - 380.0f });
    m_bossContactCooldown = 0.0f;

    // 3-Life snapshot: the boss fight's start score — a boss-fight death
    // preserves score anyway, but the snapshot keeps the invariant that
    // every level has one (e.g. a later dev jump reads it too).
    m_levelStartScore = m_score;

    // Audio: entrance cue fires once here; shield edge starts armed so
    // the first depletion/restore transitions are detected cleanly.
    PlayBossEntranceSound();
    m_bossShieldWasUp = m_boss.ShieldUp();

    // FINAL BATTLE transition: same 3s hold the wave Preps use — the
    // banner timer gates UpdateFinalRound's Intro clock and the shared
    // respawn-prep hold suppresses shooting/ordnance for the window.
    m_finalBattleBannerTimer = WAVE_INTRO_DURATION;
    m_respawnPrepTimer = WAVE_INTRO_DURATION;
    m_waveIntroWindow = WAVE_INTRO_DURATION;
}

// ----------------------------------------------------------------------------
// UpdateFinalRound — the endgame stage machine. Intro flies the boss in;
// Active drains its queued volleys into the shared projectile pool; Defeat
// plays the death strip; Complete is terminal (the Update early-out then
// freezes the scene exactly like post-Wave-5 used to).
// ----------------------------------------------------------------------------
void Game::UpdateFinalRound(float dt)
{
    switch (m_finalRoundStage)
    {
    case FinalRoundStage::Inactive:
        break;

    case FinalRoundStage::Intro:
        // FINAL BATTLE banner hold: the transition sprite owns the screen
        // while the boss stays parked at its entrance point. The stage
        // clock does not advance, so the boss's own INTRO_DURATION flight
        // still plays in full once the banner lifts. m_respawnPrepTimer
        // (armed for the same window in PrepareFinalRound) suppresses
        // shooting and ordnance exactly like the wave Prep holds.
        if (m_finalBattleBannerTimer > 0.0f)
        {
            m_finalBattleBannerTimer -= dt;
            if (m_finalBattleBannerTimer <= 0.0f)
            {
                // FINAL BATTLE begins: same wave-start reposition as every
                // other wave — position only, nothing else resets.
                CenterPlayerOnScreen();
            }
            break;
        }
        m_finalRoundTimer += dt;
        // Low-health protection: while enemies are suppressed (or the
        // post-respawn hold is up) the boss holds position — it must not
        // approach or attack, same safe-period rule as every other enemy.
        if (!m_enemiesSuppressed && m_respawnPrepTimer <= 0.0f)
        {
            m_boss.UpdateIntro(dt, m_player.m_position);
        }
        {
            const bool shieldUp = m_boss.ShieldUp();
            if (shieldUp != m_bossShieldWasUp)
            {
                m_bossShieldWasUp = shieldUp;
                PlayBossShieldSound(shieldUp);
            }
        }
        if (m_finalRoundTimer >= Boss::INTRO_DURATION)
        {
            m_finalRoundStage = FinalRoundStage::Active;
        }
        break;

    case FinalRoundStage::Active:
    {
        // Low-health protection: suppressed/prep holds freeze the boss's
        // movement AND its volley queue — it cannot approach or attack.
        // Player death holds it the same way (enemies never attack a dead
        // player); queued volleys stay queued and fire on release.
        const bool bossLive = !m_enemiesSuppressed &&
                              m_respawnPrepTimer <= 0.0f &&
                              !m_player.m_isDead;
        if (bossLive)
        {
            m_boss.UpdateCombat(dt, m_player.m_position);
        }

        // Shield edge detection: bullets can break the shield during the
        // Intro flight too, so this runs for both live stages — the cue
        // fires exactly once per transition, never per frame.
        {
            const bool shieldUp = m_boss.ShieldUp();
            if (shieldUp != m_bossShieldWasUp)
            {
                m_bossShieldWasUp = shieldUp;
                PlayBossShieldSound(shieldUp);
            }
        }

        // Drain queued attack volleys -> real projectiles in the shared
        // enemy-projectile pool: Pulse skin, fixed damage, boss-shot flag
        // so player impacts spawn the Spark effect. Held during
        // suppression/prep — queued volleys simply wait.
        Boss::Volley volley;
        while (bossLive && m_boss.TryGetVolley(volley))
        {
            // Audio: PulseBurst gets the energy+firing signature, Ring
            // gets the shot+sparkle pair — once per volley, never per
            // projectile inside it.
            if (volley.kind == Boss::VolleyKind::PulseBurst)
            {
                PlayBossPulseSound();
            }
            else
            {
                PlayBossRingSound();
            }

            // Projectiles are evenly distributed across the volley arc:
            // PulseBurst = a wide fan, Ring = a complete 360-degree circle.
            // (i + 0.5)/count keeps both patterns gap-free with no duplicate
            // direction at the wrap point.
            const float arc = (volley.kind == Boss::VolleyKind::Ring)
                ? 2.0f * PI : volley.arcRadians;
            const Vector2 bossPos = m_boss.m_position;
            const float spawnR = Boss::BOSS_DRAW_SIZE * 0.5f + BOSS_PROJ_SPAWN_PAD;
            for (int i = 0; i < volley.count; ++i)
            {
                const float angle = volley.baseAngle - arc * 0.5f +
                    arc * (static_cast<float>(i) + 0.5f) /
                    static_cast<float>(volley.count);
                const Vector2 dir{ std::cos(angle), std::sin(angle) };
                const Vector2 spawn{ bossPos.x + dir.x * spawnR,
                                     bossPos.y + dir.y * spawnR };
                m_enemyProjectiles.emplace_back(
                    spawn,
                    Vector2{ dir.x * volley.speed, dir.y * volley.speed },
                    BOSS_PROJ_COLOR, BOSS_PROJ_DAMAGE,
                    &m_projSkinFrigate, nullptr, true);
            }
        }

        // Killing blow -> Defeat: attacks stop, every remaining boss
        // projectile is removed, and the death strip plays out.
        if (!m_boss.IsAlive())
        {
            m_finalRoundStage = FinalRoundStage::Defeat;
            m_finalRoundTimer = 0.0f;
            m_enemyProjectiles.clear();

            // Boss defeat ends the whole battle: every remaining Type
            // 1/2 roster slot and the Type 3 are removed outright, all
            // ordnance in flight is cleared, and no respawn — roster or
            // the 15s Type 3 timer — can ever fire again.
            m_bossRoster.clear();
            m_bossMiniWave = 6;
            m_bossSpawnClock = 0.0f;
            m_bossT3RespawnTimer = -1.0f;
            m_bossT3Defeated = true;
            m_bossT3WasAlive = false;
            m_bomber.Destroy();
            m_bomber2.Destroy();
            m_bombs.clear();
            m_pendingShots.clear();

            // Battle rewards retire with the fight: an uncollected galaxy
            // or magnet stone cannot linger into the death sequence, and
            // the attraction effect ends immediately.
            m_bossGalaxies.clear();
            m_magnetStones.clear();
            m_magnetTimer = 0.0f;

            PlayBossDeathSound(); // synced with the death strip start
        }
        break;
    }

    case FinalRoundStage::Defeat:
        m_finalRoundTimer += dt;
        m_boss.UpdateDeath(dt);
        if (m_finalRoundTimer >= Boss::DEATH_DURATION + 0.5f)
        {
            m_finalRoundStage = FinalRoundStage::Complete;
            // Victory ends the run — record the final score/time if it
            // beats the stored best (no-op otherwise).
            m_highScore.SubmitRun(m_score, m_gameTimer);
        }
        break;

    case FinalRoundStage::Complete:
        break;
    }
}

// ----------------------------------------------------------------------------
// CheckBulletBossHits — player projectiles vs the boss hull. Runs only
// while the boss can still be hit (Intro flight + Active combat). Damage
// goes through Boss::TakeDamage — the shield absorbs first — multiplied
// by BOSS_DAMAGE_MULT so every weapon hits harder than on normal enemies.
// ----------------------------------------------------------------------------
void Game::CheckBulletBossHits()
{
    if (m_finalRoundStage != FinalRoundStage::Intro &&
        m_finalRoundStage != FinalRoundStage::Active)
    {
        return;
    }
    if (!m_boss.IsAlive())
    {
        return;
    }

    for (Bullet& bullet : m_bullets)
    {
        if (bullet.IsExpired())
        {
            continue;
        }

        const Rectangle bounds = bullet.GetBounds();
        const Vector2 c{ bounds.x + bounds.width * 0.5f,
                         bounds.y + bounds.height * 0.5f };
        const float dx = c.x - m_boss.m_position.x;
        const float dy = c.y - m_boss.m_position.y;
        const float reach = Boss::BOSS_BODY_RADIUS + BULLET_RADIUS;
        if (dx * dx + dy * dy < reach * reach)
        {
            // Shield absorbs the raw bullet damage; the x4 boss
            // multiplier applies to hull damage only while vulnerable.
            m_boss.TakeDamage(bullet.damage,
                              bullet.damage * BOSS_DAMAGE_MULT);
            bullet.Destroy();
            PlayBossHitSound(); // throttled inside — dense fire stays clean
        }
    }
}

// ----------------------------------------------------------------------------
// CheckBossPlayerContact — protected-zone rule. The push-out runs every
// live frame so the player can never cross into the zone; actual damage
// is rate-limited through the normal shield-aware TakeDamage path and
// fires the Spark effect at the zone boundary on each accepted hit.
// ----------------------------------------------------------------------------
void Game::CheckBossPlayerContact()
{
    if (m_bossContactCooldown > 0.0f)
    {
        m_bossContactCooldown -= GetFrameTime();
    }

    const bool liveStage =
        (m_finalRoundStage == FinalRoundStage::Intro ||
         m_finalRoundStage == FinalRoundStage::Active);
    if (!liveStage || !m_boss.IsAlive() || m_player.m_isDead ||
        m_transportTimer > 0.0f || m_enemiesSuppressed ||
        m_respawnPrepTimer > 0.0f)
    {
        return;
    }

    // Gentle displacement first — always applied while touching, so the
    // player can never enter the zone but stays free elsewhere.
    m_boss.ResolvePlayerContact(m_player.m_position, SHIP_COLLISION_RADIUS);

    const float dx = m_player.m_position.x - m_boss.m_position.x;
    const float dy = m_player.m_position.y - m_boss.m_position.y;
    const float reach = Boss::BOSS_ZONE_RADIUS + SHIP_COLLISION_RADIUS;
    if (dx * dx + dy * dy >= reach * reach ||
        m_bossContactCooldown > 0.0f)
    {
        return;
    }

    // Inside the zone: small contact damage + Spark at the boundary point,
    // then a cooldown so leaning on the boss cannot chain-hit.
    m_player.TakeDamage(BOSS_CONTACT_DAMAGE);
    const float dist = std::sqrt(dx * dx + dy * dy);
    const Vector2 contact = (dist > 0.001f)
        ? Vector2{ m_boss.m_position.x + dx / dist * Boss::BOSS_ZONE_RADIUS,
                   m_boss.m_position.y + dy / dist * Boss::BOSS_ZONE_RADIUS }
        : m_player.m_position;
    SpawnHitSpark(contact);
    AddCameraShake(SHAKE_BOSS_HIT);
    m_bossContactCooldown = BOSS_CONTACT_COOLDOWN;
}

// ----------------------------------------------------------------------------
// UpdateW5Bombers — the single tactical bomber's launch handling.
// m_bomber's own Update (wander + 3s attack timer, wave level 5) already
// runs through the shared BomberActive path. Each m_bombRequested pulse
// uses predicted-position targeting — identical to Wave 4's method B:
// target = player position + velocity * (flight time *
// W4_PREDICTION_FACTOR). The Bomb locks its target on construction.
// ----------------------------------------------------------------------------
void Game::UpdateW5Bombers(float dt)
{
    (void)dt;
    if (m_bomber.IsDestroyed() || !m_bomber.m_bombRequested)
    {
        return;
    }
    m_bomber.m_bombRequested = false;

    const float dist = std::hypot(m_player.m_position.x - m_bomber.position.x,
                                  m_player.m_position.y - m_bomber.position.y);
    const float leadTime = (dist / BOMB_SPEED) * W4_PREDICTION_FACTOR;
    Vector2 target = {
        m_player.m_position.x + m_player.m_velocity.x * leadTime,
        m_player.m_position.y + m_player.m_velocity.y * leadTime };
    target.x = std::max(-WORLD_EXTENT, std::min(target.x, WORLD_EXTENT));
    target.y = std::max(-WORLD_EXTENT, std::min(target.y, WORLD_EXTENT));

    m_bombs.emplace_back(m_bomber.position, target, BOMB_SPEED,
                         ENEMY3_W3_BOMB_AIRTIME);
}

// ----------------------------------------------------------------------------
// BuildBossRoster — Final Round entry point: resets the boss-fight
// progress, then runs the SAME shared roster construction as Waves 3-5
// with the boss's own six-phase layout (2-2-3-3-4-4 = 18). The shuffled
// deal gives every mini-wave a random Type 1/Type 2 mix — never fixed
// alternating groups.
// ----------------------------------------------------------------------------
void Game::BuildBossRoster()
{
    m_bossT1Kills = 0;
    m_bossT2Kills = 0;
    m_bossMiniWave = 0;
    m_bossSpawnClock = 0.0f;
    m_bossT3RespawnTimer = -1.0f;
    m_bossT3Defeated = false;
    m_bossT3Scored = false;
    m_bossT3WasAlive = false;
    static const int kMiniWaveSizes[6] = { 2, 2, 3, 3, 4, 4 };
    BuildWaveRoster(m_bossRoster, BOSS_T1_REQUIRED, BOSS_T2_REQUIRED,
                    kMiniWaveSizes, 6);
    m_bossDropWasAlive.assign(m_bossRoster.size(), 0);
}

// ----------------------------------------------------------------------------
// UpdateBossEnemies — the Final Round mini-wave controller: the shared
// spawn director (identical clear-gating as Waves 3-5) plus roster AI and
// projectile fire. Mini-wave arrivals spawn behind the boss — the
// director's view anchor is pushed to the boss's far side from the
// player — while the boss itself keeps attacking independently through
// UpdateFinalRound. Per-mini-wave difficulty rides on wave levels
// 8+miniWave inside the enemy classes (speed, fire cadence, predictive
// aim, hull) with a small projectile-damage ramp on top.
// ----------------------------------------------------------------------------
void Game::UpdateBossEnemies(float dt)
{
    if (m_finalRoundStage != FinalRoundStage::Intro &&
        m_finalRoundStage != FinalRoundStage::Active)
    {
        return;
    }

    // Spawn anchor: a point past the boss's protected zone on the side
    // AWAY from the player — arrivals materialize behind the Dreadnought.
    Vector2 anchor = m_camera.target;
    if (m_boss.IsAlive())
    {
        const float dx = m_boss.m_position.x - m_player.m_position.x;
        const float dy = m_boss.m_position.y - m_player.m_position.y;
        const float len = std::hypot(dx, dy);
        const float off = Boss::BOSS_ZONE_RADIUS + BOSS_SPAWN_ANCHOR_PAD;
        anchor = (len > 1.0f)
            ? Vector2{ m_boss.m_position.x + dx / len * off,
                       m_boss.m_position.y + dy / len * off }
            : m_boss.m_position;
    }

    // levelStep 1 -> member wave levels 8..13 across the six mini-waves.
    UpdateSpawnDirector(dt, m_bossRoster, m_bossMiniWave, m_bossSpawnClock,
                        8, 6, 1, &anchor);

    // Time Slow: roster enemies freeze exactly like Wave 5 — Update is
    // skipped so position, AI state, and fire timers resume naturally.
    if (m_timeSlowTimer <= 0.0f)
    {
        UpdateRosterEnemies(dt, m_bossRoster,
                            1.0f + 0.04f * static_cast<float>(m_bossMiniWave));
    }
}

// ----------------------------------------------------------------------------
// UpdateBossBombers — the Final Round Type 3 lifecycle, fully independent
// of the mini-wave controller. m_bomber's own Update (wave-level-9
// wander + 0.8s attack cadence) already runs through the shared
// BomberActive path; here its launch pulses get predicted-position
// targeting (identical to Wave 5's method B) and its death respawns on
// the flat 15s timer. The timer arms on ANY death while the fight is
// live; the genuine post-clear kill sets m_bossT3Defeated and ends it.
// ----------------------------------------------------------------------------
void Game::UpdateBossBombers(float dt)
{
    if (m_finalRoundStage != FinalRoundStage::Intro &&
        m_finalRoundStage != FinalRoundStage::Active)
    {
        return;
    }

    // Launch: predicted future position — same lead math as Wave 5.
    // Gated with the roster so Time Slow / suppression / respawn holds
    // pause bombing exactly like every other enemy attack.
    if (m_timeSlowTimer <= 0.0f &&
        !m_bomber.IsDestroyed() && m_bomber.m_bombRequested)
    {
        m_bomber.m_bombRequested = false;

        const float dist = std::hypot(m_player.m_position.x - m_bomber.position.x,
                                      m_player.m_position.y - m_bomber.position.y);
        const float leadTime = (dist / BOMB_SPEED) * W4_PREDICTION_FACTOR;
        Vector2 target = {
            m_player.m_position.x + m_player.m_velocity.x * leadTime,
            m_player.m_position.y + m_player.m_velocity.y * leadTime };
        target.x = std::max(-WORLD_EXTENT, std::min(target.x, WORLD_EXTENT));
        target.y = std::max(-WORLD_EXTENT, std::min(target.y, WORLD_EXTENT));

        m_bombs.emplace_back(m_bomber.position, target, BOMB_SPEED,
                             ENEMY3_W3_BOMB_AIRTIME);
    }

    // Respawn lifecycle: alive -> timer idles; dead -> 15s countdown;
    // the final genuine kill (m_bossT3Defeated) never re-arms.
    if (!m_bomber.IsDestroyed())
    {
        m_bossT3RespawnTimer = -1.0f;
        return;
    }
    if (m_bossT3Defeated)
    {
        return;
    }
    if (m_bossT3RespawnTimer < 0.0f)
    {
        m_bossT3RespawnTimer = BOSS_T3_RESPAWN_DELAY;
        return;
    }
    m_bossT3RespawnTimer -= dt;
    if (m_bossT3RespawnTimer <= 0.0f)
    {
        // Live roster positions the returning bomber must avoid.
        std::vector<Vector2> avoid;
        for (const W3EnemySlot& s : m_bossRoster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())      avoid.push_back(s.t1->position);
            else if (s.t2 && !s.t2->IsDestroyed()) avoid.push_back(s.t2->position);
        }
        Vector2 pos;
        if (TryFindEnemySpawnPos(m_camera.target, avoid, pos))
        {
            m_bomber.SetWaveBehavior(9);   // Final Round cadence restored
            m_bomber.UseWhiteHitFlash();
            m_bomber.RespawnAt(pos);       // health<=0 -> fresh hull
            m_bossT3RespawnTimer = -1.0f;
        }
        else
        {
            m_bossT3RespawnTimer = 0.5f;   // no valid spot — retry shortly
        }
    }
}

// ----------------------------------------------------------------------------
// UpdateW5Respawns — environmental-death respawns for the whole roster
// plus the single tactical bomber. Same rule as Waves 3/4: ANY death
// during Wave 5 respawns (early genuine kills included); the post-
// sixteen kill is final, after which Complete retires it permanently.
// ----------------------------------------------------------------------------
void Game::UpdateW5Respawns(float dt)
{
    UpdateRosterRespawns(dt, m_w5Roster);

    if (!m_bomber.IsDestroyed())
    {
        m_w5T3RespawnTimer = -1.0f;
        return;
    }
    if (m_w5T3RespawnTimer < 0.0f)
    {
        m_w5T3RespawnTimer = BOMBER_RESPAWN_DELAY;
        return;
    }
    m_w5T3RespawnTimer -= dt;
    if (m_w5T3RespawnTimer <= 0.0f)
    {
        std::vector<Vector2> avoid;
        for (const W3EnemySlot& s : m_w5Roster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())      avoid.push_back(s.t1->position);
            else if (s.t2 && !s.t2->IsDestroyed()) avoid.push_back(s.t2->position);
        }
        Vector2 pos;
        if (TryFindEnemySpawnPos(m_camera.target, avoid, pos))
        {
            m_bomber.RespawnAt(pos);
        }
        m_w5T3RespawnTimer = -1.0f;
    }
}

// ----------------------------------------------------------------------------
// UpdateW5Apocalypse — the Bomb Apocalypse state machine
// Idle (random 10-20s countdown) -> Warning (~1.5s alarm + red flash) ->
// Spawn (whole visible view fills with staggered-fuse bombs) -> Cooldown
// (covers the longest possible fuse + burst + tail) -> re-arm. Only one
// event can exist at a time; the bomber's normal attacks are unaffected.
// ----------------------------------------------------------------------------
void Game::UpdateW5Apocalypse(float dt)
{
    // Red warning flash decay (visual only — armed at warning start).
    if (m_w5ApocRedTimer > 0.0f)
    {
        m_w5ApocRedTimer -= dt;
    }

    if (m_w5ApocWarnTimer > 0.0f)
    {
        m_w5ApocWarnTimer -= dt;
        if (m_w5ApocWarnTimer <= 0.0f)
        {
            SpawnApocalypseBombs();
            // Stay in cooldown until the longest possible fuse plus the
            // burst finale and a safety tail have all elapsed — no new
            // event can overlap a still-detonating one.
            m_w5ApocCooldown = W5_APOC_BASE_FUSE + W5_APOC_CHAIN_SPREAD +
                               W5_APOC_JITTER + BOMB_BURST_DURATION +
                               W5_APOC_TAIL;
        }
        return;
    }

    if (m_w5ApocCooldown > 0.0f)
    {
        m_w5ApocCooldown -= dt;

        // Reactive pressure: while the event is still resolving, a
        // significant player relocation pulls a fresh bomb cluster in
        // behind them — running to a "safe" area no longer escapes.
        if (m_w5ApocCooldown > 0.0f)
        {
            m_w5ApocReactiveTimer -= dt;
            if (m_w5ApocReactiveTimer <= 0.0f &&
                m_w5ApocReactiveCount < W5_APOC_REACTIVE_MAX &&
                std::hypot(m_player.m_position.x - m_w5ApocAnchorPos.x,
                           m_player.m_position.y - m_w5ApocAnchorPos.y) >=
                    W5_APOC_REACTIVE_DIST)
            {
                SpawnReactiveBombs();
                m_w5ApocAnchorPos = m_player.m_position;
                m_w5ApocReactiveTimer = W5_APOC_REACTIVE_COOLDOWN;
                ++m_w5ApocReactiveCount;
            }
        }

        if (m_w5ApocCooldown <= 0.0f)
        {
            // Next interval is random in [10s, 20s] — never fixed.
            m_w5ApocTimer = W5_APOC_MIN_INTERVAL +
                static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
                (W5_APOC_MAX_INTERVAL - W5_APOC_MIN_INTERVAL);
        }
        return;
    }

    if (m_w5ApocTimer > 0.0f)
    {
        m_w5ApocTimer -= dt;
        if (m_w5ApocTimer <= 0.0f)
        {
            m_w5ApocWarnTimer = W5_APOC_WARNING_TIME;
            m_w5ApocRedTimer = W5_APOC_WARNING_TIME;
            PlayApocalypseAlarmSound();
        }
    }
}

// ----------------------------------------------------------------------------
// SpawnApocalypseBombs — fill the visible arena with bombs in ONE frame.
// Positions come from a jittered grid sized to the camera view and the
// bomb spacing cell, so coverage scales with the actual visible arena —
// never a fixed count. Each bomb spawns ON its detonation point
// (degenerate trajectory -> immediate charge phase) with an individual
// chargeDuration fuse: ~1s base + a radial chain term (centre bombs
// first, expanding outward) + per-bomb jitter, so nearby bombs explode
// after one another in a natural chain. No bomb lands on the player.
// ----------------------------------------------------------------------------
void Game::SpawnApocalypseBombs()
{
    const float halfViewW = m_camera.offset.x / m_camera.zoom;
    const float halfViewH = m_camera.offset.y / m_camera.zoom;
    const float viewMinX = m_camera.target.x - halfViewW;
    const float viewMaxX = m_camera.target.x + halfViewW;
    const float viewMinY = m_camera.target.y - halfViewH;
    const float viewMaxY = m_camera.target.y + halfViewH;
    const float viewW = viewMaxX - viewMinX;
    const float viewH = viewMaxY - viewMinY;

    const int cols = std::max(1, static_cast<int>(viewW / W5_APOC_CELL_SIZE));
    const int rows = std::max(1, static_cast<int>(viewH / W5_APOC_CELL_SIZE));
    const float cellW = viewW / cols;
    const float cellH = viewH / rows;
    const float maxDist = std::hypot(halfViewW, halfViewH);
    const Vector2 center = m_camera.target;
    const float jitterFrac = 0.18f; // keeps >= ~64% of the cell as spacing

    int spawned = 0;
    for (int r = 0; r < rows && spawned < W5_APOC_MAX_BOMBS; ++r)
    {
        for (int c = 0; c < cols && spawned < W5_APOC_MAX_BOMBS; ++c)
        {
            const float cellCX = viewMinX + (c + 0.5f) * cellW;
            const float cellCY = viewMinY + (r + 0.5f) * cellH;

            // Random offset inside the cell, resampled until the spot
            // clears the player — no unavoidable point-blank bomb.
            Vector2 pos{ cellCX, cellCY };
            bool placed = false;
            for (int attempt = 0; attempt < 8 && !placed; ++attempt)
            {
                pos.x = cellCX + static_cast<float>(GetRandomValue(-1000, 1000))
                        / 1000.0f * cellW * jitterFrac;
                pos.y = cellCY + static_cast<float>(GetRandomValue(-1000, 1000))
                        / 1000.0f * cellH * jitterFrac;
                placed = std::hypot(pos.x - m_player.m_position.x,
                                    pos.y - m_player.m_position.y) >=
                         W5_APOC_PLAYER_CLEAR;
            }
            if (!placed)
            {
                // Player is camping this cell — push the spot away from
                // them along the cell-center direction if it stays in view.
                const float dx = cellCX - m_player.m_position.x;
                const float dy = cellCY - m_player.m_position.y;
                const float len = std::hypot(dx, dy);
                if (len > 0.001f)
                {
                    pos.x = m_player.m_position.x + dx / len * W5_APOC_PLAYER_CLEAR;
                    pos.y = m_player.m_position.y + dy / len * W5_APOC_PLAYER_CLEAR;
                    if (pos.x < viewMinX || pos.x > viewMaxX ||
                        pos.y < viewMinY || pos.y > viewMaxY)
                    {
                        continue; // no safe in-view spot — skip the cell
                    }
                }
            }

            // Radial chain: distance from view centre normalises the fuse,
            // so detonations propagate outward in a natural chain.
            const float dist = std::hypot(pos.x - center.x, pos.y - center.y);
            const float chain = maxDist > 0.001f ? dist / maxDist : 0.0f;
            const float fuse = W5_APOC_BASE_FUSE +
                chain * W5_APOC_CHAIN_SPREAD +
                static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
                W5_APOC_JITTER;
            m_bombs.emplace_back(pos, pos, BOMB_SPEED, -1.0f, fuse,
                                 W5_APOC_BOMB_SCALE);
            ++spawned;
        }
    }

    // Reactive tracking starts from the player's position at spawn.
    m_w5ApocAnchorPos = m_player.m_position;
    m_w5ApocReactiveTimer = W5_APOC_REACTIVE_DELAY;
    m_w5ApocReactiveCount = 0;
}

// ----------------------------------------------------------------------------
// SpawnReactiveBombs — chase cluster for a relocated player
// A ring of large bombs around the player's NEW position: never on the
// player (ring radius keeps every spot well clear), clamped inside the
// visible arena, and skipped when it would overlap a bomb already in
// flight. Same enlarged size, fast fuse, and detonation path as the
// initial apocalypse bombs.
// ----------------------------------------------------------------------------
void Game::SpawnReactiveBombs()
{
    const float halfViewW = m_camera.offset.x / m_camera.zoom;
    const float halfViewH = m_camera.offset.y / m_camera.zoom;
    const float viewMinX = m_camera.target.x - halfViewW + 20.0f;
    const float viewMaxX = m_camera.target.x + halfViewW - 20.0f;
    const float viewMinY = m_camera.target.y - halfViewH + 20.0f;
    const float viewMaxY = m_camera.target.y + halfViewH - 20.0f;

    const float baseAngle = static_cast<float>(GetRandomValue(0, 628)) / 100.0f;
    int placed = 0;
    for (int i = 0; i < W5_APOC_REACTIVE_BOMBS; ++i)
    {
        const float ang = baseAngle +
            static_cast<float>(i) * (6.2831853f / W5_APOC_REACTIVE_BOMBS) +
            static_cast<float>(GetRandomValue(-80, 80)) / 1000.0f;
        const float rad = W5_APOC_REACTIVE_RING *
            (0.85f + static_cast<float>(GetRandomValue(0, 300)) / 1000.0f * 0.3f);
        Vector2 pos = { m_player.m_position.x + std::cos(ang) * rad,
                        m_player.m_position.y + std::sin(ang) * rad };
        pos.x = std::max(viewMinX, std::min(pos.x, viewMaxX));
        pos.y = std::max(viewMinY, std::min(pos.y, viewMaxY));

        // No bomb on the player and no overlap with anything in flight.
        if (std::hypot(pos.x - m_player.m_position.x,
                       pos.y - m_player.m_position.y) <
            W5_APOC_PLAYER_CLEAR)
        {
            continue;
        }
        bool overlaps = false;
        for (const Bomb& bomb : m_bombs)
        {
            if (bomb.WithinRadius(pos, W5_APOC_REACTIVE_GAP))
            {
                overlaps = true;
                break;
            }
        }
        if (overlaps) continue;

        // Fast fuse — a short but real reaction window.
        const float fuse = W5_APOC_BASE_FUSE +
            static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
            W5_APOC_JITTER;
        m_bombs.emplace_back(pos, pos, BOMB_SPEED, -1.0f, fuse,
                             W5_APOC_BOMB_SCALE);
        ++placed;
    }
    (void)placed;
}

// ----------------------------------------------------------------------------
// UpdateTimeSlow — redeem-ability state machine
// Activation (A) is only accepted during live Wave-5 gameplay: never during
// wave intros/prep, player death, transport, or while Orbit Splash holds the
// slot. A rejected press is completely silent — no sound, flash, or queue.
// The 5s effect ends early on player death (cooldown still starts), the
// 20s cooldown pauses while the player is dead, and wave completion resets
// everything so the ability is immediately ready for the next stage.
// ----------------------------------------------------------------------------
void Game::UpdateTimeSlow(float dt)
{
    if (m_timeSlowTimer > 0.0f)
    {
        if (m_player.m_isDead)
        {
            // Death ends the effect immediately; the cooldown begins now
            // and is paused below while the player is dead.
            m_timeSlowTimer = 0.0f;
            m_timeSlowCooldown = W5_TIMESLOW_COOLDOWN;
        }
        else
        {
            m_timeSlowTimer -= dt;
            if (m_timeSlowTimer <= 0.0f)
            {
                m_timeSlowTimer = 0.0f;
                m_timeSlowCooldown = W5_TIMESLOW_COOLDOWN;
            }
        }
    }

    // Cooldown decay — paused for the whole respawn window (death plus
    // the post-respawn preparation hold).
    if (m_timeSlowCooldown > 0.0f && !m_player.m_isDead &&
        m_respawnPrepTimer <= 0.0f)
    {
        m_timeSlowCooldown -= dt;
        if (m_timeSlowCooldown < 0.0f)
        {
            m_timeSlowCooldown = 0.0f;
        }
    }

    // Live-stage check shared by both late-game abilities: Wave 5 Active
    // or the Final Round's Intro/Active fight (wave5Stage stays Complete
    // once the boss is armed, so the boss stages must be listed too).
    const bool lateGameLive =
        m_wave5Stage == Wave5Stage::Active ||
        m_finalRoundStage == FinalRoundStage::Intro ||
        m_finalRoundStage == FinalRoundStage::Active;

    if (m_timeSlowTimer <= 0.0f && m_timeSlowCooldown <= 0.0f &&
        m_unlocks.IsUnlocked(SessionReward::TimeSlow) &&
        lateGameLive &&
        !m_player.m_isDead && m_orbitSplashTimer <= 0.0f &&
        m_respawnPrepTimer <= 0.0f && m_transportTimer <= 0.0f &&
        IsKeyPressed(KEY_T))
    {
        m_timeSlowTimer = W5_TIMESLOW_DURATION;
    }
}

// ----------------------------------------------------------------------------
// UpdateOrbitSplash — redeem-ability state machine (SPACE key)
// Activation mirrors Time Slow's rules: live Wave-5 gameplay only, silent
// rejection on cooldown/conflict, never during intros/transitions/death.
// While active the player spins (Player::m_orbitSplashMode) and this timer
// drives the high-rate volley: each shot event reuses the normal
// m_shotRequested -> SpawnPlayerBullet pipeline, so the SELECTED weapon's
// damage, projectile visuals, Damage Booster x2, auto-target, and all
// collision rules apply unchanged — the spin makes the pattern spiral.
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// EndOrbitSplash — single exit path for the ability: clears the effect
// timers, drops the player's orbit mode, and restores the weapon that was
// selected before activation (only if a handoff actually happened). Used
// by natural expiry, player death, wave completion, and dev jumps so no
// exit path can leak spin/fire/weapon state. Cooldown handling stays with
// the caller (expiry/death arm it; wave transitions reset it).
// ----------------------------------------------------------------------------
void Game::EndOrbitSplash()
{
    m_orbitSplashTimer = 0.0f;
    m_orbitSplashFireTimer = 0.0f;
    m_orbitSplashShot = 0;
    m_orbitSplashActive = false;
    m_player.SetOrbitSplashMode(false);
    m_player.SetOrbitSplashGuard(false);
    if (m_orbitSplashWeaponSaved)
    {
        m_orbitSplashWeaponSaved = false;
        m_player.m_weapon = m_orbitSplashPrevWeapon;
    }
}

void Game::UpdateOrbitSplash(float dt)
{
    m_orbitSplashActive = (m_orbitSplashTimer > 0.0f);

    if (m_orbitSplashTimer > 0.0f)
    {
        if (m_player.m_isDead)
        {
            // Death ends the effect immediately; cooldown starts now and
            // pauses below while the player is dead/in respawn prep.
            EndOrbitSplash();
            m_orbitSplashCooldown = ORBIT_SPLASH_COOLDOWN;
        }
        else
        {
            m_orbitSplashTimer -= dt;
            if (m_orbitSplashTimer <= 0.0f)
            {
                EndOrbitSplash();
                m_orbitSplashCooldown = ORBIT_SPLASH_COOLDOWN;
            }
            else
            {
                // Continuous spiral fire: flag one shot per interval. The
                // spin rotates the muzzle/facing each volley, producing
                // the expanding spiral; Rocket cycles its three port
                // pairs, other weapons ignore m_shotBarrel.
                m_orbitSplashFireTimer -= dt;
                if (m_orbitSplashFireTimer <= 0.0f)
                {
                    m_orbitSplashFireTimer = ORBIT_SPLASH_FIRE_INTERVAL;
                    m_player.m_shotRequested = true;
                    m_player.m_shotBarrel =
                        (m_player.m_weapon == Player::WeaponType::Rocket)
                            ? (m_orbitSplashShot % 3) : 0; // 3 rocket port pairs
                    ++m_orbitSplashShot;
                }
            }
        }
    }

    // Cooldown decay — paused for the whole respawn window.
    if (m_orbitSplashCooldown > 0.0f && !m_player.m_isDead &&
        m_respawnPrepTimer <= 0.0f)
    {
        m_orbitSplashCooldown -= dt;
        if (m_orbitSplashCooldown < 0.0f)
        {
            m_orbitSplashCooldown = 0.0f;
        }
    }

    const bool lateGameLive =
        m_wave5Stage == Wave5Stage::Active ||
        m_finalRoundStage == FinalRoundStage::Intro ||
        m_finalRoundStage == FinalRoundStage::Active;

    if (m_orbitSplashTimer <= 0.0f && m_orbitSplashCooldown <= 0.0f &&
        m_unlocks.IsUnlocked(SessionReward::OrbitSplash) &&
        lateGameLive &&
        !m_player.m_isDead && m_timeSlowTimer <= 0.0f &&
        m_respawnPrepTimer <= 0.0f && m_transportTimer <= 0.0f &&
        IsKeyPressed(KEY_SPACE))
    {
        m_orbitSplashTimer = ORBIT_SPLASH_DURATION;
        m_orbitSplashFireTimer = 0.0f; // first volley fires immediately
        m_orbitSplashShot = 0;
        m_player.SetOrbitSplashMode(true);
        // Full-duration player invulnerability: TakeDamage rejects every
        // source while the guard is up; EndOrbitSplash clears it on every
        // exit path so vulnerability resumes the same frame.
        m_player.SetOrbitSplashGuard(true);
        // Weapon handoff: Orbit Splash always fights as the Rocket when
        // Weapon 5 is legitimately unlocked (genuine W2 or the dev-W5
        // testing grant). The previous selection is saved and restored
        // by EndOrbitSplash on every exit path. If Rocket is somehow not
        // unlocked the current weapon stays — the ability still works.
        if (m_player.Weapon5Allowed())
        {
            m_orbitSplashPrevWeapon = m_player.m_weapon;
            m_orbitSplashWeaponSaved = true;
            m_player.m_weapon = Player::WeaponType::Rocket;
        }
    }

    m_orbitSplashActive = (m_orbitSplashTimer > 0.0f);
}

// ----------------------------------------------------------------------------
// ResolveW5Collisions — Wave 5's non-player destruction pass: the shared
// roster rules with the single tactical bomber. m_bomber's own asteroid
// rule already runs inside ResolveBomberMutualDestruction. Mirrors
// ResolveW4Collisions minus the second bomber.
// ----------------------------------------------------------------------------
void Game::ResolveW5Collisions()
{
    if (m_player.m_isDead || m_transportTimer > 0.0f ||
        m_enemiesSuppressed || m_respawnPrepTimer > 0.0f)
    {
        return;
    }
    EnemyBomber* bombers[] = { &m_bomber };
    ResolveRosterCollisions(m_w5Roster, bombers, 1);
}

// ----------------------------------------------------------------------------
// BuildW4Roster — Wave-4 entry point: resets Wave-4 progress, then runs the
// SAME shared roster construction as Wave 3 (identical composition rules).
// ----------------------------------------------------------------------------
void Game::BuildW4Roster()
{
    m_w4T1Kills = 0;
    m_w4T2Kills = 0;
    m_w4T3Defeated = false;
    m_w4T3bDefeated = false;
    m_w4T3Scored = false;
    m_w4T3bScored = false;
    m_w4T3RespawnTimer = -1.0f;
    m_w4T3bRespawnTimer = -1.0f;
    // Wave-4 special abilities: fresh state each wave entry — no stones,
    // no boost, no charge, edge trackers reset for the new roster.
    m_w4Stones.clear();
    m_w4StoneSpawnTimer = W4_ARENA_SPAWN_INTERVAL;
    m_damageBoostTimer = 0.0f;
    m_energyWaveCharge = 0;
    m_energyWaveFxTimer = 0.0f;
    m_energyWaveCharging = false;
    m_energyWaveChargeRadius = 0.0f;
    m_w4T3WasAlive = false;
    m_w4T3bWasAlive = false;
    static const int kMiniWaveSizes[4] = { 2, 3, 3, 4 };
    BuildWaveRoster(m_w4Roster, W4_T1_REQUIRED, W4_T2_REQUIRED,
                    kMiniWaveSizes, 4);
    // Sized to the freshly built roster — one alive-edge flag per slot.
    m_w4DropWasAlive.assign(m_w4Roster.size(), 0);
}

// ----------------------------------------------------------------------------
// UpdateW4Bombers — both tactical bombers' updates + launch handling
// m_bomber's own Update (wander + 3s attack timer, wave level 5) already
// runs through the shared BomberActive path; m_bomber2 gets its own
// Update here with the same hazard-avoidance hint (asteroids + W4 roster
// + m_bomber). Each m_bombRequested pulse picks the targeting method AT
// RANDOM for that attack — no fixed alternation, both methods possible
// every wave:
//   Method A (current):    target = the player's position right now.
//   Method B (predicted):  target = player position + velocity * lead,
//                          where lead = (bomb flight time) *
//                          W4_PREDICTION_FACTOR — a deliberately partial
//                          intercept so the landing point stays dodgeable.
// Either way the Bomb locks its target on construction — it never
// tracks, homes, or re-aims. Same 2s fused air time as Wave 3 bombs.
// ----------------------------------------------------------------------------
void Game::UpdateW4Bombers(float dt)
{
    // Second tactical bomber: same wander/attack Update as Wave 3's
    // targeted bomber, with hazard avoidance from asteroids, the live
    // W4 roster, and m_bomber.
    if (!m_bomber2.IsDestroyed())
    {
        Vector2 avoid = { 0.0f, 0.0f };
        for (const Asteroid& asteroid : m_asteroids)
        {
            if (!asteroid.IsDestroyed())
            {
                AccumulateBomberAvoidance(avoid, m_bomber2.position,
                                          m_bomber2.radius, asteroid.position,
                                          asteroid.collisionRadius);
            }
        }
        for (const W3EnemySlot& s : m_w4Roster)
        {
            if (s.state != 1) continue;
            if (s.t1 && !s.t1->IsDestroyed())
            {
                AccumulateBomberAvoidance(avoid, m_bomber2.position,
                                          m_bomber2.radius, s.t1->position,
                                          s.t1->radius);
            }
            else if (s.t2 && !s.t2->IsDestroyed())
            {
                AccumulateBomberAvoidance(avoid, m_bomber2.position,
                                          m_bomber2.radius, s.t2->position,
                                          s.t2->radius);
            }
        }
        if (!m_bomber.IsDestroyed())
        {
            AccumulateBomberAvoidance(avoid, m_bomber2.position,
                                      m_bomber2.radius, m_bomber.position,
                                      m_bomber.radius);
        }
        const float avoidLen = std::hypot(avoid.x, avoid.y);
        if (avoidLen > BOMBER_AVOID_VECTOR_MAX && avoidLen > 0.0001f)
        {
            const float sc = BOMBER_AVOID_VECTOR_MAX / avoidLen;
            avoid.x *= sc;
            avoid.y *= sc;
        }
        m_bomber2.Update(dt, m_player.m_position, m_camera,
                         WORLD_EXTENT, WORLD_EXTENT, m_player.m_isDead, avoid);
    }

    // Launch handling is identical for both tactical bombers — each
    // attack independently rolls its targeting method.
    auto launchTactical = [&](EnemyBomber& bomber)
    {
        if (bomber.IsDestroyed() || !bomber.m_bombRequested)
        {
            return;
        }
        bomber.m_bombRequested = false;

        // Wave 4 targeting is ALWAYS predicted-position: estimate where
        // the player will be when the bomb arrives. Flight time is the
        // bomb's travel duration at BOMB_SPEED; scaling it by
        // W4_PREDICTION_FACTOR keeps the lead moderate rather than a
        // perfect intercept. The destination is captured here — the Bomb
        // locks its trajectory on construction and never tracks.
        const float dist = std::hypot(m_player.m_position.x - bomber.position.x,
                                      m_player.m_position.y - bomber.position.y);
        const float leadTime = (dist / BOMB_SPEED) * W4_PREDICTION_FACTOR;
        Vector2 target = {
            m_player.m_position.x + m_player.m_velocity.x * leadTime,
            m_player.m_position.y + m_player.m_velocity.y * leadTime };
        target.x = std::max(-WORLD_EXTENT, std::min(target.x, WORLD_EXTENT));
        target.y = std::max(-WORLD_EXTENT, std::min(target.y, WORLD_EXTENT));

        m_bombs.emplace_back(bomber.position, target, BOMB_SPEED,
                             ENEMY3_W3_BOMB_AIRTIME);
    };
    launchTactical(m_bomber);
    launchTactical(m_bomber2);
}

// ----------------------------------------------------------------------------
// UpdateW4Respawns — environmental-death respawns for the whole roster
// Same rule as Wave 3: a destroyed-but-not-defeated enemy returns in-view
// after ENEMY_RESPAWN_DELAY with accumulated player damage preserved.
// BOTH tactical bombers follow the same rule — ANY death during Wave 4
// respawns (early genuine kills included); each bomber's post-twelve
// kill is final, after which Complete retires it permanently.
// ----------------------------------------------------------------------------
void Game::UpdateW4Respawns(float dt)
{
    // Roster enemies: the SAME environmental-respawn rules as Wave 3.
    UpdateRosterRespawns(dt, m_w4Roster);

    // Both tactical bombers: same in-view respawn, BOMBER_RESPAWN_DELAY
    // cadence. ANY death during Wave 4 respawns — early genuine kills
    // included; only each bomber's post-twelve kill is final.
    auto bomberRespawn = [&](EnemyBomber& bomber, float& timer,
                             float phaseOffset)
    {
        if (!bomber.IsDestroyed())
        {
            timer = -1.0f;
            return;
        }
        if (timer < 0.0f)
        {
            timer = BOMBER_RESPAWN_DELAY;
            return;
        }
        timer -= dt;
        if (timer <= 0.0f)
        {
            std::vector<Vector2> avoid;
            for (const W3EnemySlot& s : m_w4Roster)
            {
                if (s.state != 1) continue;
                if (s.t1 && !s.t1->IsDestroyed())      avoid.push_back(s.t1->position);
                else if (s.t2 && !s.t2->IsDestroyed()) avoid.push_back(s.t2->position);
            }
            const EnemyBomber& other = (&bomber == &m_bomber) ? m_bomber2 : m_bomber;
            if (!other.IsDestroyed()) avoid.push_back(other.position);
            Vector2 pos;
            if (TryFindEnemySpawnPos(m_camera.target, avoid, pos))
            {
                bomber.RespawnAt(pos);
                // Re-apply the phase offset so a respawned second bomber
                // can't drift back into lockstep with the first.
                bomber.DelayNextAttack(phaseOffset);
            }
            timer = -1.0f;
        }
    };
    bomberRespawn(m_bomber,  m_w4T3RespawnTimer,  0.0f);
    bomberRespawn(m_bomber2, m_w4T3bRespawnTimer, W4_T3_PHASE_OFFSET);
}

// ----------------------------------------------------------------------------
// Developer Testing Menu (F10)
// Session-only wave-jump tool for testing. While open the menu owns ALL
// input and Update() suspends every gameplay update — a full pause. A
// selection clears every transient combat object, parks every enemy,
// resets wave-specific progress, then re-enters the chosen wave through
// its NORMAL stage transitions, so spawning, intros, timers, and enemy
// behaviors are identical to playing through. Because the jump assigns
// stage values directly it never runs the wave-completion transition
// cases — it can never grant rewards (no shield, no W5, no accel) and
// session unlocks are untouched. Only implemented waves are listed:
// Waves 1-5 (no boss content exists yet).
// ----------------------------------------------------------------------------

void Game::UpdateDevMenu()
{
    // ESC closes without selecting — gameplay resumes exactly as paused.
    if (IsKeyPressed(KEY_ESCAPE))
    {
        m_devMenuOpen = false;
        return;
    }

    constexpr int ITEM_COUNT = 8; // WAVE 1..5 + FINAL BOSS + CODE VICTORY + BACK
    if (IsKeyPressed(KEY_UP)   || IsKeyPressed(KEY_W))
    {
        m_devMenuSelection = (m_devMenuSelection + ITEM_COUNT - 1) % ITEM_COUNT;
    }
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S))
    {
        m_devMenuSelection = (m_devMenuSelection + 1) % ITEM_COUNT;
    }

    if (IsKeyPressed(KEY_ENTER))
    {
        if (m_devMenuSelection >= 7) // BACK — close, resume untouched
        {
            m_devMenuOpen = false;
            return;
        }
        if (m_devMenuSelection == 6) // CODE VICTORY — arm the menu directly
        {
            m_victoryOverride = true;
            m_devMenuOpen = false;
            return;
        }
        DevJumpToWave(m_devMenuSelection + 1);
        // Redeem gate: jumping to wave N presents wave N-1's reward cards
        // first — the selection index doubles as the completed-wave
        // number (selection 1 = Wave 2 -> Wave 1 rewards ... selection 5
        // = Final Battle -> Wave 5 rewards). Wave 1 has no predecessor.
        if (m_devMenuSelection >= 1)
        {
            m_redeem.Open(m_devMenuSelection);
        }
        m_devMenuOpen = false;
    }
}

void Game::DevJumpToWave(int wave, bool testingGrants, bool freshRun)
{
    // freshRun (Testing Menu only): a wave launch starts a fresh 3-life
    // run — lives restored, Game Over cleared, a dead player revived.
    // The life-loss restart path passes false so lives carry over.
    if (freshRun)
    {
        m_lives = STARTING_LIVES;
        m_gameOver = false;
        // A fresh run also ends any GAME OVER menu session: hand the
        // pointer back to the gameplay reticle (edge-paired with the
        // EnableCursor in the m_gameOver update block).
        m_gameOverCursorOn = false;
        DisableCursor();
        // Same hand-back for a VICTORY menu session — including the
        // dev menu's CODE VICTORY override, which must not leak into
        // the next run.
        m_victoryCursorOn = false;
        m_victoryOverride = false;
        m_lifeAnimIndex = -1;
        m_lifeAnimTimer = 0.0f;
        // A Testing-Menu launch is an independent run: score and the
        // run-wide playtimer both start at zero. Non-gameplay stages
        // (Wave-1 announcement, Final Round intro) are excluded by the
        // timer's stage gate, so arming it here is safe for every wave.
        m_score = 0;
        m_gameTimer = 0.0f;
        m_gameTimerRunning = true;
        if (m_player.m_isDead)
        {
            m_player.Respawn(m_camera);
        }
    }

    // --- Transient combat: nothing in flight, queued, or exploding ---
    m_bullets.clear();
    m_enemyProjectiles.clear();
    m_pendingShots.clear();
    m_bombs.clear();
    m_projImpacts.clear();
    m_healingStones.clear();
    m_w4Stones.clear();
    m_enemyExplosions.clear();
    m_asteroidDebris.clear();
    m_asteroidBlasts.clear();
    m_asteroidExplosions.clear();
    m_meteorFlames.clear();
    m_cosmicMotes.clear();
    m_collectParticles.clear();
    m_collectBursts.clear();
    m_shieldImpacts.clear();

    // --- Every combatant parked: the six fixed enemies, both Type 3
    // bombers, and both roster waves' slots (slots own their enemies).
    // The shared asteroid field is ambient environment, not wave state —
    // it persists exactly as it does across normal wave transitions. ---
    m_enemy1Enabled = m_frigateEnabled = m_torpedoEnabled = false;
    m_enemy2Enabled = m_enemy2FrigateEnabled = m_enemy2FighterEnabled = false;
    m_testEnemy.Destroy();       m_frigate.Destroy();       m_torpedoShip.Destroy();
    m_testEnemy2.Destroy();      m_enemy2Frigate.Destroy(); m_enemy2Fighter.Destroy();
    m_bomber.Destroy();          m_bomber2.Destroy();
    m_w3Roster.clear();

    // --- Wave-specific progress reset. Session-wide stats are
    // intentionally preserved here: freshRun already zeroed score and
    // the playtimer above; the life-loss restart keeps both running. ---
    m_t1Defeated = m_t2Defeated = m_t3Defeated = false;
    m_w2M1T1Defeated = m_w2M1T2Defeated = false;
    m_w2M2T1Defeated = m_w2M2T2Defeated = false;
    m_w2T3Defeated = false;
    m_w2MiniDelayTimer = -1.0f;
    m_w3MiniWave = -1;
    m_w3SpawnClock = 0.0f;
    m_w3T1Kills = 0;
    m_w3T2Kills = 0;
    m_w3T3EnvDefeated = m_w3T3TgtDefeated = false;
    m_w3T3EnvScored = m_w3T3TgtScored = false;
    m_w3T3EnvRespawnTimer = -1.0f;
    m_w3T3TgtRespawnTimer = -1.0f;
    m_w4Roster.clear();
    m_w4MiniWave = -1;
    m_w4SpawnClock = 0.0f;
    m_w4T1Kills = 0;
    m_w4T2Kills = 0;
    m_w4T3Defeated = false;
    m_w4T3bDefeated = false;
    m_w4T3Scored = false;
    m_w4T3bScored = false;
    m_w4T3RespawnTimer = -1.0f;
    m_w4T3bRespawnTimer = -1.0f;
    m_w4StoneSpawnTimer = W4_ARENA_SPAWN_INTERVAL;
    m_damageBoostTimer = 0.0f;
    m_energyWaveCharge = 0;
    m_energyWaveFxTimer = 0.0f;
    m_energyWaveCharging = false;
    m_energyWaveChargeRadius = 0.0f;
    m_w4T3WasAlive = false;
    m_w4T3bWasAlive = false;
    m_respawnTimer = 0.0f; // a wave jump/restart cancels any pending respawn
    m_w4DropWasAlive.clear();
    m_w5DropWasAlive.clear();
    m_w5T3WasAlive = false;
    m_w5Roster.clear();
    m_w5MiniWave = -1;
    m_w5SpawnClock = 0.0f;
    m_w5T1Kills = 0;
    m_w5T2Kills = 0;
    m_w5T3Defeated = false;
    m_w5T3Scored = false;
    m_w5T3RespawnTimer = -1.0f;
    m_w5ApocTimer = 0.0f;
    m_w5ApocWarnTimer = 0.0f;
    m_w5ApocCooldown = 0.0f;
    m_w5ApocRedTimer = 0.0f;
    m_w5ApocAnchorPos = m_player.m_position;
    m_w5ApocReactiveTimer = 0.0f;
    m_w5ApocReactiveCount = 0;
    // Final-Boss reward leftovers: the galaxy/magnet objects and the 10s
    // attraction timer are Final-Round state — a jump to any wave leaves
    // none of it behind (PrepareFinalRound re-arms them for wave 6).
    m_bossGalaxies.clear();
    m_magnetStones.clear();
    m_magnetTimer = 0.0f;
    m_bossGalaxySpawned = false;
    m_magnetStoneSpawnTimer = MAGNET_STONE_SPAWN_INTERVAL;
    m_timeSlowTimer = 0.0f;
    m_timeSlowCooldown = 0.0f;
    EndOrbitSplash();
    m_orbitSplashCooldown = 0.0f;
    // Final Round is wave-5-terminal state: any wave jump leaves it.
    m_finalRoundStage = FinalRoundStage::Inactive;
    m_finalRoundTimer = 0.0f;
    m_bossContactCooldown = 0.0f;
    // Weapon 6 is Final-Round-only: a Zapper armed during the boss fight
    // must not survive the jump into Waves 1-5.
    if (m_player.m_weapon == Player::WeaponType::Zapper)
    {
        m_player.m_weapon = Player::WeaponType::None;
    }

    // Stale timers: respawn clocks back to their initial values,
    // activation grace restarted, Wave-1 intro
    // re-armed (W2/W3 intros run on their own Prep holds instead).
    m_enemy1RespawnTimer = ENEMY_RESPAWN_DELAY;
    m_frigateRespawnTimer = ENEMY_RESPAWN_DELAY;
    m_torpedoRespawnTimer = ENEMY_RESPAWN_DELAY;
    m_enemy2RespawnTimer = ENEMY_RESPAWN_DELAY;
    m_enemy2FrigateRespawnTimer = ENEMY_RESPAWN_DELAY;
    m_enemy2FighterRespawnTimer = ENEMY_RESPAWN_DELAY;
    m_bomberRespawnTimer = BOMBER_RESPAWN_DELAY;
    m_respawnPrepTimer = 0.0f;
    m_enemyActivateTimer = ENEMY_ACTIVATION_DELAY;
    // Wave-1's banner window is this announcement timer; a TRY AGAIN
    // respawn flagged m_fastWaveIntro shortens it (and consumes the
    // flag — Waves 2-5 keep it for their Prep hold instead).
    m_waveAnnouncementTimer =
        (m_fastWaveIntro && wave == 1) ? RESPAWN_WAVE_INTRO_SECONDS
                                       : WAVE_INTRO_DURATION;
    m_waveIntroWindow = m_waveAnnouncementTimer;
    if (wave == 1)
    {
        m_fastWaveIntro = false;
    }
    // Storyline card is a fresh-run beat only — any wave jump (dev menu
    // or life-loss restart) leaves it disarmed and resets the dialogue.
    m_storylineTimer = 0.0f;
    m_storylineFadeTimer = 0.0f;
    m_storylineLine = 0;
    m_storylineReveal = 0.0f;

    // --- Re-enter through the normal stage transitions ---
    if (wave == 1)
    {
        m_waveNumber = 1;
        // Wave-1 pacing is applied once in the ctor — restore it here or
        // a replay after Wave 2 would inherit the Wave-2 behavior dial.
        m_testEnemy.SetWaveBehavior(1);
        m_wave1Stage = WaveStage::Announcement; // intro -> Fighter + Bomber
        m_wave2Stage = Wave2Stage::Inactive;
        m_wave3Stage = Wave3Stage::Inactive;
        m_wave4Stage = Wave4Stage::Inactive;
        m_wave5Stage = Wave5Stage::Inactive;
    }
    else if (wave == 2)
    {
        // wave1Stage=Complete is assigned directly: the TorpedoShip /
        // Finishing cases that grant the directional-shield unlock never
        // run, so skipping Wave 1 grants nothing. UpdateWave2's Inactive
        // case then performs the normal Prep -> mini-wave sequence.
        m_wave1Stage = WaveStage::Complete;
        m_wave2Stage = Wave2Stage::Inactive;
        m_wave3Stage = Wave3Stage::Inactive;
        m_wave4Stage = Wave4Stage::Inactive;
        m_wave5Stage = Wave5Stage::Inactive;
    }
    else if (wave == 3)
    {
        // wave2Stage=Complete is assigned directly: the MiniWave2 ->
        // Complete case that grants Weapon 5 + Acceleration never runs,
        // so skipping Wave 2 grants nothing. UpdateWave3's Inactive case
        // builds the roster and performs the normal Prep -> Active
        // sequence.
        m_wave1Stage = WaveStage::Complete;
        m_wave2Stage = Wave2Stage::Complete;
        m_wave3Stage = Wave3Stage::Inactive;
        m_wave4Stage = Wave4Stage::Inactive;
        m_wave5Stage = Wave5Stage::Inactive;
    }
    else if (wave == 4)
    {
        // wave3Stage=Complete is assigned directly: Wave 3 grants no
        // rewards, but the assignment keeps the transition semantics
        // identical — UpdateWave4's Inactive case builds the roster and
        // performs the normal Prep -> Active sequence.
        m_wave1Stage = WaveStage::Complete;
        m_wave2Stage = Wave2Stage::Complete;
        m_wave3Stage = Wave3Stage::Complete;
        m_wave4Stage = Wave4Stage::Inactive;
        m_wave5Stage = Wave5Stage::Inactive;
    }
    else if (wave == 5)
    {
        // wave4Stage=Complete is assigned directly: Wave 4's rewards were
        // already granted during normal play — the assignment keeps the
        // transition semantics identical: UpdateWave5's Inactive case
        // builds the roster and performs the normal Prep -> Active
        // sequence. Wave 5 grants nothing itself.
        // Testing exception: selecting Wave 5 directly grants the full
        // late-game kit as SESSION unlocks so everything can be exercised
        // without earlier-wave playthroughs — Time Slow, Orbit Splash,
        // Weapon 5, Damage Booster, Energy Wave, Acceleration, and the
        // E-key shield (same grant set the Wave-4 entry transition makes).
        // These set ONLY in-memory unlock bits: the registry resets every
        // session, no wave is marked genuinely completed, and no
        // kill/score state is touched. Genuine sources are
        // unchanged: Wave-1 completion (E shield), Wave-2 completion
        // (Weapon 5 + Acceleration), Wave-4 entry (DamageStones/
        // EnergyWave + the same three), Wave-4 Active->Complete (Time
        // Slow/Orbit Splash). The life-loss restart path passes
        // testingGrants=false — a genuine wave-5 player already holds
        // these unlocks, so skipping the grant changes nothing.
        if (testingGrants)
        {
            m_unlocks.Unlock(SessionReward::TimeSlow);
            m_unlocks.Unlock(SessionReward::OrbitSplash);
            m_unlocks.Unlock(SessionReward::Weapon5);
            m_unlocks.Unlock(SessionReward::AccelerationBar);
            m_unlocks.Unlock(SessionReward::DamageStones);
            m_unlocks.Unlock(SessionReward::EnergyWave);
            m_player.UnlockDirectionalShield();
        }
        m_wave1Stage = WaveStage::Complete;
        m_wave2Stage = Wave2Stage::Complete;
        m_wave3Stage = Wave3Stage::Complete;
        m_wave4Stage = Wave4Stage::Complete;
        m_wave5Stage = Wave5Stage::Inactive;
    }
    else // wave == 6 — FINAL BOSS testing jump
    {
        // Same testing exception as Wave 5: the full late-game kit as
        // session unlocks, no wave marked genuinely completed —
        // including Acceleration and the E-key shield so the Final
        // Round is testable standalone. testingGrants=false skips this
        // (only the menu jump reaches wave 6 anyway).
        if (testingGrants)
        {
            m_unlocks.Unlock(SessionReward::TimeSlow);
            m_unlocks.Unlock(SessionReward::OrbitSplash);
            m_unlocks.Unlock(SessionReward::Weapon5);
            m_unlocks.Unlock(SessionReward::AccelerationBar);
            m_unlocks.Unlock(SessionReward::DamageStones);
            m_unlocks.Unlock(SessionReward::EnergyWave);
            m_unlocks.Unlock(SessionReward::TeleportGalaxy);
            m_unlocks.Unlock(SessionReward::MagnetStone);
            m_player.UnlockDirectionalShield();
        }
        m_wave1Stage = WaveStage::Complete;
        m_wave2Stage = Wave2Stage::Complete;
        m_wave3Stage = Wave3Stage::Complete;
        m_wave4Stage = Wave4Stage::Complete;
        m_wave5Stage = Wave5Stage::Complete;
        m_finalRoundStage = FinalRoundStage::Intro;
        m_finalRoundTimer = 0.0f;
        PrepareFinalRound();
    }

    // 3-Life snapshot: the jump/restart IS the chosen level's start, so
    // its score baseline is the current run total. (The wave-6 path
    // also snapshots inside PrepareFinalRound — same values.)
    m_levelStartScore = m_score;
}

// ----------------------------------------------------------------------------
// RestartCurrentLevel — the normal-level half of a life-loss respawn.
// Re-enters ONLY the level the player died in through the same reset +
// stage-entry path the dev jump uses: every earlier wave stays Complete,
// later waves stay Inactive, the current wave rebuilds from its normal
// starting state, and session unlocks are untouched. testingGrants=false
// so no testing-only unlocks are awarded; freshRun=false so lives,
// Game Over, and the death state are managed by the respawn flow itself.
// The level's SCORE is then restored to its start-of-level snapshot —
// previous levels keep their earnings, this level's are discarded. The
// run-wide playtimer is NOT rolled back: it accumulates across the
// whole run including deaths and level restarts.
// ----------------------------------------------------------------------------
void Game::RestartCurrentLevel()
{
    int level = 5; // fallback: live Final Round stages are handled by
                   // PerformRespawn's boss branch and never reach here
    if (m_wave1Stage != WaveStage::Complete)
    {
        level = 1;
    }
    else if (m_wave2Stage != Wave2Stage::Complete)
    {
        level = 2;
    }
    else if (m_wave3Stage != Wave3Stage::Complete)
    {
        level = 3;
    }
    else if (m_wave4Stage != Wave4Stage::Complete)
    {
        level = 4;
    }
    else if (m_wave5Stage != Wave5Stage::Complete)
    {
        level = 5;
    }

    // Capture the level-start baseline BEFORE the jump — DevJumpToWave
    // re-snapshots at its end, and the restarted level's baseline must
    // remain the ORIGINAL level start (a second death discards to it
    // again, not to the first death's totals).
    const int savedScore = m_levelStartScore;

    DevJumpToWave(level, false, false);

    // Discard only THIS level's score: it returns to its start-of-level
    // snapshot, and the snapshot itself is restored so repeat deaths
    // behave identically. The playtimer keeps running untouched, and
    // lives are untouched — they live above wave state by design.
    m_score = savedScore;
    m_levelStartScore = savedScore;
}

// ----------------------------------------------------------------------------
// PerformRespawn — the 5s auto-respawn. Two paths only:
//   Final Round (any non-Inactive stage): the fight continues EXACTLY
//     where it was — boss HP/shield, mini-wave progress, enemy health,
//     T3 timers, ordnance, score, and timer all preserved. Only the
//     player resets (full health, startup weapon, respawn FX).
//   Normal level: the current wave restarts from its beginning with
//     only this level's score discarded — the run-wide timer continues.
// Both paths arm the existing 3s respawn-preparation hold so enemies
// cannot attack during the return — the same grace the old R-respawn
// granted.
// ----------------------------------------------------------------------------
void Game::PerformRespawn()
{
    if (m_finalRoundStage != FinalRoundStage::Inactive)
    {
        m_player.Respawn(m_camera);
        m_respawnPrepTimer = RESPAWN_PREP_DELAY;
    }
    else
    {
        // TRY AGAIN fast return: flag the restarted wave's intro arm to
        // run on the shortened window. Wave 1 consumes it inside the
        // jump's announcement arm; Waves 2-5 consume it at their
        // Inactive->Prep hold on the next update.
        m_fastWaveIntro = true;
        RestartCurrentLevel();
        m_player.Respawn(m_camera);
        // Wave-1's only banner window is the announcement itself; its
        // prep hold still gets the short window for symmetry. Waves
        // 2-5 re-arm this same value (and the flag) at Prep entry.
        m_respawnPrepTimer = RESPAWN_WAVE_INTRO_SECONDS;
    }
}

// ----------------------------------------------------------------------------
// ArmWavePrepHold — the shared wave-Prep hold every wave intro uses
// (Waves 2-5 banner window AND the post-respawn enemy grace). Normally
// 3s; when a TRY AGAIN respawn flagged m_fastWaveIntro the hold runs on
// the shortened window and the flag is consumed so later transitions
// return to normal timing.
// ----------------------------------------------------------------------------
void Game::ArmWavePrepHold()
{
    m_respawnPrepTimer = m_fastWaveIntro ? RESPAWN_WAVE_INTRO_SECONDS
                                         : RESPAWN_PREP_DELAY;
    m_waveIntroWindow = m_respawnPrepTimer;
    m_fastWaveIntro = false;
}

// ----------------------------------------------------------------------------
// CanOpenPauseMenu — pause availability gate. The Pause Menu may only open
// while real gameplay is live: never during the Wave-1 announcement or
// any wave's prep/intro hold, the Final Round intro/death cinematics,
// the galaxy warp transport, Game Over, or the permanent post-Victory
// freeze. Everything else — normal waves, mini-wave combat, boss
// Active combat, respawn waits, critical-health suppression — may pause.
// ----------------------------------------------------------------------------
bool Game::CanOpenPauseMenu() const
{
    if (m_gameOver || m_victoryOverride)
    {
        return false;
    }
    if (m_wave5Stage == Wave5Stage::Complete &&
        m_finalRoundStage == FinalRoundStage::Complete)
    {
        return false; // permanent end-of-run freeze
    }
    if (m_wave1Stage == WaveStage::Announcement ||
        m_wave2Stage == Wave2Stage::Prep ||
        m_wave3Stage == Wave3Stage::Prep ||
        m_wave4Stage == Wave4Stage::Prep ||
        m_wave5Stage == Wave5Stage::Prep)
    {
        return false; // wave intro / transition holds
    }
    if (m_finalRoundStage == FinalRoundStage::Intro ||
        m_finalRoundStage == FinalRoundStage::Defeat)
    {
        return false; // boss entrance / death cinematics
    }
    if (m_transportTimer > 0.0f)
    {
        return false; // galaxy warp transition
    }
    return true;
}

// ----------------------------------------------------------------------------
// ReturnToMainMenu — Pause Menu MAIN MENU -> YES. Discards the current
// run and re-opens the Main Menu through the exact same path as at
// startup: m_mainMenuOpen suspends all gameplay updates/drawing, and
// the next START resets every run-scoped value via StartNewGame. The
// stale run state is never simulated behind the menu, persistent
// records (highscore.txt) are untouched, and the OS cursor returns for
// menu navigation (StartNewGame hides it again for the reticle).
// ----------------------------------------------------------------------------
void Game::ReturnToMainMenu()
{
    m_paused = false;
    m_devMenuOpen = false;
    m_mainMenuOpen = true;
    EnableCursor();
}

// ----------------------------------------------------------------------------
// UpdateStoryline — Commander transmission intro (fresh runs only).
// While armed it owns ALL input: the living backdrop (background +
// asteroid drift) keeps animating, the typewriter reveals the current
// sentence, and a left-click either completes the typing, advances to
// the next sentence, or — after the final one — ends the intro and arms
// the Wave-1 fade. Because Game::Update returns immediately after this
// call, clicks can never leak into gameplay (no shooting, pause icon,
// or dev menu) and no wave timer can advance.
// ----------------------------------------------------------------------------
void Game::UpdateStoryline(float dt)
{
    // NOTE: the OS cursor is enabled ONCE by StartNewGame when the intro
    // arms — never per-frame here. Re-issuing glfwSetInputMode every
    // frame while leaving GLFW_CURSOR_DISABLED kept re-asserting the
    // cursor mode and made the pointer lag/stick near centre.
    m_background.Update(dt, m_camera);
    for (Asteroid& asteroid : m_asteroids)
    {
        asteroid.Update(dt);
    }

    const int lineIndex =
        std::clamp(m_storylineLine, 0, STORYLINE_LINE_COUNT - 1);
    const char* line = STORYLINE_LINES[lineIndex];
    const float lineLength =
        static_cast<float>(std::char_traits<char>::length(line));
    if (m_storylineReveal < lineLength)
    {
        m_storylineReveal = std::min(
            lineLength,
            m_storylineReveal + dt * STORYLINE_TYPE_CHARS_PER_SECOND);
    }

    if (!IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        return;
    }
    // SKIP wins over dialogue advance and works mid-typing; the click is
    // consumed here so it can never also advance a sentence.
    if (PointInStorySkip(GetMousePosition()))
    {
        FinishStoryline();
        return;
    }
    if (m_storylineReveal < lineLength)
    {
        m_storylineReveal = lineLength;   // click completes the line
    }
    else if (lineIndex + 1 < STORYLINE_LINE_COUNT)
    {
        m_storylineLine = lineIndex + 1;  // next sentence types fresh
        m_storylineReveal = 0.0f;
    }
    else
    {
        // Final sentence fully shown + click: end the intro.
        FinishStoryline();
    }
}

// ----------------------------------------------------------------------------
// FinishStoryline — shared exit for both storyline endings (final
// sentence click-through and the SKIP button): disarm the intro, arm the
// Wave-1 fade, and hand the cursor back to the gameplay reticle. Runs at
// most once because the arming flag is cleared on the same frame.
// ----------------------------------------------------------------------------
void Game::FinishStoryline()
{
    m_storylineTimer = 0.0f;
    m_storylineFadeTimer = STORYLINE_FADE_DURATION;
    DisableCursor();
}

// ----------------------------------------------------------------------------
// StartNewGame — Main Menu START. Resets every run-scoped value through the
// same path the Testing Menu's Wave-1 jump uses (freshRun=true, no testing
// grants): lives restored, Game Over cleared, score + run timer zeroed,
// dead player revived, and Wave 1 re-enters via its normal announcement.
// Persistent records (highscore.txt) are untouched. Pause/dev-menu flags
// are cleared defensively — neither can be open while the menu owns input.
// ----------------------------------------------------------------------------
void Game::StartNewGame()
{
    m_paused = false;
    m_devMenuOpen = false;
    m_devMenuSelection = 0;
    // Hand control back to gameplay: hide the OS cursor for the reticle.
    DisableCursor();
    DevJumpToWave(1, false, true);
    // Fresh run only: the storyline dialogue precedes Wave 1's
    // announcement. m_storylineTimer is an arming flag (>0 = intro
    // active), not a countdown — the player controls its lifetime.
    m_storylineTimer = 1.0f;
    m_storylineLine = 0;
    m_storylineReveal = 0.0f;
    // The intro is mouse-driven and the reticle stays suppressed for its
    // whole duration, so hand the OS cursor back exactly once here —
    // per-frame re-assertion in UpdateStoryline caused cursor lag.
    EnableCursor();
}

// ----------------------------------------------------------------------------
// QuitGame — Main Menu QUIT. The window/audio are closed before exit so the
// process terminates cleanly; Game's destructor is not required to run for
// a quit action.
// ----------------------------------------------------------------------------
void Game::QuitGame()
{
    CloseWindow();
    CloseAudioDevice();
    std::exit(EXIT_SUCCESS);
}

void Game::DrawDevMenu() const
{
    // Centered developer panel — same font family and color language as
    // the HUD (gold title, yellow selection), deliberately plain so it
    // reads as a test tool rather than game UI.
    constexpr int FONT_SIZE = 20;
    constexpr int ROW_H = 32;
    constexpr int PANEL_W = 360;
    constexpr int PANEL_H = 78 + ROW_H * 8 + 34;

    const int px = (m_screenWidth - PANEL_W) / 2;
    const int py = (m_screenHeight - PANEL_H) / 2;

    DrawRectangle(px, py, PANEL_W, PANEL_H, Color{ 8, 14, 30, 235 });
    DrawRectangleLines(px, py, PANEL_W, PANEL_H, Color{ 70, 110, 200, 255 });

    constexpr const char* TITLE = "DEVELOPER TESTING MENU";
    DrawText(TITLE,
             px + (PANEL_W - MeasureText(TITLE, 22)) / 2, py + 16, 22, GOLD);

    static constexpr const char* ITEMS[] = { "WAVE 1", "WAVE 2", "WAVE 3",
                                             "WAVE 4", "WAVE 5",
                                             "FINAL BOSS", "CODE VICTORY",
                                             "BACK" };
    for (int i = 0; i < 8; ++i)
    {
        const bool sel = (i == m_devMenuSelection);
        const Color col = sel ? YELLOW : LIGHTGRAY;
        DrawText(sel ? ">" : " ", px + 30, py + 60 + i * ROW_H, FONT_SIZE, col);
        const int labelW = MeasureText(ITEMS[i], FONT_SIZE);
        DrawText(ITEMS[i], px + 56 + (PANEL_W - 56 - labelW) / 2,
                 py + 60 + i * ROW_H, FONT_SIZE, col);
    }

    constexpr const char* HINT = "UP/DOWN select - ENTER confirm - ESC/F10 close";
    DrawText(HINT,
             px + (PANEL_W - MeasureText(HINT, 12)) / 2,
             py + PANEL_H - 24, 12, GRAY);
}

// ----------------------------------------------------------------------------
// ResolveW3Collisions — Wave-3 non-player destruction rules
// Roster enemies obey the same collision contract as the Bomber: contact
// with an asteroid or another enemy destroys BOTH parties (each plays its
// own matched destruction strip); contact with the player damages the
// player and destroys the enemy (handled in CheckEnemyPlayerContacts).
// All of these are ENVIRONMENTAL deaths — Destroy() preserves HP and the
// respawn timers bring the hull back; no score, no kill credit.
// ----------------------------------------------------------------------------
void Game::ResolveW3Collisions()
{
    if (m_player.m_isDead || m_transportTimer > 0.0f ||
        m_enemiesSuppressed || m_respawnPrepTimer > 0.0f)
    {
        return;
    }
    EnemyBomber* bombers[] = { &m_bomber, &m_bomber2 };
    ResolveRosterCollisions(m_w3Roster, bombers, 2);

    // Targeted bomber vs asteroids (the environmental bomber's asteroid
    // rule already runs inside ResolveBomberMutualDestruction).
    if (!m_bomber2.IsDestroyed())
    {
        for (Asteroid& asteroid : m_asteroids)
        {
            if (asteroid.IsDestroyed() ||
                !m_bomber2.Touches(asteroid.position, asteroid.collisionRadius))
            {
                continue;
            }
            const Vector2 contact = {
                (m_bomber2.position.x + asteroid.position.x) * 0.5f,
                (m_bomber2.position.y + asteroid.position.y) * 0.5f };
            SpawnAsteroidExplosion(contact, m_bomber2.radius + asteroid.collisionRadius);
            SpawnAsteroidBlast(contact, m_bomber2.radius + asteroid.collisionRadius);
            SpawnAsteroidDebris(contact, m_bomber2.radius + asteroid.collisionRadius);
            TriggerAsteroidExplosionSound();
            asteroid.TakeDamage(99999.0f);
            SpawnEnemyExplosion(m_bomber2.position, 3, m_bomber2.m_visualVariant,
                                ENEMY3_DRAW_SIZE);
            m_bomber2.Destroy();
            break;
        }
    }
}

// ----------------------------------------------------------------------------
// ResolveW4Collisions — Wave 4's non-player destruction pass: the shared
// roster rules with BOTH tactical bombers, plus the second bomber's own
// asteroid rule (m_bomber's asteroid rule already runs inside
// ResolveBomberMutualDestruction). Mirrors ResolveW3Collisions exactly.
// ----------------------------------------------------------------------------
void Game::ResolveW4Collisions()
{
    if (m_player.m_isDead || m_transportTimer > 0.0f ||
        m_enemiesSuppressed || m_respawnPrepTimer > 0.0f)
    {
        return;
    }
    EnemyBomber* bombers[] = { &m_bomber, &m_bomber2 };
    ResolveRosterCollisions(m_w4Roster, bombers, 2);

    // Second tactical bomber vs asteroids — same mutual rule as Wave 3.
    if (!m_bomber2.IsDestroyed())
    {
        for (Asteroid& asteroid : m_asteroids)
        {
            if (asteroid.IsDestroyed() ||
                !m_bomber2.Touches(asteroid.position, asteroid.collisionRadius))
            {
                continue;
            }
            const Vector2 contact = {
                (m_bomber2.position.x + asteroid.position.x) * 0.5f,
                (m_bomber2.position.y + asteroid.position.y) * 0.5f };
            SpawnAsteroidExplosion(contact, m_bomber2.radius + asteroid.collisionRadius);
            SpawnAsteroidBlast(contact, m_bomber2.radius + asteroid.collisionRadius);
            SpawnAsteroidDebris(contact, m_bomber2.radius + asteroid.collisionRadius);
            TriggerAsteroidExplosionSound();
            asteroid.TakeDamage(99999.0f);
            SpawnEnemyExplosion(m_bomber2.position, 3, m_bomber2.m_visualVariant,
                                ENEMY3_DRAW_SIZE);
            m_bomber2.Destroy();
            break;
        }
    }
}

// ----------------------------------------------------------------------------
// ResolveRosterCollisions - shared non-player destruction rules for the
// roster waves (Waves 3 and 4). Roster enemies obey the same collision
// contract as the Bomber: contact with an asteroid or another enemy
// destroys BOTH parties (each plays its own matched destruction strip);
// contact with the player damages the player and destroys the enemy
// (handled in CheckEnemyPlayerContacts). All of these are ENVIRONMENTAL
// deaths - Destroy() preserves HP and the respawn timers bring the hull
// back; no score, no kill credit. bombers[] lists the wave's Type 3
// combatants (W3: both; W4: the tactical bomber only) for roster-vs-
// bomber mutual destruction and bomber-vs-bomber pairs.
// ----------------------------------------------------------------------------
void Game::ResolveRosterCollisions(std::vector<W3EnemySlot>& roster,
                                   EnemyBomber** bombers, int bomberCount)
{
    if (m_player.m_isDead || m_transportTimer > 0.0f ||
        m_enemiesSuppressed || m_respawnPrepTimer > 0.0f)
    {
        return;
    }

    // Enemy and EnemyInterceptor share no base class - dispatch through
    // a generic lambda so each call site stays type-correct.
    auto withEnemy = [](W3EnemySlot& s, auto&& fn)
    {
        if (s.t1) fn(*s.t1); else fn(*s.t2);
    };
    auto slotAlive = [](const W3EnemySlot& s)
    {
        return s.state == 1 &&
               ((s.t1 && !s.t1->IsDestroyed()) ||
                (s.t2 && !s.t2->IsDestroyed()));
    };

    // Roster vs asteroids: both explode at the contact point.
    for (W3EnemySlot& s : roster)
    {
        if (!slotAlive(s)) continue;
        for (Asteroid& asteroid : m_asteroids)
        {
            bool hit = false;
            withEnemy(s, [&](auto& enemy)
            {
                hit = !asteroid.IsDestroyed() &&
                      enemy.Touches(asteroid.position, asteroid.collisionRadius);
            });
            if (!hit) continue;
            Vector2 enemyPos; float enemyRadius = 0.0f;
            withEnemy(s, [&](auto& enemy)
            {
                enemyPos = enemy.position;
                enemyRadius = enemy.radius;
            });
            const Vector2 contact = {
                (enemyPos.x + asteroid.position.x) * 0.5f,
                (enemyPos.y + asteroid.position.y) * 0.5f };
            SpawnAsteroidExplosion(contact, enemyRadius + asteroid.collisionRadius);
            SpawnAsteroidBlast(contact, enemyRadius + asteroid.collisionRadius);
            SpawnAsteroidDebris(contact, enemyRadius + asteroid.collisionRadius);
            TriggerAsteroidExplosionSound();
            asteroid.TakeDamage(99999.0f);
            SpawnEnemyExplosion(enemyPos, s.type, s.form,
                                s.type == 1 ? ENEMY_DRAW_SIZE : ENEMY2_DRAW_SIZE);
            withEnemy(s, [](auto& enemy) { enemy.Destroy(); });
            break; // one asteroid kill per enemy per frame
        }
    }

    // Roster vs roster: both explode.
    for (size_t i = 0; i < roster.size(); ++i)
    {
        if (!slotAlive(roster[i])) continue;
        for (size_t j = i + 1; j < roster.size(); ++j)
        {
            if (!slotAlive(roster[j])) continue;
            bool touch = false;
            Vector2 posA, posB; float radA = 0.0f, radB = 0.0f;
            withEnemy(roster[i], [&](auto& a)
            {
                withEnemy(roster[j], [&](auto& b)
                {
                    touch = a.Touches(b.position, b.radius);
                    posA = a.position; posB = b.position;
                    radA = a.radius;   radB = b.radius;
                });
            });
            if (!touch) continue;
            (void)radA; (void)radB;
            SpawnEnemyExplosion(posA, roster[i].type, roster[i].form,
                                roster[i].type == 1 ? ENEMY_DRAW_SIZE : ENEMY2_DRAW_SIZE);
            SpawnEnemyExplosion(posB, roster[j].type, roster[j].form,
                                roster[j].type == 1 ? ENEMY_DRAW_SIZE : ENEMY2_DRAW_SIZE);
            TriggerAsteroidExplosionSound();
            withEnemy(roster[i], [](auto& e) { e.Destroy(); });
            withEnemy(roster[j], [](auto& e) { e.Destroy(); });
        }
    }

    // Roster vs each bomber: mutual destruction.
    for (W3EnemySlot& s : roster)
    {
        if (!slotAlive(s)) continue;
        for (int b = 0; b < bomberCount; ++b)
        {
            EnemyBomber& bomber = *bombers[b];
            if (bomber.IsDestroyed()) continue;
            bool touch = false;
            Vector2 enemyPos;
            withEnemy(s, [&](auto& enemy)
            {
                touch = enemy.Touches(bomber.position, bomber.radius);
                enemyPos = enemy.position;
            });
            if (!touch) continue;
            SpawnEnemyExplosion(enemyPos, s.type, s.form,
                                s.type == 1 ? ENEMY_DRAW_SIZE : ENEMY2_DRAW_SIZE);
            SpawnEnemyExplosion(bomber.position, 3, bomber.m_visualVariant,
                                ENEMY3_DRAW_SIZE);
            TriggerAsteroidExplosionSound();
            withEnemy(s, [](auto& enemy) { enemy.Destroy(); });
            bomber.Destroy();
        }
    }

    // Bomber vs bomber: mutual destruction (no-op for single-bomber waves).
    for (int i = 0; i < bomberCount; ++i)
    {
        for (int j = i + 1; j < bomberCount; ++j)
        {
            EnemyBomber& a = *bombers[i];
            EnemyBomber& b = *bombers[j];
            if (a.IsDestroyed() || b.IsDestroyed() ||
                !a.Touches(b.position, b.radius))
            {
                continue;
            }
            SpawnEnemyExplosion(a.position, 3, a.m_visualVariant,  ENEMY3_DRAW_SIZE);
            SpawnEnemyExplosion(b.position, 3, b.m_visualVariant, ENEMY3_DRAW_SIZE);
            TriggerAsteroidExplosionSound();
            a.Destroy();
            b.Destroy();
        }
    }
}

// ----------------------------------------------------------------------------
// W3KillCredit - Wave-3 entry point for a roster enemy's GENUINE player kill.
// ----------------------------------------------------------------------------
void Game::W3KillCredit(W3EnemySlot& slot)
{
    RosterKillCredit(slot, m_w3T1Kills, m_w3T2Kills);
}

// ----------------------------------------------------------------------------
// RosterKillCredit - shared genuine-kill bookkeeping for the roster waves
// (Waves 3 and 4). Awards score once, counts toward the wave's own
// per-type requirement, marks the slot permanently Defeated (state 2 -
// never respawns, never re-counts), and plays the matched destruction
// strip. Environmental deaths never reach this - they keep state 1 and
// respawn through the roster respawn pass.
// ----------------------------------------------------------------------------
void Game::RosterKillCredit(W3EnemySlot& slot, int& t1Kills, int& t2Kills)
{
    slot.state = 2;
    slot.counted = true;
    if (slot.t1)
    {
        m_score += ENEMY1_KILL_SCORE;
        ++t1Kills;
        SpawnEnemyExplosion(slot.t1->position, 1, slot.t1->m_visualVariant,
                            ENEMY_DRAW_SIZE);
    }
    else
    {
        m_score += ENEMY2_KILL_SCORE;
        ++t2Kills;
        SpawnEnemyExplosion(slot.t2->position, 2, slot.t2->m_visualVariant,
                            ENEMY2_DRAW_SIZE);
    }
}


bool Game::BomberActive() const
{
    // The Bomber exists from the Fighter stage onward (it spawned with the
    // Fighter) and stays active in the post-wave sandbox.
    return m_wave1Stage != WaveStage::Announcement;
}

void Game::AccumulateBomberAvoidance(Vector2& avoid, Vector2 originPos,
                                     float originRadius, Vector2 hazardPos,
                                     float hazardRadius) const
{
    const float dx = originPos.x - hazardPos.x;
    const float dy = originPos.y - hazardPos.y;
    const float dist = std::hypot(dx, dy);
    const float reach = hazardRadius + originRadius + BOMBER_AVOID_MARGIN;
    if (dist <= 0.001f || dist >= reach)
    {
        return;
    }
    // Weight peaks at contact and fades to zero at the margin edge;
    // dividing by dist converts to a unit-direction contribution.
    const float weight = BOMBER_AVOID_STRENGTH * (1.0f - dist / reach) / dist;
    avoid.x += dx * weight;
    avoid.y += dy * weight;
}

// ----------------------------------------------------------------------------
// Bomber (Type 3) Spawn & Respawn
// ----------------------------------------------------------------------------

// Finds a random spawn position in a ring around the player — anywhere in
// the infinite world within [BOMBER_MIN_PLAYER_DIST, +8000wu], any
// direction. The Bomber is still meant to be discovered by exploration.
bool Game::TryFindBomberSpawnPos(Vector2& outPos) const
{
    const float minPlayerDistSq = BOMBER_MIN_PLAYER_DIST * BOMBER_MIN_PLAYER_DIST;

    for (int attempt = 0; attempt < BOMBER_SPAWN_MAX_ATTEMPTS; ++attempt)
    {
        const float angle = static_cast<float>(GetRandomValue(0, 628)) / 100.0f;
        const float dist = BOMBER_MIN_PLAYER_DIST +
            static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f * 8000.0f;

        const Vector2 pos = {
            m_player.m_position.x + std::cos(angle) * dist,
            m_player.m_position.y + std::sin(angle) * dist
        };

        const float dx = pos.x - m_player.m_position.x;
        const float dy = pos.y - m_player.m_position.y;
        if (dx * dx + dy * dy >= minPlayerDistSq)
        {
            // Keep the Bomber off galaxy centers — every galaxy is a portal.
            float gx, gy;
            if (GalaxyField::GalaxyCenterNear(pos.x, pos.y,
                                              GALAXY_ENTITY_CLEAR, gx, gy))
            {
                continue;
            }

            // Keep the spawn clear of asteroids — materializing inside or
            // beside a rock would be an instant mutual-destruction kill.
            bool rockOverlap = false;
            for (const Asteroid& a : m_asteroids)
            {
                if (a.IsDestroyed())
                {
                    continue;
                }
                const float reach = a.collisionRadius +
                                    BOMBER_SPAWN_ASTEROID_CLEARANCE;
                const float adx = pos.x - a.position.x;
                const float ady = pos.y - a.position.y;
                if (adx * adx + ady * ady < reach * reach)
                {
                    rockOverlap = true;
                    break;
                }
            }
            if (rockOverlap)
            {
                continue;
            }

            outPos = pos;
            return true;
        }
    }

    return false;
}

void Game::UpdateBomberRespawn(float dt)
{
    // Same lifecycle pattern as Types 1/2, but the spawn point depends on
    // the stage: during Wave 1 the replacement appears inside the camera
    // view like every other wave enemy (clear of asteroids and live
    // enemies — materializing inside either would be an instant
    // mutual-destruction kill); only the post-wave sandbox uses the
    // random ring around the player. RespawnAt preserves m_waveMode, so
    // a wave Bomber returns with its camera bounds and 6s bomb cadence —
    // bomb behavior only stops after its genuine player-caused defeat.
    if (m_bomber.IsDestroyed())
    {
        // A GENUINE player kill retires the Bomber for the rest of its
        // wave — it must never respawn while that wave is still active,
        // or it could be shot again for duplicate score. Only
        // environmental deaths (ram, mutual destruction) may return it
        // mid-wave. Post-wave the sandbox respawn is unconditional,
        // matching every other enemy. Wave 2 uses its own flag.
        const bool waveRetired =
            ((m_wave1Stage != WaveStage::Complete) && m_t3Defeated) ||
            ((m_wave2Stage == Wave2Stage::MiniWave1 ||
              m_wave2Stage == Wave2Stage::MiniWave2) && m_w2T3Defeated) ||
            // Wave 4's completion is permanent: its tactical bombers were
            // genuinely defeated to finish the wave, so they must never
            // re-enter play — no Wave-4 respawning or attack scheduling
            // after Complete. A dev-menu jump resets stage + flags together.
            ((m_wave4Stage == Wave4Stage::Complete) && m_w4T3Defeated &&
             m_w4T3bDefeated);
        if (!waveRetired)
        {
            m_bomberRespawnTimer -= dt;
        }
        if (!waveRetired && m_bomberRespawnTimer <= 0.0f)
        {
            // Live-enemy positions the in-view spawn must avoid.
            std::vector<Vector2> avoid;
            auto addIfAlive = [&](const auto& enemy, bool enabled)
            {
                if (enabled && !enemy.IsDestroyed())
                {
                    avoid.push_back(enemy.position);
                }
            };
            addIfAlive(m_testEnemy,      m_enemy1Enabled);
            addIfAlive(m_frigate,        m_frigateEnabled);
            addIfAlive(m_torpedoShip,    m_torpedoEnabled);
            addIfAlive(m_testEnemy2,     m_enemy2Enabled);
            addIfAlive(m_enemy2Frigate,  m_enemy2FrigateEnabled);
            addIfAlive(m_enemy2Fighter,  m_enemy2FighterEnabled);

            // In-view spawn while ANY wave is active (Wave 1 stages, the
            // Wave-2 prep hold, or either mini-wave); the world-ring spawn
            // is reserved for the post-wave sandbox.
            const bool waveActive =
                (m_wave1Stage != WaveStage::Complete) ||
                (m_wave2Stage != Wave2Stage::Inactive &&
                 m_wave2Stage != Wave2Stage::Complete);

            for (int attempt = 0; attempt < 10; ++attempt)
            {
                Vector2 pos;
                const bool found =
                    waveActive
                        ? TryFindEnemySpawnPos(m_camera.target, avoid, pos,
                                               BOMBER_SPAWN_ASTEROID_CLEARANCE)
                        : TryFindBomberSpawnPos(pos);
                if (!found)
                {
                    break; // no valid spot — retry next frame
                }
                m_bomber.RespawnAt(pos);
                m_bomberRespawnTimer = BOMBER_RESPAWN_DELAY;
                break;
            }
        }
    }
    else
    {
        m_bomberRespawnTimer = BOMBER_RESPAWN_DELAY; // re-arm for next death
    }
}

void Game::UpdateBombs(float dt)
{
    // Bombs are independent entities: they keep flying toward their locked
    // targets even if the Bomber that launched them is destroyed.
    for (Bomb& bomb : m_bombs)
    {
        bomb.Update(dt);

        // Detonation: the bomb flags its finale exactly once. Game owns
        // the Fighter Destruction finale (frames 3+, centered on the blast
        // point) and the blast check — if the player is inside the radius
        // AT THAT MOMENT, apply damage through the existing TakeDamage path.
        Vector2 blastCenter;
        if (bomb.ConsumeDetonation(blastCenter) &&
            m_transportTimer <= 0.0f &&
            !m_enemiesSuppressed && m_respawnPrepTimer <= 0.0f)
        {
            // Fighter Destruction sheet (enemy 1 pack), frames 3..end,
            // drawn centered exactly on the bomb's detonation position.
            SpawnBombExplosion(blastCenter, bomb.BlastRadius() * 2.0f);

            // Major impact: bomb blast reaching the player kicks the camera
            // (shielded or not — the explosion itself is the event).
            if (bomb.IsInsideBlast(m_player.m_position))
            {
                AddCameraShake(SHAKE_BOMB);
                bomb.ApplyBlastToPlayer(m_player);
            }
        }
    }

    // Remove finished bombs (sequence complete or lifetime expired)
    m_bombs.erase(std::remove_if(m_bombs.begin(), m_bombs.end(),
        [](const Bomb& bomb) { return bomb.IsFinished(); }),
        m_bombs.end());
}

// ----------------------------------------------------------------------------
// Asteroids
// ----------------------------------------------------------------------------

void Game::SpawnAsteroid()
{
    if (m_asteroids.size() >= ASTEROID_FIELD_TARGET)
    {
        return; // caller retries shortly
    }

    // Weighted size roll: small and medium rocks only — the Large class
    // is excluded from gameplay entirely (its sprites/assets remain).
    // The 50/35 small/medium weights are kept proportional (50/50).
    const int roll = GetRandomValue(0, 99);
    const AsteroidSizeClass cls =
        (roll < 50) ? AsteroidSizeClass::Small : AsteroidSizeClass::Medium;
    const float classRadius = Asteroid::RadiusForClass(cls);

    float speedMin, speedMax;
    switch (cls)
    {
    case AsteroidSizeClass::Small:  speedMin = ASTEROID_SPEED_SMALL_MIN;  speedMax = ASTEROID_SPEED_SMALL_MAX;  break;
    case AsteroidSizeClass::Medium: speedMin = ASTEROID_SPEED_MEDIUM_MIN; speedMax = ASTEROID_SPEED_MEDIUM_MAX; break;
    default:                        speedMin = ASTEROID_SPEED_LARGE_MIN;  speedMax = ASTEROID_SPEED_LARGE_MAX;  break;
    }
    const float jitter = 1.0f + (static_cast<float>(GetRandomValue(-100, 100)) / 100.0f) * ASTEROID_SPEED_JITTER;
    const float speed = (speedMin + static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f * (speedMax - speedMin)) * jitter;

    const float minPlayerDistSq = ASTEROID_SPAWN_MIN_PLAYER_DIST * ASTEROID_SPAWN_MIN_PLAYER_DIST;

    // Infinite world: spawn inside the camera's view expanded by
    // ASTEROID_SPAWN_VIEW_MARGIN so fresh rocks appear at screen edges.
    // Rejected if too close to the player or if it would overlap an
    // existing asteroid (keeps initial placement clean).
    const float halfViewW = m_camera.offset.x / m_camera.zoom;
    const float halfViewH = m_camera.offset.y / m_camera.zoom;
    const float viewMinX = m_camera.target.x - halfViewW - ASTEROID_SPAWN_VIEW_MARGIN;
    const float viewMaxX = m_camera.target.x + halfViewW + ASTEROID_SPAWN_VIEW_MARGIN;
    const float viewMinY = m_camera.target.y - halfViewH - ASTEROID_SPAWN_VIEW_MARGIN;
    const float viewMaxY = m_camera.target.y + halfViewH + ASTEROID_SPAWN_VIEW_MARGIN;

    for (int attempt = 0; attempt < ASTEROID_SPAWN_MAX_ATTEMPTS; ++attempt)
    {
        const float rx = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
        const float ry = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
        const Vector2 pos = {
            viewMinX + rx * (viewMaxX - viewMinX),
            viewMinY + ry * (viewMaxY - viewMinY)
        };

        const float pdx = pos.x - m_player.m_position.x;
        const float pdy = pos.y - m_player.m_position.y;
        if (pdx * pdx + pdy * pdy < minPlayerDistSq)
        {
            continue;
        }

        bool overlaps = false;
        for (const Asteroid& other : m_asteroids)
        {
            if (other.IsDestroyed())
            {
                continue;
            }
            const float reach = classRadius + other.collisionRadius + ASTEROID_MIN_SEPARATION_GAP;
            const float dx = pos.x - other.position.x;
            const float dy = pos.y - other.position.y;
            if (dx * dx + dy * dy < reach * reach)
            {
                overlaps = true;
                break;
            }
        }
        if (overlaps)
        {
            continue;
        }

        // Keep asteroids off galaxy centers — every galaxy is a portal.
        {
            float gx, gy;
            if (GalaxyField::GalaxyCenterNear(pos.x, pos.y,
                                              GALAXY_ENTITY_CLEAR, gx, gy))
            {
                continue;
            }
        }

        // Random drift direction — field rocks wander the arena freely.
        const float angle = static_cast<float>(GetRandomValue(0, 628)) / 100.0f;
        const Vector2 velocity = { std::cos(angle) * speed, std::sin(angle) * speed };

        m_asteroids.emplace_back(pos, velocity, cls);
        return;
    }
    // No valid spot this attempt — skipped safely, retried on next tick.
}

void Game::UpdateAsteroids(float dt)
{
    // Population trickle: keeps the world-wide field topped up at random
    // positions far from the player. Runs regardless of player state —
    // the field is environmental and never freezes. During critical
    // health (<=10%, alive) the refill cadence quickens moderately; the
    // interval is re-armed to a fixed value each tick, so the faster rate
    // cannot accumulate or compound.
    m_asteroidSpawnTimer -= dt;
    if (m_asteroidSpawnTimer <= 0.0f)
    {
        if (static_cast<int>(m_asteroids.size()) < ASTEROID_FIELD_TARGET)
        {
            SpawnAsteroid();
        }
        const bool critical = !m_player.m_isDead &&
                              m_player.m_health <= CRITICAL_HEALTH_THRESHOLD;
        m_asteroidSpawnTimer = critical ? ASTEROID_RESPAWN_INTERVAL_CRITICAL
                                        : ASTEROID_RESPAWN_INTERVAL;
    }

    // Move + rotate every asteroid (dt-driven, frame-rate independent)
    for (Asteroid& asteroid : m_asteroids)
    {
        asteroid.Update(dt);
    }

    // Cull destroyed corpses and rocks that drifted too far from the
    // camera — keeps the field local to the explored region and the
    // population bounded during infinite travel.
    const float cullDistSq = ASTEROID_CULL_DISTANCE * ASTEROID_CULL_DISTANCE;
    m_asteroids.erase(std::remove_if(m_asteroids.begin(), m_asteroids.end(),
        [&](const Asteroid& a)
        {
            const float cdx = a.position.x - m_camera.target.x;
            const float cdy = a.position.y - m_camera.target.y;
            return a.IsDestroyed() || (cdx * cdx + cdy * cdy > cullDistSq);
        }),
        m_asteroids.end());

    // Asteroid-asteroid physical collisions: contact destroys BOTH rocks
    // in a single explosion at the contact point. Each pair is visited
    // once per frame (i<j), destroyed rocks are skipped immediately, and
    // the per-frame blast cap prevents chain-reaction meltdowns.
    CollideAsteroidPairs();

    // Final Round: asteroids reaching the boss detonate on contact —
    // environmental destruction only; the boss takes NO damage from them.
    if ((m_finalRoundStage == FinalRoundStage::Intro ||
         m_finalRoundStage == FinalRoundStage::Active) &&
        m_boss.IsAlive())
    {
        for (Asteroid& asteroid : m_asteroids)
        {
            if (asteroid.IsDestroyed())
            {
                continue;
            }
            if (asteroid.Touches(m_boss.m_position, Boss::BOSS_ZONE_RADIUS))
            {
                const float reach = asteroid.collisionRadius * 2.0f;
                SpawnAsteroidExplosion(asteroid.position, reach);
                SpawnAsteroidBlast(asteroid.position, reach * 0.5f);
                SpawnAsteroidDebris(asteroid.position, reach * 0.5f);
                TriggerAsteroidExplosionSound();
                asteroid.TakeDamage(99999.0f);
            }
        }
    }

    // Solid player collision: push-out + slide, then damage through the
    // existing shield-aware TakeDamage path.
    ResolvePlayerAsteroidContact();

    // Critical-health meteor rain: spawn cadence + flame emission. Runs
    // every frame but only spawns while health is at or below 10%.
    UpdateAsteroidRain(dt);
}

void Game::CollideAsteroidPairs()
{
    int blastsThisFrame = 0;
    const int count = static_cast<int>(m_asteroids.size());

    // Blast audio only fires for collisions inside the camera's view —
    // off-screen rock impacts stay silent.
    const float viewHalfW = m_camera.offset.x / m_camera.zoom;
    const float viewHalfH = m_camera.offset.y / m_camera.zoom;
    const float viewMinX = m_camera.target.x - viewHalfW;
    const float viewMaxX = m_camera.target.x + viewHalfW;
    const float viewMinY = m_camera.target.y - viewHalfH;
    const float viewMaxY = m_camera.target.y + viewHalfH;

    for (int i = 0; i < count; ++i)
    {
        Asteroid& a = m_asteroids[i];
        if (a.IsDestroyed())
        {
            continue;
        }
        for (int j = i + 1; j < count; ++j)
        {
            // A may have been destroyed by an earlier pair in this same
            // pass — a dead rock must not chain-destroy its remaining
            // neighbours or spawn extra explosions for one contact.
            if (a.IsDestroyed())
            {
                break;
            }
            Asteroid& b = m_asteroids[j];
            if (b.IsDestroyed())
            {
                continue;
            }

            const float reach = a.collisionRadius + b.collisionRadius;
            const float dx = b.position.x - a.position.x;
            const float dy = b.position.y - a.position.y;
            const float distSq = dx * dx + dy * dy;
            if (distSq >= reach * reach)
            {
                continue;
            }

            // Contact = both rocks destroyed in ONE explosion at the
            // actual contact point (surface of A toward B). The blast cap
            // keeps simultaneous collisions from stacking dozens of
            // explosions in a single frame.
            if (blastsThisFrame < ASTEROID_MAX_PAIR_BLASTS)
            {
                const float dist = std::sqrt(distSq);
                Vector2 contact = { (a.position.x + b.position.x) * 0.5f,
                                    (a.position.y + b.position.y) * 0.5f };
                if (dist > 0.001f)
                {
                    contact.x = a.position.x + (b.position.x - a.position.x) / dist * a.collisionRadius;
                    contact.y = a.position.y + (b.position.y - a.position.y) / dist * a.collisionRadius;
                }
                const float blastRadius = reach * 0.5f;
                SpawnAsteroidExplosion(contact, reach);
                SpawnAsteroidBlast(contact, blastRadius);
                SpawnAsteroidDebris(contact, blastRadius);
                if (contact.x >= viewMinX && contact.x <= viewMaxX &&
                    contact.y >= viewMinY && contact.y <= viewMaxY)
                {
                    TriggerAsteroidExplosionSound();
                }
                ++blastsThisFrame;
            }

            // Generous damage value guarantees destruction regardless of
            // the rocks' remaining health — the collision itself is fatal.
            a.TakeDamage(99999.0f);
            b.TakeDamage(99999.0f);
        }
    }
    // Corpses are erased by the next UpdateAsteroids cull pass; they are
    // already inert (Touches/Draw/IsDestroyed all reject them).
}

void Game::ResolvePlayerAsteroidContact()
{
    if (m_player.m_isDead || m_transportTimer > 0.0f)
    {
        return; // dead ship is frozen; warp suspends collisions entirely
    }

    // Any active shield — boost, E directional, or healing stone — protects
    // against asteroid DAMAGE and rock destruction, but NOT against the
    // physical obstacle: push-out/slide below still runs so the ship
    // stays blocked. Checked via the real shield timers.
    const bool shielded = m_player.m_isAccelerating ||
                          m_player.m_directionalShieldTimer > 0.0f ||
                          m_player.m_stoneShieldTimer > 0.0f;

    for (Asteroid& asteroid : m_asteroids)
    {
        if (asteroid.IsDestroyed())
        {
            continue;
        }

        const float reach = asteroid.collisionRadius + SHIP_COLLISION_RADIUS + PLAYER_ASTEROID_SKIN;
        const float dx = m_player.m_position.x - asteroid.position.x;
        const float dy = m_player.m_position.y - asteroid.position.y;
        const float distSq = dx * dx + dy * dy;
        if (distSq >= reach * reach)
        {
            // Contact ended — re-arm the shielded-contact sound latch so a
            // fresh touch plays it again.
            asteroid.m_contactSoundLatch = false;
            continue;
        }

        // Solid resolution: push the ship out along the contact normal so
        // it can never overlap or tunnel inside the rock. Recomputed every
        // frame, so diagonal approaches slide along the surface naturally.
        const float dist = std::sqrt(distSq);
        Vector2 normal = { 1.0f, 0.0f }; // fallback for exact-center overlap
        if (dist > 0.001f)
        {
            normal = { dx / dist, dy / dist };
        }
        const float push = reach - dist;
        m_player.m_position.x += normal.x * push;
        m_player.m_position.y += normal.y * push;

        // Remove the velocity component driving INTO the rock so the ship
        // scrapes along the surface instead of jittering against it.
        const float vn = m_player.m_velocity.x * normal.x +
                         m_player.m_velocity.y * normal.y;
        if (vn < 0.0f)
        {
            m_player.m_velocity.x -= normal.x * vn;
            m_player.m_velocity.y -= normal.y * vn;
        }

        // Damage still flows through the existing path: shields are
        // consulted first (ram direction = asteroid -> player), and
        // TakeDamage enforces invulnerability so contact can't multi-hit.
        // An active shield blocks ALL asteroid damage outright.
        if (!shielded && !m_player.ShieldBlocksThreat(normal))
        {
            m_player.TakeDamage(ASTEROID_CONTACT_DAMAGE);
        }

        // Contact destroys the rock — but only when unshielded.
        // Invulnerability gates damage, never the collision; a shield
        // gates both damage AND destruction while still letting the
        // push-out above physically block the ship.
        if (shielded)
        {
            // Shielded contact: "stone touching" plays once per contact
            // entry — the latch holds it silent while the overlap lasts.
            if (!asteroid.m_contactSoundLatch)
            {
                asteroid.m_contactSoundLatch = true;
                PlayStoneTouchSound();
            }
            continue;
        }
        const Vector2 contact = {
            asteroid.position.x + normal.x * asteroid.collisionRadius,
            asteroid.position.y + normal.y * asteroid.collisionRadius
        };
        asteroid.TakeDamage(99999.0f);
        SpawnAsteroidExplosion(contact, asteroid.collisionRadius * 2.0f);
        SpawnAsteroidBlast(contact, asteroid.collisionRadius);
        SpawnAsteroidDebris(contact, asteroid.collisionRadius);
        TriggerAsteroidExplosionSound();
    }
}

// ----------------------------------------------------------------------------
// Critical-health meteor rain
// ----------------------------------------------------------------------------

void Game::SpawnMeteor()
{
    // Spawn band: just above the camera's visible top edge, spread across
    // its full width — computed from the live camera so it tracks the
    // player automatically.
    const float halfViewW = m_camera.offset.x / m_camera.zoom;
    const float halfViewH = m_camera.offset.y / m_camera.zoom;
    const float viewMinX = m_camera.target.x - halfViewW;
    const float viewMaxX = m_camera.target.x + halfViewW;
    const float viewTopY = m_camera.target.y - halfViewH;

    for (int attempt = 0; attempt < RAIN_MAX_SPAWN_ATTEMPTS; ++attempt)
    {
        const float rx = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
        const float x = viewMinX + rx * (viewMaxX - viewMinX);

        // Never drop a rock on the ship's head.
        if (std::fabs(x - m_player.m_position.x) < RAIN_MIN_PLAYER_X)
        {
            continue;
        }

        const float ry = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
        const float y = viewTopY - RAIN_SPAWN_ABOVE_VIEW -
                         ry * RAIN_SPAWN_HEIGHT_JITTER;

        const float speed = RAIN_FALL_SPEED_MIN +
            static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
            (RAIN_FALL_SPEED_MAX - RAIN_FALL_SPEED_MIN);

        // Same small/medium mix as the field — Large stays excluded.
        const AsteroidSizeClass cls =
            (GetRandomValue(0, 99) < 50) ? AsteroidSizeClass::Small
                                         : AsteroidSizeClass::Medium;

        m_asteroids.emplace_back(Vector2{ x, y }, Vector2{ 0.0f, speed }, cls, true);
        return;
    }
}

void Game::UpdateAsteroidRain(float dt)
{
    // Spawn cadence: the timer always ticks (never stalls while critical),
    // and rocks are created whenever health is at or below 10% — the same
    // boundary the enemy-suppression state uses, so the rain covers the
    // whole critical-health window including exactly 10%.
    m_rainSpawnTimer -= dt;
    if (m_rainSpawnTimer <= 0.0f)
    {
        m_rainSpawnTimer = RAIN_SPAWN_INTERVAL_MIN +
            static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
            (RAIN_SPAWN_INTERVAL_MAX - RAIN_SPAWN_INTERVAL_MIN);

        const bool critical = !m_player.m_isDead &&
                              m_player.m_health <= RAIN_HEALTH_THRESHOLD;
        if (critical)
        {
            int liveMeteors = 0;
            for (const Asteroid& a : m_asteroids)
            {
                if (a.isMeteor && !a.IsDestroyed())
                {
                    ++liveMeteors;
                }
            }
            if (liveMeteors < RAIN_MAX_METEORS)
            {
                SpawnMeteor();
            }
        }
    }

    // Flame emission: two motes per live meteor per frame. They spawn at
    // the rock and drift only slightly, so the fast-falling rock leaves a
    // short trail above itself — reads as a meteor entering the atmosphere.
    if (m_meteorFlames.size() < FLAME_MAX_PARTICLES)
    {
        static const Color FLAME_COLORS[] =
        {
            { 255, 140,  40, 255 },  // orange
            { 255, 200,  70, 255 },  // yellow
            { 235,  80,  25, 255 },  // red-orange
            { 255, 110,  30, 255 },  // deep ember
        };
        constexpr int FLAME_COLOR_COUNT =
            sizeof(FLAME_COLORS) / sizeof(FLAME_COLORS[0]);

        for (const Asteroid& a : m_asteroids)
        {
            if (!a.isMeteor || a.IsDestroyed())
            {
                continue;
            }
            for (int i = 0; i < 2; ++i)
            {
                MeteorFlame mote;
                mote.position = {
                    a.position.x + static_cast<float>(GetRandomValue(-8, 8)),
                    a.position.y + static_cast<float>(GetRandomValue(-8, 8))
                };
                mote.velocity = {
                    static_cast<float>(GetRandomValue(-30, 30)),
                    30.0f + static_cast<float>(GetRandomValue(0, 60))
                };
                mote.maxLife = 0.25f +
                    static_cast<float>(GetRandomValue(0, 100)) / 100.0f * 0.20f;
                mote.life = mote.maxLife;
                mote.size = 1.8f +
                    static_cast<float>(GetRandomValue(0, 30)) / 10.0f;
                mote.color = FLAME_COLORS[GetRandomValue(0, FLAME_COLOR_COUNT - 1)];
                m_meteorFlames.push_back(mote);
            }
        }
    }
}

// ----------------------------------------------------------------------------
// Galaxy transportation (portal contact only — no key binding)
// ----------------------------------------------------------------------------

void Game::UpdateTransport(float dt)
{
    if (m_transportTimer <= 0.0f)
    {
        return;
    }
    m_transportTimer -= dt;

    // Relocate exactly once, at peak galaxy coverage — the screen is fully
    // covered by the travel visual, so the position swap is invisible.
    // The camera target snaps with the ship; UpdateCamera resumes normal
    // follow immediately afterwards (targets already coincide).
    if (!m_transportRelocated &&
        m_transportTimer <= TRANSPORT_DURATION - TRANSPORT_RELOCATE_AT)
    {
        m_transportRelocated = true;
        Vector2 destination;
        if (TryFindTransportDestination(destination))
        {
            m_player.m_position = destination; // position only — all
            m_camera.target     = destination; // gameplay state preserved
        }
        // No valid spot: the warp still completes visually and the player
        // simply stays put — a safe cancel, never a bad placement.
    }

    if (m_transportTimer < 0.0f)
    {
        m_transportTimer = 0.0f;
    }
}

bool Game::TryFindTransportDestination(Vector2& outPos) const
{
    const float minDistSq = TRANSPORT_MIN_DIST * TRANSPORT_MIN_DIST;

    for (int attempt = 0; attempt < TRANSPORT_MAX_ATTEMPTS; ++attempt)
    {
        // Infinite world: pick a random direction + jump distance from the
        // current position (2.5k–8k world units). Rejection sampling then
        // applies the same min-distance and hazard keep-outs as before.
        const float angle = static_cast<float>(GetRandomValue(0, 628)) / 100.0f;
        const float dist = TRANSPORT_JUMP_MIN +
            static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
            (TRANSPORT_JUMP_MAX - TRANSPORT_JUMP_MIN);
        const Vector2 pos = {
            m_player.m_position.x + std::cos(angle) * dist,
            m_player.m_position.y + std::sin(angle) * dist
        };

        // Must be meaningfully far from the current position.
        const float pdx = pos.x - m_player.m_position.x;
        const float pdy = pos.y - m_player.m_position.y;
        if (pdx * pdx + pdy * pdy < minDistSq)
        {
            continue;
        }

        // Keep-out: every live asteroid (field rocks AND meteors).
        bool blocked = false;
        for (const Asteroid& a : m_asteroids)
        {
            if (a.IsDestroyed())
            {
                continue;
            }
            const float reach = a.collisionRadius + SHIP_COLLISION_RADIUS +
                                TRANSPORT_CLEARANCE;
            const float dx = pos.x - a.position.x;
            const float dy = pos.y - a.position.y;
            if (dx * dx + dy * dy < reach * reach)
            {
                blocked = true;
                break;
            }
        }
        if (blocked)
        {
            continue;
        }

        // Keep-out: live enemies (disabled or destroyed ones are inert).
        const Vector2 enemyPos[] = { m_testEnemy.position,
                                     m_frigate.position,
                                     m_torpedoShip.position,
                                     m_testEnemy2.position,
                                     m_enemy2Frigate.position,
                                     m_enemy2Fighter.position,
                                     m_bomber.position };
        const bool enemyLive[] = {
            m_enemy1Enabled && !m_testEnemy.IsDestroyed(),
            m_frigateEnabled && !m_frigate.IsDestroyed(),
            m_torpedoEnabled && !m_torpedoShip.IsDestroyed(),
            m_enemy2Enabled && !m_testEnemy2.IsDestroyed(),
            m_enemy2FrigateEnabled && !m_enemy2Frigate.IsDestroyed(),
            m_enemy2FighterEnabled && !m_enemy2Fighter.IsDestroyed(),
            !m_bomber.IsDestroyed()
        };
        for (int i = 0; i < 7 && !blocked; ++i)
        {
            if (!enemyLive[i])
            {
                continue;
            }
            const float dx = pos.x - enemyPos[i].x;
            const float dy = pos.y - enemyPos[i].y;
            if (dx * dx + dy * dy < TRANSPORT_CLEARANCE * TRANSPORT_CLEARANCE)
            {
                blocked = true;
            }
        }
        if (blocked)
        {
            continue;
        }

        // Keep-out: galaxy centers (pinned + generated) — landing on a
        // black hole would instantly re-trigger transportation.
        {
            float gx, gy;
            if (GalaxyField::GalaxyCenterNear(pos.x, pos.y,
                                              GALAXY_DEST_CLEAR, gx, gy))
            {
                continue;
            }
        }

        outPos = pos;
        return true;
    }
    return false; // caller cancels the relocation safely
}

void Game::DrawTransportWarp() const
{
    if (m_transportTimer <= 0.0f)
    {
        return;
    }

    // cover: 0 -> 1 -> 0 across the sequence (peak at mid-point).
    const float t = 1.0f - (m_transportTimer / TRANSPORT_DURATION);
    const float cover = (t < 0.5f) ? (t * 2.0f) : ((1.0f - t) * 2.0f);

    // Layer 1: the project's animated galaxy sprite, swelling to fill the
    // screen — the "entering space travel" moment.
    m_background.DrawGalaxyTravel(cover);

    // Layer 2: radial streaks + expanding rings in galaxy blues, selling
    // the sense of motion. All screen-space primitives, alpha-scaled by
    // cover so nothing draws once the warp ends.
    const Vector2 center = { static_cast<float>(m_screenWidth) * 0.5f,
                             static_cast<float>(m_screenHeight) * 0.5f };
    const float diag = std::hypot(static_cast<float>(m_screenWidth),
                                  static_cast<float>(m_screenHeight));
    const float spin = t * 14.0f; // continuous rotation through the warp

    const unsigned char streakA = static_cast<unsigned char>(170.0f * cover);
    const Color streakColor = { 140, 170, 255, streakA };
    for (int i = 0; i < 16; ++i)
    {
        const float ang = spin + static_cast<float>(i) *
                          (6.2831853f / 16.0f);
        const float inner = diag * 0.06f * cover;
        const float outer = diag * (0.42f + 0.10f * cover);
        DrawLineEx({ center.x + std::cos(ang) * inner,
                     center.y + std::sin(ang) * inner },
                   { center.x + std::cos(ang) * outer,
                     center.y + std::sin(ang) * outer },
                   2.0f, streakColor);
    }

    for (int i = 0; i < 5; ++i)
    {
        const float radius = diag * (0.10f + 0.11f * i) *
                             (0.5f + 0.5f * cover);
        const unsigned char ra = static_cast<unsigned char>(
            200.0f * cover * (1.0f - i * 0.15f));
        DrawCircleLinesV(center, radius,
                         Color{ 170, 200, 255, ra });
    }

    // White-hot core flash right at peak coverage.
    if (cover > 0.8f)
    {
        const float f = (cover - 0.8f) / 0.2f;
        DrawCircleV(center, diag * 0.10f * f + 20.0f,
                    Color{ 255, 255, 255,
                           static_cast<unsigned char>(220.0f * f) });
    }
}

// ----------------------------------------------------------------------------
// Black-hole relocation
// ----------------------------------------------------------------------------

void Game::CheckBlackHoleContact(float dt)
{
    if (m_blackHoleCooldown > 0.0f)
    {
        m_blackHoleCooldown -= dt;
        return;
    }

    // No relocation while dead or mid-warp — the hole only acts during
    // normal gameplay.
    if (m_player.m_isDead || m_transportTimer > 0.0f)
    {
        return;
    }

    // EVERY galaxy is a portal: the two pinned landmarks plus all
    // procedurally generated ones (GalaxyField — same deterministic source
    // SpaceBackground renders from, so visuals and trigger never disagree).
    // The trigger is the black-hole core at each galaxy's center; the
    // surrounding spiral visuals do not activate it.
    float holeX = 0.0f, holeY = 0.0f;
    if (!GalaxyField::GalaxyCenterNear(m_player.m_position.x,
                                     m_player.m_position.y,
                                     BLACK_HOLE_RADIUS + SHIP_COLLISION_RADIUS,
                                     holeX, holeY))
    {
        return;
    }

    // Contact registered — arm the cooldown and the 1s screen flash BEFORE
    // relocating so the same overlap can never fire twice, and the flash
    // begins the instant the hole is touched (even if validation fails).
    m_blackHoleCooldown = BLACK_HOLE_COOLDOWN;
    m_blackHoleFlashTimer = BLACK_HOLE_FLASH_DURATION;

    // Reuse the warp destination validator: random in-bounds point,
    // >=1200px away, clear of asteroids and live enemies. On failure the
    // player simply stays — a safe cancel.
    Vector2 destination;
    if (!TryFindTransportDestination(destination))
    {
        return;
    }

    // Relocate instantly, then play the exact respawn materialization
    // sequence at the destination: ship fade-in, converging motes,
    // opening cyan/violet burst (the respawn "screen flash"), closing
    // pulse ring, respawn.wav sting, and engine-bed restart. Only
    // position + camera move — every gameplay variable is preserved.
    m_player.m_position = destination;
    m_camera.target     = destination;
    m_player.ArmRespawnFX();
    m_player.PlayRespawnSound();
    m_player.StopEngineSound();
    m_player.StartEngineSound();

    // Arm the cosmic gathering layer on top of the materialization:
    // clear first so repeated teleports never stack leftover motes.
    m_cosmicGatherTimer = COSMIC_GATHER_DURATION;
    m_cosmicMotes.clear();
}
