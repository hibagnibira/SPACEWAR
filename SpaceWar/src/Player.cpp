// ============================================================================
// File: Player.cpp
// Description: Implementation of the Player spaceship class for SPACEWAR.
//              All movement physics, rotation math, collision constraints,
//              and rendering logic are entirely self-contained.
// ============================================================================
#include "Player.h"
#include "UnlockProgress.h"
#include "UiKit.h"
#include "GameSettings.h"
#include <algorithm>
#include <cmath>
#include <string>

// ----------------------------------------------------------------------------
// Hull sprite configuration
// PNG exports of the Foozle Void Main Ship base damage states, in tier order:
// Full, Slight, Damaged, Very damaged. All are 48x48 RGBA single sprites.
// ----------------------------------------------------------------------------
namespace
{
    // All paths are relative to assets/.
    constexpr const char* HULL_BASE_PATH =
        "player/Foozle_2DS0011_Void_MainShip/Main Ship/Main Ship - Bases/PNGs/";
    constexpr const char* FLAME_BASE_PATH =
        "player/Foozle_2DS0011_Void_MainShip/Main Ship/Main Ship - Engine Effects/PNGs/";

    constexpr const char* HULL_FILES[4] =
    {
        "Main Ship - Base - Full health.png",
        "Main Ship - Base - Slight damage.png",
        "Main Ship - Base - Damaged.png",
        "Main Ship - Base - Very damaged.png"
    };

    // Engine flame strips: 48x48 cells, horizontal layout.
    // Burst Idle = 7 frames; Supercharged Powering/Idle = 4 frames each.
    constexpr const char* FLAME_NORMAL_FILE  = "Main Ship - Engines - Burst Engine - Idle.png";
    constexpr const char* FLAME_SPINUP_FILE  = "Main Ship - Engines - Supercharged Engine - Powering.png";
    constexpr const char* FLAME_BOOST_FILE   = "Main Ship - Engines - Supercharged Engine - Idle.png";

    // Shield strips: all 64x64-cell horizontal animations under Shields/PNGs.
    constexpr const char* SHIELD_BASE_PATH =
        "player/Foozle_2DS0011_Void_MainShip/Main Ship/Main Ship - Shields/PNGs/";
    constexpr const char* SHIELD_ROUND_FILE  = "Main Ship - Shields - Round Shield.png";          // 12f
    constexpr const char* SHIELD_INVIN_FILE  = "Main Ship - Shields - Invincibility Shield.png"; // 10f
    constexpr const char* SHIELD_FRONT_FILE  = "Main Ship - Shields - Front Shield.png";          // 10f
    constexpr const char* SHIELD_FSIDE_FILE  = "Main Ship - Shields - Front and Side Shield.png"; // 6f

    // Weapon strips: 48x48 cells under Weapons/PNGs. Like the hull they are
    // nose-up sprites sharing the ship's cell convention -> same +90 deg
    // facing offset at draw time. Multi-frame strips are fire/recoil anims.
    constexpr const char* WEAPON_BASE_PATH =
        "player/Foozle_2DS0011_Void_MainShip/Main Ship/Main Ship - Weapons/PNGs/";
    constexpr const char* WEAPON_FILES[4] =
    {
        "Main Ship - Weapons - Auto Cannon.png",    // KEY 3 (7f)
        "Main Ship - Weapons - Big Space Gun.png", // KEY 4 (12f)
        "Main Ship - Weapons - Rockets.png",       // KEY 5 (17f)
        "Main Ship - Weapons - Zapper.png"         // KEY 6 (14f)
    };
    constexpr float WEAPON_CELL = 48.0f;
    constexpr float WEAPON_FPS = 18.0f;  // fire animation speed
    // Muzzle ports in 48px weapon-cell coords (nose-up: forward = -y),
    // measured from each weapon sprite's barrel tips:
    //   AutoCannon 1 port, BigSpaceGun 1 port, Rocket 6 ports (3 left/right
    //   pairs, ordered [L1,R1, L2,R2, L3,R3]), Zapper 2 ports.
    constexpr Vector2 WEAPON_MUZZLE_PORTS[4][6] =
    {
        { { 24.0f, 14.0f } },                                            // AutoCannon
        { { 24.0f,  7.0f } },                                            // BigSpaceGun
        { { 17.0f, 17.0f }, { 30.0f, 17.0f },   // Rocket pair 1 (inner)
          { 13.0f, 21.0f }, { 34.0f, 21.0f },   // Rocket pair 2 (middle)
          {  9.0f, 25.0f }, { 38.0f, 25.0f } }, // Rocket pair 3 (outer)
        { { 16.0f,  9.0f }, { 31.0f,  9.0f } }                          // Zapper
    };
    constexpr int WEAPON_MUZZLE_COUNT[4] = { 1, 1, 6, 2 };
    constexpr int   ROCKET_PORT_PAIRS = 3;
    constexpr float ROCKET_BURST_INTERVAL = 0.2f; // 200 ms between paired bursts

    // Weapon mounting: each sprite's art center (measured from frame 0,
    // 48px cell coords) is shifted onto the nose line WEAPON_MOUNT_CELL_Y,
    // forward of the hull body. The weapon reads as hardware attached to
    // the bow instead of an opaque block covering the ship's center.
    constexpr Vector2 WEAPON_ART_CENTER[4] = {
        { 23.5f, 23.0f }, // AutoCannon
        { 23.5f, 17.5f }, // BigSpaceGun
        { 23.5f, 26.5f }, // Rocket
        { 23.5f, 19.5f }  // Zapper
    };
    constexpr float WEAPON_MOUNT_CELL_Y = 15.0f; // mount line, cell px (nose area)
    constexpr float WEAPON_CELL_CENTER  = 24.0f;

    // Cell-space delta that moves weapon `index`'s art center onto the
    // mount line. Used by Draw() (sprite placement) and
    // MuzzleWorldPositions() (port tracking) so they stay in sync.
    inline Vector2 WeaponMountDelta(int index)
    {
        return { WEAPON_CELL_CENTER - WEAPON_ART_CENTER[index].x,
                 WEAPON_MOUNT_CELL_Y - WEAPON_ART_CENTER[index].y };
    }

    // Projectile strips: 32x32 cells, nose-up like the hull. One per weapon,
    // same ordering as WEAPON_FILES.
    constexpr const char* PROJECTILE_BASE_PATH =
        "player/Foozle_2DS0011_Void_MainShip/Main ship weapons/PNGs/";
    constexpr const char* PROJECTILE_FILES[4] =
    {
        "Main ship weapon - Projectile - Auto cannon bullet.png", // 3 (4f)
        "Main ship weapon - Projectile - Big Space Gun.png",     // 4 (10f)
        "Main ship weapon - Projectile - Rocket.png",            // 5 (3f)
        "Main ship weapon - Projectile - Zapper.png"             // 6 (8f)
    };
    constexpr float PROJECTILE_CELL = 32.0f;

    // Render tuning
    constexpr float SHIP_SCALE = 1.15f;          // hull + flame uniform scale (~+15%)

    // Shield effect tuning
    constexpr float STONE_SHIELD_DURATION = 10.0f;  // healing-stone bubble lifetime
    constexpr float DIR_SHIELD_DURATION   = 4.0f;   // E-key shield active time
    constexpr float DIR_SHIELD_COOLDOWN   = 8.0f;   // E-key cooldown (independent of energy)
    constexpr float SHIELD_CELL = 64.0f;            // frame cell size in source px
    constexpr float SHIELD_FPS = 12.0f;             // shield animation speed
    // Per-shield scales chosen so each bubble hugs the ~33px-wide ship sprite
    constexpr float SHIELD_ROUND_SCALE  = 1.30f;    // ~65px bubble around ship
    constexpr float SHIELD_INVIN_SCALE  = 1.25f;    // ~40px rune fitted to hull
    constexpr float SHIELD_DIR_SCALE    = 1.30f;    // front+side arc
    constexpr float FRONT_SHIELD_SCALE  = 1.15f;    // parachute canopy
    // Ship-space anchors (facing-right convention, world px after SHIP_SCALE):
    // hull content nose sits ~16px ahead of center; attach points sit slightly
    // inside so connector lines kiss the hull with no visible gap.
    constexpr Vector2 SHIP_NOSE  = { 16.0f, 0.0f };
    constexpr Vector2 SHIP_FRONT = { 14.0f, 0.0f };
    // Directional block threshold: a threat is "frontal" when the cosine of
    // the angle between its travel direction and the ship's nose is below
    // this value — i.e. anything except a rear ~120-degree cone damages.
    constexpr float SHIELD_BLOCK_DOT = 0.5f;

    // Hull sprite faces UP natively; +90 deg aligns its nose with the
    // atan2 facing convention (0 deg = facing right). raylib rotates in
    // degrees while m_rotation is radians — converted at draw time.
    constexpr float SPRITE_FACING_OFFSET_DEG = 90.0f;
    constexpr float FLAME_CELL = 48.0f;          // frame cell size in source px
    constexpr float FLAME_FPS = 12.0f;           // animation speed, FPS-independent
    // Rear nozzle position in ship space (facing-right convention, unscaled px).
    // Hull art content spans ~x[9..38] of the 48px cell -> rear edge ~= -15 from center.
    constexpr Vector2 NOZZLE_LOCAL = { -15.0f, 0.0f };
    // Point inside each flame cell pinned to the nozzle: top-center of the
    // exhaust sprite so the flame begins at the engine and trails backward.
    constexpr Vector2 FLAME_ATTACH = { 24.0f, 26.0f };

    // Mirrors SpaceBackground::LoadTextureSafe: try assets/ first, then the
    // ../../assets/ fallback used when running from a build output directory.
    Texture2D LoadPlayerTexture(const std::string& relativePath)
    {
        const std::string rootPath = std::string("assets/") + relativePath;
        if (FileExists(rootPath.c_str()))
        {
            return LoadTexture(rootPath.c_str());
        }

        const std::string debugPath = std::string("../../") + rootPath;
        return LoadTexture(debugPath.c_str());
    }

    Texture2D LoadHullTexture(int index)
    {
        return LoadPlayerTexture(std::string(HULL_BASE_PATH) + HULL_FILES[index]);
    }

    Texture2D LoadFlameTexture(const char* fileName)
    {
        return LoadPlayerTexture(std::string(FLAME_BASE_PATH) + fileName);
    }

    // ----------------------------------------------------------------------------
    // Player audio files live under assets/Sound effects/player/ and use the
    // same assets/ -> ../../assets/ fallback as textures.
    // ----------------------------------------------------------------------------
    constexpr const char* SOUND_BASE_PATH = "Sound effects/player/";

    std::string PlayerAudioPath(const char* fileName)
    {
        return std::string(SOUND_BASE_PATH) + fileName;
    }

    Sound LoadPlayerSound(const char* fileName)
    {
        const std::string relativePath = PlayerAudioPath(fileName);
        const std::string rootPath = std::string("assets/") + relativePath;
        if (FileExists(rootPath.c_str()))
        {
            return LoadSound(rootPath.c_str());
        }

        const std::string debugPath = std::string("../../") + rootPath;
        return LoadSound(debugPath.c_str());
    }

    Music LoadPlayerMusic(const char* fileName)
    {
        const std::string relativePath = PlayerAudioPath(fileName);
        const std::string rootPath = std::string("assets/") + relativePath;
        if (FileExists(rootPath.c_str()))
        {
            return LoadMusicStream(rootPath.c_str());
        }

        const std::string debugPath = std::string("../../") + rootPath;
        return LoadMusicStream(debugPath.c_str());
    }

    void PlaySoundSafe(const Sound& sound)
    {
        if (sound.stream.sampleRate > 0)
        {
            PlaySfx(sound); // scaled by the applied SFX volume
        }
    }
}

// ----------------------------------------------------------------------------
// Helper: 2D Vector Rotation
// Transforms a local point by rotating it around the origin (0, 0).
// ----------------------------------------------------------------------------
static inline Vector2 RotateLocalPoint(Vector2 point, float angleRadians)
{
    const float cosAngle = std::cos(angleRadians);
    const float sinAngle = std::sin(angleRadians);


    return Vector2{
        point.x * cosAngle - point.y * sinAngle,
        point.x * sinAngle + point.y * cosAngle
    };
}

// ----------------------------------------------------------------------------
// Constructor
// Initializes the spaceship's internal state completely at creation.
// ----------------------------------------------------------------------------
Player::Player(Vector2 startPosition, float worldWidth, float worldHeight,
               const UnlockProgress* sessionUnlocks)
    : m_position(startPosition)
    , m_velocity{ 0.0f, 0.0f }
    , m_rotation(0.0f)
    , m_acceleration(DEFAULT_ACCELERATION)
    , m_maxSpeed(DEFAULT_MAX_SPEED)
    , m_drag(DEFAULT_DRAG)
    , m_worldWidth(worldWidth)
    , m_worldHeight(worldHeight)
    , m_isThrustingForward(false)
    , m_energy(0.0f)              // starts empty -> auto-recharges
    , m_isAccelerating(false)
    , m_speedCap(DEFAULT_MAX_SPEED)
    , m_isAgainstBoundary(false)
    , m_lastClickTime(-1.0)
    , m_shootingTogglePending(false)
    , m_isShooting(false)
    , m_fireTimer(0.0f)
    , m_shotRequested(false)
    , m_orbitSplashMode(false)
    , m_orbitSplashGuard(false)
    , m_health(PLAYER_STARTING_HEALTH)
    , m_isDead(false)
    , m_spawnPosition(startPosition)
    , m_invulnerabilityTimer(0.0f)
    , m_damageFlashTimer(0.0f)
    , m_criticalFXTimer(0.0f)
    , m_criticalSlowFactor(1.0f)
    , m_flameFrame(0)
    , m_flameTimer(0.0f)
    , m_flameMode(0)
    , m_stoneShieldFade(0.0f)
    , m_boostShieldFade(0.0f)
    , m_dirShieldFade(0.0f)
    , m_eShieldUnlocked(false)
    , m_sessionUnlocks(sessionUnlocks)
    , m_weapon6Allowed(false)
    , m_weapon2Allowed(false)
    , m_weapon(WeaponType::None) // standalone hull until a weapon key is pressed
    , m_weaponSelectAnimSlot(-1)
    , m_weaponSelectAnimTime(-100.0)
    , m_weaponFrame(0)
    , m_weaponTimer(0.0f)
    , m_weaponFiring(false)
    , m_burstBarrel(0)
    , m_burstTimer(0.0f)
    , m_shotBarrel(0)
    , m_enginePlaying(false)
    , m_criticalAudioActive(false)
    , m_boostAudioActive(false)
    , m_anyShieldWasActive(false)
{
    for (int i = 0; i < 4; ++i)
    {
        m_hullTextures[i] = LoadHullTexture(i);
    }

    m_flameNormal = LoadFlameTexture(FLAME_NORMAL_FILE);
    m_flameSpinUp = LoadFlameTexture(FLAME_SPINUP_FILE);
    m_flameBoost  = LoadFlameTexture(FLAME_BOOST_FILE);

    m_shieldRound        = LoadPlayerTexture(std::string(SHIELD_BASE_PATH) + SHIELD_ROUND_FILE);
    m_shieldInvincibility = LoadPlayerTexture(std::string(SHIELD_BASE_PATH) + SHIELD_INVIN_FILE);
    m_shieldFront        = LoadPlayerTexture(std::string(SHIELD_BASE_PATH) + SHIELD_FRONT_FILE);
    m_shieldFrontSide    = LoadPlayerTexture(std::string(SHIELD_BASE_PATH) + SHIELD_FSIDE_FILE);

    for (int i = 0; i < WEAPON_TYPE_COUNT; ++i)
    {
        m_weaponTextures[i] = LoadPlayerTexture(std::string(WEAPON_BASE_PATH) + WEAPON_FILES[i]);
        m_projectileTextures[i] = LoadPlayerTexture(std::string(PROJECTILE_BASE_PATH) + PROJECTILE_FILES[i]);
        // Pixel-art projectiles: point filtering, no smoothing
        SetTextureFilter(m_projectileTextures[i], TEXTURE_FILTER_POINT);
    }

    m_stoneOuterAnim = { 0, 0.0f };
    m_stoneInnerAnim = { 0, 0.0f };
    m_boostAnim      = { 0, 0.0f };
    m_dirAnim        = { 0, 0.0f };
    m_stoneShieldTimer = 0.0f;
    m_stoneHealPool = 0.0f;
    m_stoneHealRate = 0.0f;
    m_directionalShieldTimer = 0.0f;
    m_directionalCooldown = 0.0f;

    // Explosion state starts empty/inactive (first death arms it fully)
    m_explosionCount = 0;
    m_explosionFlashTimer = 0.0f;
    m_shockwaveTimer = 0.0f;
    m_shockwaveAge = -1.0f;

    // Respawn FX state is armed by ArmRespawnFX() (called by Respawn()
    // and once by the constructor for the initial spawn).
    LoadAudio();
    ArmRespawnFX();
    StartEngineSound(); // engine bed begins with the initial materialization
}

// ----------------------------------------------------------------------------
// Destructor
// Releases every hull texture so no GPU memory leaks on shutdown.
// ----------------------------------------------------------------------------
Player::~Player()
{
    UnloadAudio();
    for (int i = 0; i < 4; ++i)
    {
        UnloadTexture(m_hullTextures[i]);
    }
    UnloadTexture(m_flameNormal);
    UnloadTexture(m_flameSpinUp);
    UnloadTexture(m_flameBoost);
    UnloadTexture(m_shieldRound);
    UnloadTexture(m_shieldInvincibility);
    UnloadTexture(m_shieldFront);
    UnloadTexture(m_shieldFrontSide);
    for (int i = 0; i < WEAPON_TYPE_COUNT; ++i)
    {
        UnloadTexture(m_weaponTextures[i]);
        UnloadTexture(m_projectileTextures[i]);
    }
}

// ----------------------------------------------------------------------------
// LoadAudio / UnloadAudio
// All player sounds are loaded once here and released in the destructor.
// Missing files are tolerated by raylib (sampleRate stays 0) and simply
// never play; every required file was verified present in assets/.
// ----------------------------------------------------------------------------
void Player::LoadAudio()
{
    static const char* WEAPON_SOUND_FILES[WEAPON_TYPE_COUNT] =
    {
        "W1.wav", "W2.wav", "W3.wav", "W4.wav"
    };
    for (int i = 0; i < WEAPON_TYPE_COUNT; ++i)
    {
        m_weaponSounds[i] = LoadPlayerSound(WEAPON_SOUND_FILES[i]);
        SetSfxVolume(m_weaponSounds[i], 0.70f);
    }

    m_accelerationSound   = LoadPlayerSound("acceleration.wav");
    m_boostShieldSound    = LoadPlayerSound("boost_shield + E .wav");
    m_dirShieldSound      = LoadPlayerSound("boost_shield + E .wav"); // same file, own instance
    m_shieldsEndingSound  = LoadPlayerSound("sheilds ending.wav");     // actual filename (sic)
    m_boostEndingSound    = LoadPlayerSound("Boost ending.wav");
    m_shieldImpactSound   = LoadPlayerSound("Shield impact.wav");
    m_healingShieldSound  = LoadPlayerSound("Healing Shields activation.mp3");
    m_healthChargeSound   = LoadPlayerSound("health_charge.wav");
    m_healingStoneSound   = LoadPlayerSound("Healing stone collection.wav");
    m_playerDamageSound   = LoadPlayerSound("player damage.wav");
    m_explosionSound1     = LoadPlayerSound("explosion 1.wav");
    m_explosionSound2     = LoadPlayerSound("explosion 2.wav");
    m_respawnSound        = LoadPlayerSound("respawn.wav");

    SetSfxVolume(m_accelerationSound,  0.80f);
    SetSfxVolume(m_boostShieldSound,   0.80f);
    SetSfxVolume(m_dirShieldSound,     0.80f);
    SetSfxVolume(m_shieldsEndingSound, 0.80f);
    SetSfxVolume(m_boostEndingSound,   0.70f);
    SetSfxVolume(m_shieldImpactSound,  0.90f);
    SetSfxVolume(m_healingShieldSound, 0.80f);
    SetSfxVolume(m_healthChargeSound,  0.80f);
    SetSfxVolume(m_healingStoneSound,  0.90f);
    SetSfxVolume(m_playerDamageSound,  0.90f);
    SetSfxVolume(m_explosionSound1,    1.00f);
    SetSfxVolume(m_explosionSound2,    1.00f);
    SetSfxVolume(m_respawnSound,       0.90f);

    m_engineMusic    = LoadPlayerMusic("spaceship.wav");
    m_alarmMusic     = LoadPlayerMusic("alarm.wav");
    m_heartbeatMusic = LoadPlayerMusic("heartbeat.wav");
    m_engineMusic.looping = true;
    m_alarmMusic.looping = true;
    m_heartbeatMusic.looping = true;

    const float musicScale = GetGameSettings().musicVolume;
    SetMusicVolume(m_engineMusic,    0.35f * musicScale);
    SetMusicVolume(m_alarmMusic,     0.55f * musicScale);
    SetMusicVolume(m_heartbeatMusic, 0.55f * musicScale);
}

void Player::UnloadAudio()
{
    StopEngineSound();
    StopCriticalAudio();

    for (int i = 0; i < WEAPON_TYPE_COUNT; ++i)
    {
        if (m_weaponSounds[i].stream.sampleRate > 0)
        {
            StopSound(m_weaponSounds[i]);
            UnloadSound(m_weaponSounds[i]);
        }
    }

    Sound* oneShots[] =
    {
        &m_accelerationSound, &m_boostShieldSound, &m_dirShieldSound,
        &m_shieldsEndingSound, &m_boostEndingSound,
        &m_shieldImpactSound, &m_healingShieldSound, &m_healthChargeSound,
        &m_healingStoneSound, &m_playerDamageSound, &m_explosionSound1,
        &m_explosionSound2, &m_respawnSound
    };
    for (Sound* sound : oneShots)
    {
        if (sound->stream.sampleRate > 0)
        {
            StopSound(*sound);
            UnloadSound(*sound);
        }
    }

    Music* streams[] = { &m_engineMusic, &m_alarmMusic, &m_heartbeatMusic };
    for (Music* music : streams)
    {
        if (music->stream.sampleRate > 0)
        {
            StopMusicStream(*music);
            UnloadMusicStream(*music);
        }
    }
}

// ----------------------------------------------------------------------------
// Engine loop — continuous Music stream, started on spawn/respawn, stopped
// exactly once on death. UpdateMusicStream is pumped from Update().
// ----------------------------------------------------------------------------
void Player::StartEngineSound()
{
    if (m_enginePlaying || m_engineMusic.stream.sampleRate == 0)
    {
        return;
    }
    PlayMusicStream(m_engineMusic);
    m_enginePlaying = true;
}

void Player::StopEngineSound()
{
    if (!m_enginePlaying)
    {
        return;
    }
    StopMusicStream(m_engineMusic);
    m_enginePlaying = false;
}

// ----------------------------------------------------------------------------
// Critical-health warning pair — alarm + heartbeat run together as looping
// streams for exactly as long as IsCriticalHealth() is true (same condition
// that drives the visual FX clock), then stop on recovery or death.
// ----------------------------------------------------------------------------
void Player::StartCriticalAudio()
{
    if (m_criticalAudioActive ||
        m_alarmMusic.stream.sampleRate == 0 ||
        m_heartbeatMusic.stream.sampleRate == 0)
    {
        return;
    }
    PlayMusicStream(m_alarmMusic);
    PlayMusicStream(m_heartbeatMusic);
    m_criticalAudioActive = true;
}

void Player::StopCriticalAudio()
{
    if (!m_criticalAudioActive)
    {
        return;
    }
    StopMusicStream(m_alarmMusic);
    StopMusicStream(m_heartbeatMusic);
    m_criticalAudioActive = false;
}

// ----------------------------------------------------------------------------
// One-shot gameplay sounds — each fires only on its real event, never per frame.
// ----------------------------------------------------------------------------
void Player::PlayWeaponFireSound()
{
    if (m_weapon == WeaponType::None)
    {
        return;
    }
    PlaySoundSafe(m_weaponSounds[static_cast<int>(m_weapon)]);
}

void Player::PlayBoostStartSounds()
{
    PlaySoundSafe(m_accelerationSound);
    PlaySoundSafe(m_boostShieldSound); // boost shield activation
}

void Player::PlayBoostEndSound()
{
    PlaySoundSafe(m_boostEndingSound);
}

void Player::PlayPlayerDamageSound()
{
    PlaySoundSafe(m_playerDamageSound);
}

void Player::PlayDeathExplosionSounds()
{
    PlaySoundSafe(m_explosionSound1);
    PlaySoundSafe(m_explosionSound2);
}

void Player::PlayRespawnSound()
{
    PlaySoundSafe(m_respawnSound);
}

void Player::PlayShieldImpactSound()
{
    PlaySoundSafe(m_shieldImpactSound);
}

void Player::PlayHealingStoneSounds()
{
    PlaySoundSafe(m_healingStoneSound);
    PlaySoundSafe(m_healingShieldSound);
    PlaySoundSafe(m_healthChargeSound);
}


// ----------------------------------------------------------------------------
// TakeDamage
// General-purpose damage entry point for all future damage sources.
// Dead players ignore further damage; health is clamped to [0, MAX].
// ----------------------------------------------------------------------------
void Player::TakeDamage(float damageAmount)
{
    // Dead players, invulnerable players, and Orbit-Splash-protected players
    // ignore all damage. Ignored hits do NOT restart the invulnerability
    // timer.
    if (m_isDead || m_invulnerabilityTimer > 0.0f || m_orbitSplashGuard ||
        damageAmount <= 0.0f)
    {
        return;
    }

    m_health -= damageAmount;

    // Experimental visual feedback: brief red flash on every accepted hit.
    // Purely cosmetic — gameplay damage math above is unchanged.
    m_damageFlashTimer = DAMAGE_FLASH_DURATION;
    PlayPlayerDamageSound();

    if (m_health <= 0.0f)
    {
        m_health = 0.0f;
        m_isDead = true;

        // Death cleanup: stop all motion and cancel any active acceleration
        m_velocity = { 0.0f, 0.0f };
        m_isThrustingForward = false;
        m_isAccelerating = false;

        // Death audio: engine + critical loops stop, boost tail ends, and the
        // two explosion layers fire together exactly once (TakeDamage
        // early-returns while dead, so this branch can only run on the lethal hit).
        StopEngineSound();
        StopCriticalAudio();
        if (m_boostAudioActive)
        {
            PlayBoostEndSound();
            m_boostAudioActive = false;
        }
        PlayDeathExplosionSounds();
        m_anyShieldWasActive = false; // no shield-end sting after death

        // Trigger the death explosion exactly once (TakeDamage early-returns
        // while dead, so this branch can only run on the lethal hit)
        SpawnExplosion();
    }
    else
    {
        // Survived the hit: grant the invulnerability window
        m_invulnerabilityTimer = INVULNERABILITY_DURATION;
    }
}

// ----------------------------------------------------------------------------
// Heal
// Restores health up to the maximum. Independent of the invulnerability
// system: healing neither grants nor resets protection.
// ----------------------------------------------------------------------------
void Player::Heal(float healAmount)
{
    if (m_isDead || healAmount <= 0.0f)
    {
        return;
    }

    m_health += healAmount;
    if (m_health > PLAYER_MAX_HEALTH)
    {
        m_health = PLAYER_MAX_HEALTH;
    }
}


// ----------------------------------------------------------------------------
// DrawHealthBar
// Screen-space HUD element drawn by the player itself so health stays
// encapsulated. Fixed position: it never moves with the camera.
// ----------------------------------------------------------------------------
void Player::DrawHealthBar() const
{
    // Bottom-right HUD: hull-health bar sits directly below the SCORE
    // readout in the right-edge column (see Game::Draw). Same size as
    // before — only the anchor changed. m_health is clamped to
    // [0, MAX], so the fraction stays in [0,1].
    constexpr int BAR_WIDTH = 388;
    constexpr int BAR_HEIGHT = 16;
    const int BAR_X = GetScreenWidth() - 20 - BAR_WIDTH;
    const int BAR_Y = GetScreenHeight() - 76;

    const float fraction = m_health / PLAYER_MAX_HEALTH;
    const UiKit& kit = GetUiKit();
    DrawUiBar(static_cast<float>(BAR_X), static_cast<float>(BAR_Y),
              static_cast<float>(BAR_WIDTH), static_cast<float>(BAR_HEIGHT),
              fraction, kit.barFillHp, WHITE);

    // Numerical HP readout left of the bar — live m_health rendered as
    // a percentage in 00.00% format (m_health is already 0-100), HUD
    // yellow like the rest of the bottom-right HUD.
    const char* hpText = TextFormat("%05.2f%%",
        100.0f * m_health / PLAYER_MAX_HEALTH);
    DrawPixelText(hpText,
                  BAR_X - PixelTextWidth(hpText, 1) - 10,
                  BAR_Y + (BAR_HEIGHT - 9) / 2, 1,
                  Color{ 255, 215, 80, 255 });

    // Critical emergency frame: a red border around the whole bar that
    // swells with the warning pulse and severity — readable, not strobing.
    if (IsCriticalHealth())
    {
        const float warn = EmergencyPulse();
        const float sev = CriticalIntensity();
        const unsigned char a = static_cast<unsigned char>(
            60.0f + 120.0f * sev + 80.0f * warn * sev);
        const int grow = static_cast<int>(2.0f + 3.0f * warn * sev);
        DrawRectangleLinesEx(
            Rectangle{ static_cast<float>(BAR_X - grow),
                       static_cast<float>(BAR_Y - grow),
                       static_cast<float>(BAR_WIDTH + grow * 2),
                       static_cast<float>(BAR_HEIGHT + grow * 2) },
            2.0f, Color{ 255, 40, 40, a });
    }
}

// ----------------------------------------------------------------------------
// DrawEnergyBar
// Screen-space HUD element for the acceleration energy meter.
// Fixed position below the health bar; never moves with the camera.
// ----------------------------------------------------------------------------
void Player::DrawEnergyBar() const
{
    // Bottom-right HUD: compact acceleration energy meter directly
    // below the health bar in the same right-edge column. The bar is
    // the ship's acceleration energy (0..ENERGY_MAX), NOT a cooldown:
    // it refills over time, drains while boosting, and must be full to
    // activate. State is shown by the fill brightening while boosting
    // and the READY hint at full charge.
    constexpr int BAR_WIDTH = 152;
    constexpr int BAR_HEIGHT = 10;
    const int BAR_X = GetScreenWidth() - 20 - BAR_WIDTH;
    const int BAR_Y = GetScreenHeight() - 48;

    constexpr Color LABEL = { 255, 215, 80, 255 };
    const char* label = "ACCEL";
    DrawPixelText(label, BAR_X - PixelTextWidth(label, 1) - 8,
                  BAR_Y - 1, 1, LABEL);

    const float fraction = m_energy / ENERGY_MAX; // always in [0,1]
    const UiKit& kit = GetUiKit();

    // Boosting tints the mint fill hot so the active state reads at a
    // glance; otherwise the kit's original mint is preserved.
    const Color fillTint = m_isAccelerating
        ? Color{ 255, 170, 140, 255 } : WHITE;
    DrawUiBar(static_cast<float>(BAR_X), static_cast<float>(BAR_Y),
              static_cast<float>(BAR_WIDTH), static_cast<float>(BAR_HEIGHT),
              fraction, kit.barFill, fillTint);

    // READY hint when the bar is full (Shift activates acceleration) —
    // under the bar, inside the right margin.
    if (m_energy >= ENERGY_MAX)
    {
        DrawPixelText("READY", BAR_X, BAR_Y + BAR_HEIGHT + 4, 1,
                      LABEL);
    }
}

// ----------------------------------------------------------------------------
// Respawn
// Full player-only reset after death. Does not touch bullets, enemies,
// camera, or world state — those belong to Game.
// ----------------------------------------------------------------------------
void Player::Respawn(const Camera2D& camera)
{
    // Position & health
    m_position = m_spawnPosition;
    m_health = PLAYER_STARTING_HEALTH;
    m_isDead = false;

    // Movement state
    m_velocity = { 0.0f, 0.0f };
    m_isThrustingForward = false;

    // Acceleration state: energy restarts empty, speed cap back to normal
    m_isAccelerating = false;
    m_energy = 0.0f;
    m_speedCap = m_maxSpeed;
    m_isAgainstBoundary = false;

    // Mouse click state: no pending toggles after respawn
    m_lastClickTime = -1.0;
    m_shootingTogglePending = false;

    // Shooting state: off until the player toggles it again
    m_isShooting = false;
    m_fireTimer = 0.0f;
    m_shotRequested = false;

    // Invulnerability: immediately vulnerable again after respawn
    m_invulnerabilityTimer = 0.0f;
    m_damageFlashTimer = 0.0f; // Experimental: clear hit-flash on respawn
    m_criticalFXTimer = 0.0f; // Critical FX: reset animation phase on respawn
    m_criticalSlowFactor = 1.0f; // Critical FX: restore full speed on respawn

    // Clear any leftover explosion so the next death starts fresh
    m_explosionCount = 0;
    m_explosionFlashTimer = 0.0f;
    m_shockwaveTimer = 0.0f;
    m_shockwaveAge = -1.0f;

    // Arm the materialization sequence (shared with the initial spawn),
    // play the respawn sting once, and restart the engine bed.
    ArmRespawnFX();
    PlayRespawnSound();
    StopEngineSound();
    StartEngineSound();

    // Weapon fire animation resets to idle frame
    m_weaponFiring = false;
    m_weaponFrame = 0;
    m_weaponTimer = 0.0f;

    // Respawn restores the startup state: standalone hull, no weapon
    m_weapon = WeaponType::None;

    // Rocket port-pair cycle and shot barrel state reset
    m_burstBarrel = 0;
    m_burstTimer = 0.0f;
    m_shotBarrel = 0;

    // Clear all shield effects and cooldowns for a clean respawn
    m_stoneShieldTimer = 0.0f;
    m_stoneHealPool = 0.0f;
    m_stoneHealRate = 0.0f;
    m_directionalShieldTimer = 0.0f;
    m_directionalCooldown = 0.0f;
    m_stoneOuterAnim = { 0, 0.0f };
    m_stoneInnerAnim = { 0, 0.0f };
    m_boostAnim = { 0, 0.0f };
    m_dirAnim = { 0, 0.0f };
    m_stoneShieldFade = 0.0f;
    m_boostShieldFade = 0.0f;
    m_dirShieldFade = 0.0f;
    m_boostAudioActive = false;
    m_anyShieldWasActive = false;
    StopCriticalAudio();

    // Immediately face the current mouse world position
    const Vector2 mouseWorldPos = GetScreenToWorld2D(GetMousePosition(), camera);
    const float faceX = mouseWorldPos.x - m_position.x;
    const float faceY = mouseWorldPos.y - m_position.y;
    if (std::hypot(faceX, faceY) > 0.001f)
    {
        m_rotation = std::atan2(faceY, faceX);
    }
}

// ----------------------------------------------------------------------------
// Update
// Encapsulates all per-frame input handling, physics integration, and bounds.
// ----------------------------------------------------------------------------
//modify update 
// Automatically steers toward the mouse cursor with smooth arrival deceleration,
// eliminating overshooting and oscillation without any keyboard input.
// ----------------------------------------------------------------------------
// Update
// Autonomous execution of Option A movement, world boundary clamping,
// and smooth camera target following without exposing private state.
// ----------------------------------------------------------------------------
void Player::Update(float dt, const Camera2D& camera)
{
    if (dt <= 0.0f)
    {
        return;
    }

    // Invulnerability countdown runs regardless of dead/alive state
    if (m_invulnerabilityTimer > 0.0f)
    {
        m_invulnerabilityTimer -= dt;
    }

    // Experimental damage flash countdown (visual only)
    if (m_damageFlashTimer > 0.0f)
    {
        m_damageFlashTimer -= dt;
    }

    // Critical-health FX clock: advances only while critical health is
    // active, resets to zero the moment it ends (heal, death, respawn).
    // Both critical effects read their phase from this single timer.
    if (IsCriticalHealth())
    {
        m_criticalFXTimer += dt;
    }
    else
    {
        m_criticalFXTimer = 0.0f;
    }

    // Critical audio follows the exact same health condition as the visual
    // FX clock: the paired alarm/heartbeat loops run only while critical.
    if (IsCriticalHealth())
    {
        if (!m_criticalAudioActive)
        {
            StartCriticalAudio();
        }
        if (m_criticalAudioActive)
        {
            // Ride the same irregular alert level as DrawCriticalHealthFX:
            // the warning pair swells on the visual beats and settles between
            // them, scaling up as health approaches zero.
            const float sev = CriticalIntensity();
            const float warn = EmergencyPulse();
            const float alert = std::min(1.0f,
                0.15f + 0.55f * sev + warn * (0.30f + 0.45f * sev));
            const float musicScale = GetGameSettings().musicVolume;
            SetMusicVolume(m_alarmMusic,     0.65f * alert * musicScale);
            SetMusicVolume(m_heartbeatMusic, 0.55f * alert * musicScale);
            UpdateMusicStream(m_alarmMusic);
            UpdateMusicStream(m_heartbeatMusic);
        }
    }
    else if (m_criticalAudioActive)
    {
        StopCriticalAudio();
    }

    // Engine bed keeps streaming for the whole life of the ship. Its
    // volume is re-asserted every frame so an OPTIONS music-volume change
    // takes effect without a reload.
    if (m_enginePlaying)
    {
        SetMusicVolume(m_engineMusic, 0.35f * GetGameSettings().musicVolume);
        UpdateMusicStream(m_engineMusic);
    }

    // Critical-health movement penalty: smoothly lerp toward a health-
    // scaled slowdown while critical and back to normal otherwise.
    // Intensity ramps 0 at 10% -> 1 at 2% health, so the ship feels
    // progressively weaker: ~20% slower at the threshold down to ~72%
    // slower (≈28% of normal power) at the brink. Applied once to the
    // final speed below — never multiplied per-frame, never stacked on
    // boost math.
    const float intensity = CriticalIntensity();
    // Gate on the critical state itself: intensity alone is 0 both at the
    // 10% threshold AND during normal health, so without this check the
    // factor would settle at 0.80 permanently — a constant 20% slowdown.
    const float slowTarget = IsCriticalHealth()
        ? 1.0f - (0.20f + 0.52f * intensity) // 0.80 @10% -> 0.28 @2%
        : 1.0f;                              // full speed when healthy
    m_criticalSlowFactor += (slowTarget - m_criticalSlowFactor) *
                            std::min(1.0f, 3.0f * dt);

    // Shield effect timers tick down regardless of dead/alive state so
    // durations expire naturally; visuals are gated by m_isDead in Draw.
    if (m_stoneShieldTimer > 0.0f)
    {
        m_stoneShieldTimer -= dt;
    }

    // Healing-stone regeneration: distributes the stone's total heal
    // evenly across its 10s duration. Never exceeds PLAYER_MAX_HEALTH,
    // never revives a dead player, and stops when the pool is spent.
    if (!m_isDead && m_stoneShieldTimer > 0.0f &&
        m_stoneHealPool > 0.0f && m_health < PLAYER_MAX_HEALTH)
    {
        const float tick = std::min(m_stoneHealRate * dt,
                                    std::min(m_stoneHealPool,
                                             PLAYER_MAX_HEALTH - m_health));
        m_health += tick;
        m_stoneHealPool -= tick;
    }
    if (m_directionalShieldTimer > 0.0f)
    {
        m_directionalShieldTimer -= dt;
    }
    if (m_directionalCooldown > 0.0f)
    {
        m_directionalCooldown -= dt;
    }

    // Explosion particles keep animating after death (before the early return)
    UpdateExplosion(dt);

    // Respawn materialization FX (harmless while inactive: timer is 0)
    UpdateRespawnFX(dt);

    // Dead players ignore all gameplay input: no movement, acceleration, or shooting.
    // The ship stays frozen at its final position (Draw still renders it).
    if (m_isDead)
    {
        return;
    }

    // ------------------------------------------------------------------------
    // 1. Mouse Screen-to-World Coordinate Conversion
    // ------------------------------------------------------------------------
    const Vector2 mouseScreenPos = GetMousePosition();
    const Vector2 mouseWorldPos = GetScreenToWorld2D(mouseScreenPos, camera);

    const float diffX = mouseWorldPos.x - m_position.x;
    const float diffY = mouseWorldPos.y - m_position.y;
    const float dist = std::hypot(diffX, diffY);

    // ------------------------------------------------------------------------
    // 2. Acceleration Energy & Activation (Shift = single press)
    // ------------------------------------------------------------------------
    // Shift only activates when the energy bar is completely full AND the
    // Acceleration Bar session reward is unlocked (Wave-2 completion).
    // Once active it runs until energy hits 0 — no holding required.
    if ((IsKeyPressed(KEY_LEFT_SHIFT) || IsKeyPressed(KEY_RIGHT_SHIFT)) &&
        AccelerationAllowed() && !m_isAccelerating && m_energy >= ENERGY_MAX)
    {
        m_isAccelerating = true;
    }

    if (m_isAccelerating)
    {
        // Energy drain pauses while the ship is pinned against a wall —
        // acceleration state and speed progression continue unchanged.
        if (!m_isAgainstBoundary)
        {
            m_energy -= ENERGY_CONSUMPTION_RATE * dt;
        }
        if (m_energy <= 0.0f)
        {
            m_energy = 0.0f;
            m_isAccelerating = false;
        }
    }
    else
    {
        m_energy += ENERGY_RECHARGE_RATE * dt;
        if (m_energy > ENERGY_MAX)
        {
            m_energy = ENERGY_MAX;
        }
    }

    // Ramp the speed ceiling toward its target — gradual, frame-rate
    // independent, and symmetric for spin-up and spin-down.
    const float targetSpeedCap = m_isAccelerating ? ACCEL_MAX_SPEED : m_maxSpeed;
    const float rampStep = ACCELERATION_RATE * dt;
    if (m_speedCap < targetSpeedCap)
    {
        m_speedCap = std::min(m_speedCap + rampStep, targetSpeedCap);
    }
    else
    {
        m_speedCap = std::max(m_speedCap - rampStep, targetSpeedCap);
    }

    // ------------------------------------------------------------------------
    // 3. Option A Movement (Direct Velocity, Zero Inertia/Drag)
    // ------------------------------------------------------------------------
    if (dist <= STOP_DISTANCE)
    {
        m_velocity = { 0.0f, 0.0f };
        m_isThrustingForward = false;
    }
    else
    {
        // Orbit Splash: the hull spins on its own clock — the mouse still
        // steers position but no longer drives facing.
        if (!m_orbitSplashMode)
        {
            m_rotation = std::atan2(diffY, diffX);
        }

        // Smooth speed ramp-down inside the slowing radius, capped by m_speedCap
        float currentSpeed = m_speedCap;
        if (dist < SLOWING_RADIUS)
        {
            currentSpeed = m_speedCap * (dist / SLOWING_RADIUS);
        }

        // Critical-health penalty: uniform multiplier on the final speed,
        // so approach, crawl, reverse-equivalent, and boost all slow alike.
        currentSpeed *= m_criticalSlowFactor;

        m_velocity.x = (diffX / dist) * currentSpeed;
        m_velocity.y = (diffY / dist) * currentSpeed;

        m_isThrustingForward = (currentSpeed > 20.0f);
    }

    // ------------------------------------------------------------------------
    // 4. Position Integration & Arrival Step Clamping
    // ------------------------------------------------------------------------
    const float stepDist = std::hypot(m_velocity.x * dt, m_velocity.y * dt);
    if (stepDist >= dist && dist > 0.0f)
    {
        m_position = mouseWorldPos;
        m_velocity = { 0.0f, 0.0f };
        m_isThrustingForward = false;
    }
    else
    {
        m_position.x += m_velocity.x * dt;
        m_position.y += m_velocity.y * dt;
    }

    // Orbit Splash spin: continuous rapid rotation for the ability's whole
    // duration, independent of mouse direction. Unbounded growth is safe —
    // all consumers use cos/sin.
    if (m_orbitSplashMode)
    {
        m_rotation += ORBIT_SPLASH_SPIN_SPEED * dt;
    }

    // ------------------------------------------------------------------------
    // 5. World Boundary Enforcement — REMOVED (infinite world).
    //    The ship travels freely in all directions; no position clamp.
    // ------------------------------------------------------------------------
    m_isAgainstBoundary = false; // no walls exist — never pinned

    // ------------------------------------------------------------------------
    // 6. Mouse Click Handling (single click toggles shooting)
    // ------------------------------------------------------------------------
    // A click can't toggle shooting immediately: we must wait out the
    // click window so rapid repeated clicks collapse into one toggle.
    const double now = GetTime();

    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
        !PointInPauseIcon(GetMousePosition()) &&
        !PointInWeaponSlots(GetMousePosition()))
    {
        m_lastClickTime = now;
        m_shootingTogglePending = true;
    }

    // Window expired -> the click was genuine: toggle shooting
    if (m_shootingTogglePending && (now - m_lastClickTime) > CLICK_SETTLE_WINDOW)
    {
        m_isShooting = !m_isShooting;
        m_shootingTogglePending = false;
        m_lastClickTime = -1.0;
    }

    // Weapon selection: keys 1-4 map to weapons 1-4 (AutoCannon,
    // BigSpaceGun, Rocket, Zapper). Both keys and HUD slot clicks funnel
    // through SelectWeapon, which enforces every unlock gate — locked
    // presses are ignored — and the Orbit Splash selection lock.
    // Switching weapons cancels any pending rocket burst so follow-up
    // shots can't fire from the wrong weapon's muzzles.
    int weaponKey = -1;
    if (IsKeyPressed(KEY_ONE))   weaponKey = 0;
    else if (IsKeyPressed(KEY_TWO))   weaponKey = 1;
    else if (IsKeyPressed(KEY_THREE)) weaponKey = 2;
    else if (IsKeyPressed(KEY_FOUR))  weaponKey = 3;
    if (weaponKey >= 0)
    {
        SelectWeapon(weaponKey);
    }

    // E key: directional front+side shield. 4s active, then an 8s cooldown
    // that runs independently of the boost energy system. Locked until the
    // Wave-1 completion reward calls UnlockDirectionalShield(); blocked
    // while the shield is already active or still cooling down.
    if (IsKeyPressed(KEY_E) && m_eShieldUnlocked &&
        m_directionalShieldTimer <= 0.0f && m_directionalCooldown <= 0.0f)
    {
        m_directionalShieldTimer = DIR_SHIELD_DURATION;
        m_directionalCooldown = DIR_SHIELD_COOLDOWN;
        PlaySoundSafe(m_dirShieldSound); // E shield activation
    }

    // Orbit Splash suppresses normal toggle fire — the ability emits its
    // own high-rate shots through Game; timers still reset cleanly so
    // normal shooting resumes instantly when the mode ends.
    if (m_isShooting && !m_orbitSplashMode)
    {
        // Zapper outside the Final Round can never fire — belt-and-braces
        // behind the selection gate in case the weapon was armed during
        // the boss fight and the stage changed before Game cleared it.
        if (m_weapon == WeaponType::None ||
            (m_weapon == WeaponType::Zapper && !m_weapon6Allowed) ||
            (m_weapon == WeaponType::BigSpaceGun && !m_weapon2Allowed))
        {
            // No weapon selected: shooting does nothing. Timers stay
            // primed so selecting a weapon fires on the next interval.
            m_fireTimer = 0.0f;
            m_burstBarrel = 0;
            m_burstTimer = 0.0f;
        }
        else if (m_weapon == WeaponType::Rocket)
        {
            // Rocket: repeating sequence of 3 paired bursts. Every
            // ROCKET_BURST_INTERVAL the left+right ports of pair
            // m_burstBarrel fire together, then the pair index advances
            // and wraps after port pair 3. Runs on its own timer while
            // shooting stays active; independent of FIRE_INTERVAL.
            m_burstTimer -= dt;
            if (m_burstTimer <= 0.0f)
            {
                m_burstTimer = ROCKET_BURST_INTERVAL;
                RequestShot(m_burstBarrel);
                m_burstBarrel = (m_burstBarrel + 1) % ROCKET_PORT_PAIRS;
            }
            m_fireTimer = 0.0f; // primed so switching weapons fires instantly
        }
        else
        {
            m_burstBarrel = 0; // port-pair sequence restarts at pair 1
            m_fireTimer -= dt;
            if (m_fireTimer <= 0.0f)
            {
                m_fireTimer = FIRE_INTERVAL;
                RequestShot(0);
            }
        }
    }
    else
    {
        m_fireTimer = 0.0f;   // Reset so re-activating fires immediately
        m_burstBarrel = 0;    // Shooting off restarts the port sequence
        m_burstTimer = 0.0f;
    }

    // Boost audio edges: start once on activation (Shift key),
    // end once when energy runs out. Death handles its own cleanup in
    // TakeDamage because Update returns early while dead.
    if (m_isAccelerating && !m_boostAudioActive)
    {
        PlayBoostStartSounds();
        m_boostAudioActive = true;
    }
    else if (!m_isAccelerating && m_boostAudioActive)
    {
        PlayBoostEndSound();
        m_boostAudioActive = false;
    }

    // Shield-ending sting: fires once when the LAST active shield deactivates
    // or expires — boost shield (accelerating), E directional shield, or the
    // healing-stone shield. Overlapping shields suppress the sting until the
    // final one ends, so it can only play on the active -> none transition.
    const bool anyShieldActive = m_isAccelerating ||
                                 m_directionalShieldTimer > 0.0f ||
                                 m_stoneShieldTimer > 0.0f;
    if (m_anyShieldWasActive && !anyShieldActive)
    {
        PlaySoundSafe(m_shieldsEndingSound);
    }
    m_anyShieldWasActive = anyShieldActive;

    UpdateFlameAnimation(dt);
    UpdateShieldAnimations(dt);
    UpdateWeaponAnimation(dt);
}

// ----------------------------------------------------------------------------
// UpdateFlameAnimation
// Selects and advances the engine flame animation based on movement and boost.
// Only called for living players (Update returns early when dead).
//   Stationary  -> hidden, state reset
//   Moving      -> Burst Engine Idle loop
//   Boost       -> Supercharged Powering once, then Supercharged Idle loop
//   Boost ends  -> back to Burst Idle
// ----------------------------------------------------------------------------
void Player::UpdateFlameAnimation(float dt)
{
    if (!m_isThrustingForward)
    {
        m_flameMode = 0;
        m_flameFrame = 0;
        m_flameTimer = 0.0f;
        return;
    }

    if (m_isAccelerating)
    {
        // Entering boost always restarts the spin-up from frame 0
        if (m_flameMode == 0)
        {
            m_flameMode = 1;
            m_flameFrame = 0;
            m_flameTimer = 0.0f;
        }
    }
    else if (m_flameMode != 0)
    {
        // Boost ended -> restore the normal exhaust
        m_flameMode = 0;
        m_flameFrame = 0;
        m_flameTimer = 0.0f;
    }

    const Texture2D& anim = (m_flameMode == 0) ? m_flameNormal
                          : (m_flameMode == 1) ? m_flameSpinUp
                                               : m_flameBoost;
    const int frameCount = anim.width / static_cast<int>(FLAME_CELL);
    const float frameTime = 1.0f / FLAME_FPS;

    m_flameTimer += dt;
    while (m_flameTimer >= frameTime)
    {
        m_flameTimer -= frameTime;
        ++m_flameFrame;

        if (m_flameMode == 1)
        {
            // Spin-up plays exactly once, then hands off to the sustain loop
            if (m_flameFrame >= frameCount)
            {
                m_flameMode = 2;
                m_flameFrame = 0;
                m_flameTimer = 0.0f;
            }
        }
        else if (m_flameFrame >= frameCount)
        {
            m_flameFrame = 0;
        }
    }
}

// ----------------------------------------------------------------------------
// ActivateStoneShield
// Called by Game when a healing stone is collected. Refreshes (not stacks):
// recollecting during the effect simply resets the 10s timer to full.
// ----------------------------------------------------------------------------
void Player::ActivateStoneShield(float healAmount)
{
    m_stoneShieldTimer = STONE_SHIELD_DURATION;
    // The stone's healing is delivered gradually: total amount spread
    // evenly across the shield's 10-second lifetime (rate = amount / 10s).
    m_stoneHealPool = healAmount;
    m_stoneHealRate = healAmount / STONE_SHIELD_DURATION;
}

// ----------------------------------------------------------------------------
// UnlockDirectionalShield
// Wave-1 completion reward: flips the gate on the E-key directional shield.
// The shield's own duration/cooldown/blocking/animation/sound logic is
// entirely unchanged — this only controls whether KEY_E may activate it.
// ----------------------------------------------------------------------------
void Player::UnlockDirectionalShield()
{
    m_eShieldUnlocked = true;
}

// ----------------------------------------------------------------------------
// AccelerationAllowed
// Wave-2 completion reward gate: the Acceleration Bar (Shift key)
// stays unavailable until the session unlock
// registry records the reward. A null registry (standalone construction)
// means nothing is unlocked.
// ----------------------------------------------------------------------------
bool Player::AccelerationAllowed() const
{
    return m_sessionUnlocks != nullptr &&
           m_sessionUnlocks->IsUnlocked(SessionReward::AccelerationBar);
}

// ----------------------------------------------------------------------------
// Weapon5Allowed
// Wave-2 completion reward gate: the Rocket (selected with key 5) stays
// unavailable until the session unlock registry records Weapon 5. A null
// registry (standalone construction) means nothing is unlocked.
// ----------------------------------------------------------------------------
bool Player::Weapon5Allowed() const
{
    return m_sessionUnlocks != nullptr &&
           m_sessionUnlocks->IsUnlocked(SessionReward::Weapon5);
}

// ----------------------------------------------------------------------------
// SetWeapon6Allowed
// Final-Round stage gate for the Zapper (key 6). Game re-asserts this every
// frame from the live Final Round stage, so availability always follows the
// current level — boss fight live means usable, anything else means the
// key press, burst cancel, and fire path are all inert.
// ----------------------------------------------------------------------------
void Player::SetWeapon6Allowed(bool allowed)
{
    m_weapon6Allowed = allowed;
}

// ----------------------------------------------------------------------------
// SetWeapon2Allowed
// Wave-1-completion gate for the Big Space Gun (key 4). Game re-asserts
// this every frame from the live wave-1 stage — a fresh run keeps the
// weapon locked until Wave 1 genuinely completes, matching the intended
// 1 -> 2 -> 3 -> 4 unlock progression.
// ----------------------------------------------------------------------------
void Player::SetWeapon2Allowed(bool allowed)
{
    m_weapon2Allowed = allowed;
}

// ----------------------------------------------------------------------------
// SelectWeapon
// Single weapon-selection path shared by the number keys and the HUD
// slot clicks. slotIndex 0-3 maps to AutoCannon/BigSpaceGun/Rocket/
// Zapper. Every unlock gate is enforced here — out-of-range, locked, or
// Orbit-Splash-locked presses return without touching any state, so
// neither caller can activate a weapon it shouldn't. A successful
// selection also cancels any pending rocket burst (same rule the old
// key-only path applied).
// ----------------------------------------------------------------------------
void Player::SelectWeapon(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= WEAPON_TYPE_COUNT ||
        m_orbitSplashMode)
    {
        return;
    }

    const WeaponType wt = static_cast<WeaponType>(slotIndex);
    const bool allowed =
        wt == WeaponType::AutoCannon  ||
        (wt == WeaponType::BigSpaceGun && m_weapon2Allowed) ||
        (wt == WeaponType::Rocket      && Weapon5Allowed()) ||
        (wt == WeaponType::Zapper      && m_weapon6Allowed);
    if (!allowed)
    {
        return;
    }

    m_weapon = wt;
    m_burstBarrel = 0;
    m_burstTimer = 0.0f;

    // Stamp the press event for the HUD slot animation — fires on every
    // successful selection, including re-selecting the current weapon.
    m_weaponSelectAnimSlot = slotIndex;
    m_weaponSelectAnimTime = GetTime();

    // UI click feedback — keys 1-4 and slot clicks share this path, so
    // each successful selection sounds exactly once; locked presses
    // returned above and stay silent.
    PlayUiClick();
}

// ----------------------------------------------------------------------------
// DirectionShieldBlocks
// Answers "does the E-key directional shield currently stop this threat?"
// threatTravelDir is the projectile/bomb velocity. The shield covers the
// front hemisphere plus the flanks: a threat is blocked unless its travel
// direction points into the rear ~120-degree cone behind the ship.
// ----------------------------------------------------------------------------
bool Player::DirectionShieldBlocks(Vector2 threatTravelDir) const
{
    if (m_directionalShieldTimer <= 0.0f || m_isDead)
    {
        return false;
    }

    const float dirLen = std::hypot(threatTravelDir.x, threatTravelDir.y);
    if (dirLen < 0.001f)
    {
        return false;
    }

    // Ship facing in world space (0 rad = facing right, same as m_rotation)
    const Vector2 facing = { std::cos(m_rotation), std::sin(m_rotation) };
    const float alignment =
        (threatTravelDir.x * facing.x + threatTravelDir.y * facing.y) / dirLen;

    // alignment < SHIELD_BLOCK_DOT -> threat travels against the nose
    // (front/sides) -> blocked. alignment >= threshold -> rear cone -> hits.
    return alignment < SHIELD_BLOCK_DOT;
}

// ----------------------------------------------------------------------------
// ShieldBlocksThreat
// Single entry point every damage source should consult before applying
// damage. Returns true when ANY active shield stops the threat:
//   - Stone shield (healing pickup): full 360-degree protection.
//   - E-key shield: front hemisphere + flanks (rear cone still damages).
//   - Boost shield: front hemisphere only, while accelerating.
// threatTravelDir is the direction damage travels TOWARD the player
// (projectile/bomb velocity, or enemy->player ram direction for contact).
// ----------------------------------------------------------------------------
PlayerShieldKind Player::IdentifyBlockingShield(Vector2 threatTravelDir) const
{
    if (m_isDead)
    {
        return PlayerShieldKind::None;
    }

    // Healing-stone bubble: complete protection from every direction.
    if (m_stoneShieldTimer > 0.0f)
    {
        return PlayerShieldKind::Stone;
    }

    // E-key front+side shield (existing directional rule).
    if (DirectionShieldBlocks(threatTravelDir))
    {
        return PlayerShieldKind::Directional;
    }

    // Boost front shield: active while accelerating; covers ONLY the
    // front hemisphere — a threat is frontal when its travel direction
    // opposes the nose (alignment < 0). Sides and rear still damage.
    if (m_isAccelerating)
    {
        const float dirLen = std::hypot(threatTravelDir.x, threatTravelDir.y);
        if (dirLen >= 0.001f)
        {
            const Vector2 facing = { std::cos(m_rotation), std::sin(m_rotation) };
            const float alignment =
                (threatTravelDir.x * facing.x + threatTravelDir.y * facing.y) / dirLen;
            if (alignment < 0.0f)
            {
                return PlayerShieldKind::Boost;
            }
        }
    }

    return PlayerShieldKind::None;
}

bool Player::ShieldBlocksThreat(Vector2 threatTravelDir) const
{
    return IdentifyBlockingShield(threatTravelDir) != PlayerShieldKind::None;
}

// ----------------------------------------------------------------------------
// AdvanceShieldAnim
// Shared frame-stepper for every shield strip: loops at SHIELD_FPS using
// delta time. Inactive shields are reset by the caller, not here.
// ----------------------------------------------------------------------------
void Player::AdvanceShieldAnim(ShieldAnim& anim, const Texture2D& texture, float dt)
{
    const int frameCount = texture.width / static_cast<int>(SHIELD_CELL);
    const float frameTime = 1.0f / SHIELD_FPS;

    anim.timer += dt;
    while (anim.timer >= frameTime)
    {
        anim.timer -= frameTime;
        ++anim.frame;
        if (anim.frame >= frameCount)
        {
            anim.frame = 0;
        }
    }
}

// ----------------------------------------------------------------------------
// UpdateShieldAnimations
// Drives all four shield animations from their respective active conditions.
// Only runs for living players (Update returns early when dead).
//   Stone shields : while m_stoneShieldTimer > 0
//   Boost shield  : while m_isAccelerating (active boost, not mere movement)
//   Directional   : while m_directionalShieldTimer > 0
// Damage invulnerability intentionally shows NO shield visual.
// ----------------------------------------------------------------------------
void Player::UpdateShieldAnimations(float dt)
{
    // Fade levels: each shield eases toward 1 while active and 0 when its
    // condition ends — ~0.2 s transitions, frame-rate independent. Draw
    // multiplies sprite alpha by these, giving smooth appear/disappear.
    // Protection logic is untouched: fades are visual-only.
    auto fadeToward = [](float& fade, bool active, float delta)
    {
        const float target = active ? 1.0f : 0.0f;
        fade += (target - fade) * std::min(1.0f, 5.0f * delta);
        if (fade < 0.001f) fade = 0.0f;
    };
    fadeToward(m_stoneShieldFade, m_stoneShieldTimer > 0.0f, dt);
    fadeToward(m_boostShieldFade, m_isAccelerating, dt);
    fadeToward(m_dirShieldFade,   m_directionalShieldTimer > 0.0f, dt);

    // Sprite frame animation keeps running while the shield is at all
    // visible (including the fade-out tail), resets once fully gone.
    if (m_stoneShieldFade > 0.0f)
    {
        AdvanceShieldAnim(m_stoneOuterAnim, m_shieldRound, dt);
        AdvanceShieldAnim(m_stoneInnerAnim, m_shieldInvincibility, dt);
    }
    else
    {
        m_stoneOuterAnim = { 0, 0.0f };
        m_stoneInnerAnim = { 0, 0.0f };
    }

    if (m_boostShieldFade > 0.0f)
    {
        AdvanceShieldAnim(m_boostAnim, m_shieldFront, dt);
    }
    else
    {
        m_boostAnim = { 0, 0.0f };
    }

    if (m_dirShieldFade > 0.0f)
    {
        AdvanceShieldAnim(m_dirAnim, m_shieldFrontSide, dt);
    }
    else
    {
        m_dirAnim = { 0, 0.0f };
    }
}
// ----------------------------------------------------------------------------
// UpdateWeaponAnimation
// Plays the selected weapon's fire strip once per shot at WEAPON_FPS, then
// returns to idle frame 0. Only called for living players.
// ----------------------------------------------------------------------------
void Player::UpdateWeaponAnimation(float dt)
{
    if (!m_weaponFiring || m_weapon == WeaponType::None)
    {
        m_weaponFrame = 0;
        m_weaponTimer = 0.0f;
        return;
    }

    const Texture2D& weapon = m_weaponTextures[static_cast<int>(m_weapon)];
    const int frameCount = weapon.width / static_cast<int>(WEAPON_CELL);
    const float frameTime = 1.0f / WEAPON_FPS;

    m_weaponTimer += dt;
    while (m_weaponTimer >= frameTime)
    {
        m_weaponTimer -= frameTime;
        ++m_weaponFrame;
        if (m_weaponFrame >= frameCount)
        {
            m_weaponFrame = 0;
            m_weaponFiring = false;
            break;
        }
    }
}

// ----------------------------------------------------------------------------
// SetOrbitSplashMode
// Game drives this on Orbit Splash activation/end/death. Entering the mode
// makes Update spin m_rotation independently of the mouse and suppresses
// the normal toggle-fire block (the ability fires through its own rhythm);
// leaving restores every normal behavior on the next Update.
// ----------------------------------------------------------------------------
void Player::SetOrbitSplashMode(bool active)
{
    m_orbitSplashMode = active;
}

// ----------------------------------------------------------------------------
// SetOrbitSplashGuard
// Game raises this for Orbit Splash's full duration and clears it on every
// exit path; while set, TakeDamage rejects all damage sources outright.
// ----------------------------------------------------------------------------
void Player::SetOrbitSplashGuard(bool active)
{
    m_orbitSplashGuard = active;
}

// ----------------------------------------------------------------------------
// RequestShot
// Flags one shot for Game to spawn (same-frame consumption), records which
// muzzle barrel it came from, and restarts the weapon fire animation.
// ----------------------------------------------------------------------------
void Player::RequestShot(int barrelIndex)
{
    m_shotRequested = true;
    m_shotBarrel = barrelIndex;
    m_weaponFiring = true;
    m_weaponFrame = 0;
    m_weaponTimer = 0.0f;
    PlayWeaponFireSound(); // one sound per firing event (rocket burst = one)
}

// ----------------------------------------------------------------------------
// MuzzleWorldPositions
// World-space firing points of the selected weapon's barrel ports,
// transformed by the same cell->ship mapping as the hull (nose-up art +
// 90 deg facing offset, SHIP_SCALE applied). Game (friend) uses these as
// the projectile spawn points. Rocket returns 6 ports (3 synchronized
// left/right pairs), Zapper 2 prongs, other weapons a single center port.
// ----------------------------------------------------------------------------
int Player::MuzzleWorldPositions(Vector2* outPositions, int maxCount) const
{
    if (m_weapon == WeaponType::None)
    {
        return 0; // no weapon -> no muzzle ports
    }
    const int weaponIndex = static_cast<int>(m_weapon);
    const int count = std::min(WEAPON_MUZZLE_COUNT[weaponIndex], maxCount);
    const Vector2 mountDelta = WeaponMountDelta(weaponIndex);

    for (int i = 0; i < count; ++i)
    {
        const Vector2& port = WEAPON_MUZZLE_PORTS[weaponIndex][i];
        // Ports ride the same forward mount offset as the drawn sprite so
        // projectiles still emerge from the visible barrel tips.
        const Vector2 local = {
            (port.x + mountDelta.x - 24.0f) * SHIP_SCALE,
            (port.y + mountDelta.y - 24.0f) * SHIP_SCALE
        };
        const Vector2 rotated = RotateLocalPoint(local, m_rotation + PI * 0.5f);
        outPositions[i] = { m_position.x + rotated.x, m_position.y + rotated.y };
    }
    return count;
}

// ----------------------------------------------------------------------------
// DrawShields
// Renders every active shield. Order is deliberate so overlapping effects
// stay distinguishable: the larger Round bubble goes first, then the smaller
// yellow Invincibility bubble inside it; the boost and directional shields
// draw last so their directional arcs read clearly over the bubbles.
// All shields share the hull's rotation so they never spin independently.
// ----------------------------------------------------------------------------
void Player::DrawShields() const
{
    const float rotDeg = m_rotation * RAD2DEG + SPRITE_FACING_OFFSET_DEG;

    // Draws one shield frame pinned by TWO anchors:
    //   cellAnchor  - point inside the 64px frame cell (sprite geometry)
    //   shipAnchor  - point in ship space it attaches to (facing-right, world px)
    // The frame rotates around the pinned point, so the shield follows the
    // ship's position AND rotation without drifting or independent spinning.
    auto drawShield = [&](const Texture2D& tex, const ShieldAnim& anim,
                          Vector2 cellAnchor, Vector2 shipAnchor, float scale,
                          Color tint)
    {
        // raylib DrawTexturePro places the sprite's ORIGIN point at
        // (dest.x, dest.y) — dest is NOT the unrotated bounding box.
        // dest.position = worldAnchor -> cellAnchor lands on worldAnchor
        // and the frame rotates around it.
        const float size = SHIELD_CELL * scale;
        const Vector2 origin = { cellAnchor.x * scale, cellAnchor.y * scale };
        const Vector2 worldAnchor = {
            m_position.x + RotateLocalPoint(shipAnchor, m_rotation).x,
            m_position.y + RotateLocalPoint(shipAnchor, m_rotation).y };
        const Rectangle src = { anim.frame * SHIELD_CELL, 0.0f,
                                SHIELD_CELL, SHIELD_CELL };
        const Rectangle dest = { worldAnchor.x, worldAnchor.y, size, size };
        // Shields picked up during materialization fade in with the ship
        Color shieldTint = tint;
        shieldTint.a = static_cast<unsigned char>(shieldTint.a * MaterializeAlpha());
        DrawTexturePro(tex, src, dest, origin, rotDeg, shieldTint);
    };

    // Transition shimmer: peaks mid-fade (both appear and disappear),
    // blending the sprite toward its accent color — reads as an energy
    // pulse on activation and a powered-down tint while fading out.
    // Alpha carries the fade level itself for smooth opacity transitions.
    auto shieldTint = [](float fade, Color accent) -> Color
    {
        const float shimmer = fade * (1.0f - fade) * 4.0f; // 0..1, peaks at 0.5
        const float k = shimmer * 0.75f;
        const unsigned char a = static_cast<unsigned char>(fade * 255.0f);
        return Color{
            static_cast<unsigned char>(255.0f + (accent.r - 255.0f) * k),
            static_cast<unsigned char>(255.0f + (accent.g - 255.0f) * k),
            static_cast<unsigned char>(255.0f + (accent.b - 255.0f) * k),
            a };
    };

    // 1-2. Healing-stone pair, both centered on the ship hull.
    // Warm yellow pulse on the outer bubble, cyan pulse inside it.
    // cellAnchor = measured content centroid so the ship sits at the true
    // visual center of each bubble, not the cell's geometric center.
    if (m_stoneShieldFade > 0.01f)
    {
        drawShield(m_shieldRound, m_stoneOuterAnim, { 31.5f, 30.5f }, { 0.0f, 0.0f },
                   SHIELD_ROUND_SCALE,
                   shieldTint(m_stoneShieldFade, Color{ 255, 214, 90, 255 }));
        drawShield(m_shieldInvincibility, m_stoneInnerAnim, { 31.5f, 31.5f }, { 0.0f, 0.0f },
                   SHIELD_INVIN_SCALE,
                   shieldTint(m_stoneShieldFade, Color{ 130, 225, 255, 255 }));
    }

    // 3. Boost front shield: the canopy's connector lines end ~y29 of the
    // cell; pinning that point just inside the nose makes the three lines
    // visually attach to the hull with no gap, canopy forward.
    // Cyan energy pulse on activation, smooth fade when boost ends.
    if (m_boostShieldFade > 0.01f)
    {
        drawShield(m_shieldFront, m_boostAnim, { 31.5f, 29.0f }, { 13.0f, 0.0f },
                   FRONT_SHIELD_SCALE,
                   shieldTint(m_boostShieldFade, Color{ 140, 225, 255, 255 }));
    }

    // 4. Directional front+side shield: its opening/central area is ~(31.5,30)
    // of the cell; centering that opening on the ship puts the nose inside
    // the front arc while the open rear clears the engine.
    // Green energy pulse on activation, smooth fade when the 4s timer ends.
    if (m_dirShieldFade > 0.01f)
    {
        drawShield(m_shieldFrontSide, m_dirAnim, { 31.5f, 30.0f }, { 0.0f, 0.0f },
                   SHIELD_DIR_SCALE,
                   shieldTint(m_dirShieldFade, Color{ 120, 255, 150, 255 }));
    }
}
// ----------------------------------------------------------------------------
// Draw
// Renders the internal visual representation of the ship and active thrusters.
// ----------------------------------------------------------------------------
void Player::Draw() const
{
    // Ship + flame are hidden while dead; the explosion takes their place.
    if (!m_isDead)
    {
    // ------------------------------------------------------------------------
    // Hull Sprite Rendering
    // Selects the damage-state texture from current health:
    //   76-100% -> Full, 51-75% -> Slight, 26-50% -> Damaged, 1-25% -> Very damaged
    // Drawn centered on m_position and rotated by m_rotation (0 rad = facing right).
    // WHITE tint preserves the artwork's original colors.
    //
    // NOTE: raylib rotation parameters are in DEGREES, while m_rotation is
    // radians (atan2). RAD2DEG converts it; +90 deg compensates for the
    // sprite's native nose-up orientation so it faces the cursor like the
    // old procedural hull did.
    // ------------------------------------------------------------------------
    int hullIndex = 3; // Very damaged (covers 0-25%)
    if (m_health > 75.0f)
    {
        hullIndex = 0; // Full health (76-100%)
    }
    else if (m_health > 50.0f)
    {
        hullIndex = 1; // Slight damage (51-75%)
    }
    else if (m_health > 25.0f)
    {
        hullIndex = 2; // Damaged (26-50%)
    }

    // Experimental hit feedback tint (visual only):
    // - Damage flash: solid red for DAMAGE_FLASH_DURATION after a hit.
    // - Invulnerability blink: smooth alpha pulse driven by the EXISTING
    //   m_invulnerabilityTimer (~4 Hz) for the remainder of the window.
    // The flash takes precedence; normal WHITE tint returns automatically.
    Color hullTint = WHITE;
    if (m_invulnerabilityTimer > 0.0f)
    {
        const float blink = 0.5f + 0.5f * std::sin(m_invulnerabilityTimer * 25.0f);
        hullTint.a = static_cast<unsigned char>(70.0f + 185.0f * blink);
    }
    if (m_damageFlashTimer > 0.0f)
    {
        hullTint = Color{ 255, 70, 70, 255 };
    }

    // Critical-health red flash: fast blink (~5 Hz) driven by the shared
    // m_criticalFXTimer. A multiply tint cannot redden dark sprite pixels,
    // so the flash is an alpha-blended red redraw drawn just below.
    const bool critFlashOn = IsCriticalHealth() &&
        std::sin(m_criticalFXTimer * 30.0f) > 0.0f;

    // Materialization: hull/weapon opacity follows the respawn fade-in.
    // Multiplies whatever tint the hit/invulnerability logic produced.
    hullTint.a = static_cast<unsigned char>(hullTint.a * MaterializeAlpha());

    // raylib DrawTexturePro places the sprite's ORIGIN point at
    // (dest.x, dest.y): origin = sprite center -> sprite centers on
    // m_position and rotates around it.
    const Texture2D& hull = m_hullTextures[hullIndex];
    const float hullDrawSize = hull.width * SHIP_SCALE;
    const Rectangle src = { 0.0f, 0.0f, (float)hull.width, (float)hull.height };
    const Rectangle dest = { m_position.x, m_position.y, hullDrawSize, hullDrawSize };
    DrawTexturePro(hull, src, dest,
                   { hullDrawSize * 0.5f, hullDrawSize * 0.5f },
                   m_rotation * RAD2DEG + SPRITE_FACING_OFFSET_DEG, hullTint);

    // Critical-health flash layer: redraws the hull sprite blended toward
    // red (~55% alpha) so dark artwork still reads as a clear red flash.
    if (critFlashOn)
    {
        DrawTexturePro(hull, src, dest,
                       { hullDrawSize * 0.5f, hullDrawSize * 0.5f },
                       m_rotation * RAD2DEG + SPRITE_FACING_OFFSET_DEG,
                       Color{ 255, 30, 30, 140 });
    }

    // ------------------------------------------------------------------------
    // Weapon Sprite Rendering
    // Drawn only when a weapon is selected (keys 3-6). At startup/respawn
    // m_weapon == None and the standalone hull renders alone. Shares the
    // hull's nose-up cell convention -> identical transform (same +90
    // deg facing offset) so it mounts and rotates exactly with the ship.
    // Plays the weapon's fire strip once per shot, idle frame 0 otherwise.
    // ------------------------------------------------------------------------
    if (m_weapon != WeaponType::None)
    {
        const int weaponIndex = static_cast<int>(m_weapon);
        const Texture2D& weapon = m_weaponTextures[weaponIndex];
        const int weaponFrame = m_weaponFiring ? m_weaponFrame : 0;
        const Rectangle weaponSrc = { weaponFrame * WEAPON_CELL, 0.0f,
                                      WEAPON_CELL, WEAPON_CELL };
        // Mount offset: shifts the weapon sprite forward onto the nose line
        // so it attaches to the bow and never covers the hull body. Same
        // cell->ship transform as MuzzleWorldPositions (+90 deg, SHIP_SCALE).
        const Vector2 mountDelta = WeaponMountDelta(weaponIndex);
        const Vector2 mountLocal = { mountDelta.x * SHIP_SCALE,
                                     mountDelta.y * SHIP_SCALE };
        const Vector2 mountWorld = RotateLocalPoint(mountLocal, m_rotation + PI * 0.5f);
        const Rectangle weaponDest = { m_position.x + mountWorld.x,
                                       m_position.y + mountWorld.y,
                                       hullDrawSize, hullDrawSize };
        DrawTexturePro(weapon, weaponSrc, weaponDest,
                       { hullDrawSize * 0.5f, hullDrawSize * 0.5f },
                       m_rotation * RAD2DEG + SPRITE_FACING_OFFSET_DEG, hullTint);

        // Same critical flash layer for the mounted weapon sprite.
        if (critFlashOn)
        {
            DrawTexturePro(weapon, weaponSrc, weaponDest,
                           { hullDrawSize * 0.5f, hullDrawSize * 0.5f },
                           m_rotation * RAD2DEG + SPRITE_FACING_OFFSET_DEG,
                           Color{ 255, 30, 30, 140 });
        }
    }

    // ------------------------------------------------------------------------
    // Engine Flame Rendering
    // Hidden while stationary or dead. Flame frame is pinned at the rear
    // nozzle (FLAME_ATTACH point) and rotated with the ship, so the exhaust
    // always trails behind the nose direction.
    // ------------------------------------------------------------------------
    // Respawn ignition: while materializing, the engine shows the spin-up
    // strip as an ignition flame even without thrust input; normal flame
    // rules resume the moment the sequence ends.
    const bool materializing = m_respawnTimer > 0.0f;
    if ((m_isThrustingForward || materializing) && !m_isDead)
    {
        Texture2D flame;
        Rectangle flameSrc;
        unsigned char flameAlpha = 255;

        if (materializing)
        {
            flame = m_flameSpinUp;
            const int spinUpFrames = flame.width / static_cast<int>(FLAME_CELL);
            const float elapsed = RESPAWN_FX_DURATION - m_respawnTimer;
            const int f = std::min(spinUpFrames - 1,
                                   static_cast<int>(elapsed * FLAME_FPS));
            flameSrc = { static_cast<float>(f) * FLAME_CELL, 0.0f,
                         FLAME_CELL, FLAME_CELL };
            flameAlpha = static_cast<unsigned char>(255.0f * MaterializeAlpha());
        }
        else
        {
            flame = (m_flameMode == 0) ? m_flameNormal
                  : (m_flameMode == 1) ? m_flameSpinUp
                                       : m_flameBoost;
            flameSrc = { static_cast<float>(m_flameFrame) * FLAME_CELL, 0.0f,
                         FLAME_CELL, FLAME_CELL };
        }

        const float flameSize = FLAME_CELL * SHIP_SCALE;

        // Nozzle position in world space: ship-local rear offset rotated by m_rotation
        const Vector2 nozzleLocal = { NOZZLE_LOCAL.x * SHIP_SCALE, NOZZLE_LOCAL.y * SHIP_SCALE };
        const Vector2 nozzle = { m_position.x + RotateLocalPoint(nozzleLocal, m_rotation).x,
                                 m_position.y + RotateLocalPoint(nozzleLocal, m_rotation).y };

        // raylib DrawTexturePro places the sprite's ORIGIN point at
        // (dest.x, dest.y): origin = FLAME_ATTACH -> the exhaust's attach
        // point lands on the nozzle and the frame rotates around it.
        const Vector2 attach = { FLAME_ATTACH.x * SHIP_SCALE, FLAME_ATTACH.y * SHIP_SCALE };
        const Rectangle flameDest = { nozzle.x, nozzle.y, flameSize, flameSize };

        DrawTexturePro(flame, flameSrc, flameDest, attach,
                       m_rotation * RAD2DEG + SPRITE_FACING_OFFSET_DEG,
                       Color{ 255, 255, 255, flameAlpha });
    }

    // ------------------------------------------------------------------------
    // Shield System Rendering
    // All four shields draw here, above hull+flame, below the death explosion.
    // ------------------------------------------------------------------------
    DrawShields();

    // Respawn materialization FX draws above the ship it assembles.
    DrawRespawnFX();
    } // !m_isDead

    // Death explosion renders in world space at the death position,
    // independent of ship rotation and mouse cursor.
    DrawExplosion();
}
