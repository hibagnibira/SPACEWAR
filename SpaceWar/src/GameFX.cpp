// ============================================================================
// File: GameFX.cpp
// Description: Visual-effects methods of the Game class — healing-stone
//              collection FX, shield impact FX, heal glow, aiming reticle.
//              Split from Game.cpp; all state remains private in Game.h.
// ============================================================================

#include "Game.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

// ----------------------------------------------------------------------------
// Healing-stone collection FX (visual only — no gameplay effect)
// ----------------------------------------------------------------------------
constexpr int   COLLECT_PARTICLE_COUNT  = 14;    // gold/cyan motes per pickup
constexpr float COLLECT_PARTICLE_LIFE   = 0.60f; // seconds to reach the ship
constexpr float COLLECT_PARTICLE_SPEED  = 520.0f;// homing speed, world px/s
constexpr float COLLECT_BURST_DURATION  = 0.38f; // expanding ring lifetime
constexpr float COLLECT_FLASH_TIME     = 0.12f; // bright core phase of burst
constexpr float HEAL_GLOW_DURATION      = 1.2f;  // yellow glow around player

// ----------------------------------------------------------------------------
// Shield impact FX (visual only — projectiles already disappear on block)
// ----------------------------------------------------------------------------
constexpr float SHIELD_IMPACT_DURATION    = 0.30f; // flash + ripple lifetime
constexpr float SHIELD_IMPACT_FLASH_TIME  = 0.12f; // bright flash portion
constexpr float SHIELD_IMPACT_MAX_RADIUS  = 36.0f; // ripple end radius, px

// ----------------------------------------------------------------------------
// Cosmic energy gathering (black-hole teleport only)
// ----------------------------------------------------------------------------
constexpr int   COSMIC_MOTE_MAX         = 420;    // hard cap, no accumulation
constexpr float COSMIC_SPAWN_MIN_RADIUS = 90.0f;  // ring inner edge, world px
constexpr float COSMIC_SPAWN_MAX_RADIUS = 210.0f; // ring outer edge, world px

// ----------------------------------------------------------------------------
// Asteroid destruction FX (visual only — rocks are removed by Game)
// ----------------------------------------------------------------------------
constexpr float DEBRIS_LIFE_MIN   = 0.45f;  // seconds
constexpr float DEBRIS_LIFE_MAX   = 0.90f;
constexpr float DEBRIS_SPEED_BASE = 140.0f;// px/s at radius ~24, scales with size
constexpr float DEBRIS_DRAG       = 3.0f;   // exponential velocity damping /s
constexpr int   DEBRIS_CHIPS_PER_10PX = 3;  // chip count scales with rock radius

// ----------------------------------------------------------------------------
// Asteroid blast FX (visual only — expanding shockwave ring + hot core)
// ----------------------------------------------------------------------------
constexpr float BLAST_DURATION      = 0.45f; // ring lifetime, seconds
constexpr float BLAST_MAX_RADIUS    = 90.0f;// ring end radius at radius=90
constexpr float BLAST_FLASH_TIME    = 0.10f; // hot core phase

// ----------------------------------------------------------------------------
// Asteroid explosion strips (enemy "Destruction" PNG sheets, visual FX only)
// ----------------------------------------------------------------------------
constexpr float EXPLOSION_DURATION       = 0.90f; // one full strip, seconds
// Asteroid explosion audio uses a single shared WAV (see ExplosionAssets);
// each qualifying collision event triggers it exactly once at spawn time.
constexpr float EXPLOSION_WORLD_MIN      = 72.0f; // smallest blast draw size
constexpr float EXPLOSION_WORLD_MAX      = 460.0f;// largest blast draw size
// Combined rock radii above which a pair explosion uses the large
// (128px-frame) destruction strips instead of the small (64px) ones.
constexpr float LARGE_EXPLOSION_REACH    = 100.0f;

// ----------------------------------------------------------------------------
// Healing-stone collection FX
// ----------------------------------------------------------------------------

void Game::SpawnStoneCollectEffect(Vector2 pos)
{
    // One burst ring at the exact collection point.
    m_collectBursts.push_back({ pos, 0.0f });

    // Gold + cyan motes flung outward, then homing onto the player.
    for (int i = 0; i < COLLECT_PARTICLE_COUNT; ++i)
    {
        const float angle = static_cast<float>(GetRandomValue(0, 628)) / 100.0f;
        const float speed = 140.0f + static_cast<float>(GetRandomValue(0, 140));
        const bool gold = (i % 3) != 2; // ~2 gold : 1 cyan mix
        CollectParticle p;
        p.position = pos;
        p.velocity = { std::cos(angle) * speed, std::sin(angle) * speed };
        p.life = COLLECT_PARTICLE_LIFE * (0.8f + static_cast<float>(GetRandomValue(0, 40)) / 100.0f);
        p.maxLife = p.life;
        p.color = gold ? Color{ 255, 205, 90, 255 }  // warm gold
                       : Color{ 110, 225, 255, 255 }; // cool cyan
        m_collectParticles.push_back(p);
    }

    // Brief yellow glow communicates the health restoration on the ship.
    m_healGlowTimer = HEAL_GLOW_DURATION;
}

void Game::UpdateCollectEffects(float dt)
{
    const Vector2 target = m_player.m_position;

    // Homing particles: velocity eases toward the player each frame, so
    // they arc smoothly in rather than snapping to a straight line.
    for (auto it = m_collectParticles.begin(); it != m_collectParticles.end(); )
    {
        it->life -= dt;
        const float dx = target.x - it->position.x;
        const float dy = target.y - it->position.y;
        const float dist = std::hypot(dx, dy);

        if (it->life <= 0.0f || dist < 10.0f)
        {
            it = m_collectParticles.erase(it);
            continue;
        }

        const Vector2 desired = { (dx / dist) * COLLECT_PARTICLE_SPEED,
                                  (dy / dist) * COLLECT_PARTICLE_SPEED };
        const float k = std::min(1.0f, 9.0f * dt); // exponential-ish ease
        it->velocity.x += (desired.x - it->velocity.x) * k;
        it->velocity.y += (desired.y - it->velocity.y) * k;
        it->position.x += it->velocity.x * dt;
        it->position.y += it->velocity.y * dt;
        ++it;
    }

    for (auto it = m_collectBursts.begin(); it != m_collectBursts.end(); )
    {
        it->timer += dt;
        if (it->timer >= COLLECT_BURST_DURATION)
        {
            it = m_collectBursts.erase(it);
        }
        else
        {
            ++it;
        }
    }

    if (m_healGlowTimer > 0.0f)
    {
        m_healGlowTimer -= dt;
        if (m_healGlowTimer < 0.0f) m_healGlowTimer = 0.0f;
    }
}

// ----------------------------------------------------------------------------
// Asteroid destruction FX
// ----------------------------------------------------------------------------

void Game::SpawnAsteroidDebris(Vector2 pos, float radius)
{
    // Rock-toned palette matching the asteroid sprites (warm gray-brown).
    static const Color ROCK_COLORS[] =
    {
        { 118, 112, 104, 255 },
        {  88,  84,  78, 255 },
        { 148, 138, 122, 255 },
        {  70,  66,  60, 255 },
    };
    constexpr int ROCK_COLOR_COUNT = sizeof(ROCK_COLORS) / sizeof(ROCK_COLORS[0]);

    // Chip count scales with the destroyed rock's size (clamped for perf).
    int chipCount = static_cast<int>(radius / 10.0f) * DEBRIS_CHIPS_PER_10PX + 6;
    if (chipCount > 26) chipCount = 26;

    for (int i = 0; i < chipCount; ++i)
    {
        const float angle = static_cast<float>(GetRandomValue(0, 628)) / 100.0f;
        const float speed = DEBRIS_SPEED_BASE * (radius / 24.0f) *
            (0.5f + static_cast<float>(GetRandomValue(0, 100)) / 100.0f);
        AsteroidDebris chip;
        chip.position = pos;
        chip.velocity = { std::cos(angle) * speed, std::sin(angle) * speed };
        chip.maxLife = DEBRIS_LIFE_MIN +
            static_cast<float>(GetRandomValue(0, 100)) / 100.0f * (DEBRIS_LIFE_MAX - DEBRIS_LIFE_MIN);
        chip.life = chip.maxLife;
        chip.size = 1.5f + static_cast<float>(GetRandomValue(0, 30)) / 10.0f; // 1.5-4.5 px
        chip.color = ROCK_COLORS[GetRandomValue(0, ROCK_COLOR_COUNT - 1)];
        m_asteroidDebris.push_back(chip);
    }
}

void Game::SpawnAsteroidBlast(Vector2 pos, float radius)
{
    m_asteroidBlasts.push_back({ pos, radius, 0.0f });
}

// ----------------------------------------------------------------------------
// Explosion assets: four enemy-1 "Destruction" sprite strips + two sounds.
// Each PNG is a horizontal strip of square frames (frame size = strip
// height). Trailing empty frames were trimmed from frameCount. Everything
// is loaded once process-wide via a static holder and released at exit —
// individual explosions never load textures or sounds.
// ----------------------------------------------------------------------------
namespace
{
    struct ExplosionStrip
    {
        Texture2D texture;
        int frameW;
        int frameH;
        int frameCount;  // usable (non-empty) frames
        int startFrame;  // first frame drawn (opening poses may be skipped)
    };

    Texture2D LoadFxTexture(const char* relPath)
    {
        if (FileExists(relPath))
        {
            Texture2D tex = LoadTexture(relPath);
            SetTextureFilter(tex, TEXTURE_FILTER_POINT);
            return tex;
        }
        const std::string debugPath = std::string("../../") + relPath;
        Texture2D tex = LoadTexture(debugPath.c_str());
        SetTextureFilter(tex, TEXTURE_FILTER_POINT);
        return tex;
    }

    Sound LoadFxSound(const char* relPath)
    {
        if (FileExists(relPath))
        {
            return LoadSound(relPath);
        }
        const std::string debugPath = std::string("../../") + relPath;
        return LoadSound(debugPath.c_str());
    }

    struct ExplosionAssets
    {
        // Indices 0-1 = small/medium collisions, 2-3 = large collisions.
        ExplosionStrip strips[4];
        // Single asteroid explosion sound — triggered once per qualifying
        // collision event (player contact / visible asteroid-asteroid hit).
        Sound explosionSound;

        ExplosionAssets()
        {
            constexpr const char* STRIP_PATHS[] =
            {
                "assets/enemies/enemy 1/Destruction/PNGs/Fighter Destruction.png",     // 64px x 8
                "assets/enemies/enemy 1/Destruction/PNGs/Bomber Destruction.png",      // 64px x 8
                "assets/enemies/enemy 1/Destruction/PNGs/Dreadnought Destruction.png", // 128px x 12
                "assets/enemies/enemy 1/Destruction/PNGs/Battlecruiser Destruction.png"// 128px x 14
            };
            constexpr int STRIP_W[] = { 64, 64, 128, 128 };
            constexpr int STRIP_FRAMES[] = { 8, 8, 12, 14 };
            for (int i = 0; i < 4; ++i)
            {
                strips[i].texture = LoadFxTexture(STRIP_PATHS[i]);
                strips[i].frameW = STRIP_W[i];
                strips[i].frameH = STRIP_W[i]; // strips are square frames
                strips[i].frameCount = (strips[i].texture.id != 0)
                                     ? STRIP_FRAMES[i] : 0;
            }

            explosionSound = LoadFxSound("assets/Sound effects/background/astroids_exploision1.wav");
            if (explosionSound.frameCount > 0) SetSoundVolume(explosionSound, 0.65f);
        }
        ~ExplosionAssets()
        {
            for (int i = 0; i < 4; ++i)
            {
                if (strips[i].texture.id != 0) UnloadTexture(strips[i].texture);
            }
            if (explosionSound.frameCount > 0) UnloadSound(explosionSound);
        }
    };

    const ExplosionAssets& GetExplosionAssets()
    {
        static ExplosionAssets assets;
        return assets;
    }

    // ----------------------------------------------------------------------------
    // Enemy destruction strips: the matching "Destruction" animation for every
    // selectable hull variant, indexed as (enemyKind - 1) * 3 + variant so
    // Game can look one up from the enemy's skin-table index.
    //   kind 1 (Pack 1):   Fighter, Frigate, Torpedo Ship
    //   kind 2 (Pack 2):   Torpedo Ship, Frigate, Fighter   (Nairan)
    //   kind 3 (Pack 3):   Frigate, Bomber, Battlecruiser  (Nautolan)
    // frameCount values are the usable (non-empty) frame counts — trailing
    // blank cells were verified and trimmed.
    // ----------------------------------------------------------------------------
    struct EnemyDestructionAssets
    {
        // 10 strips: kinds 1/2 have 3 variants each; kind 3 (Nautolan) has
        // a 4th — the Dreadnought hull used by the Type 3 enemy.
        ExplosionStrip strips[10];

        EnemyDestructionAssets()
        {
            constexpr const char* PATHS[] =
            {
                // Type 1 — Pack 1
                "assets/enemies/enemy 1/Destruction/PNGs/Fighter Destruction.png",
                "assets/enemies/enemy 1/Destruction/PNGs/Frigate Destruction.png",
                "assets/enemies/enemy 1/Destruction/PNGs/Torpedo Ship Destruction.png",
                // Type 2 — Pack 2 (Nairan)
                "assets/enemies/enemy 2/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Destruction/PNGs/Nairan - Torpedo Ship -  Destruction.png",
                "assets/enemies/enemy 2/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Destruction/PNGs/Nairan - Frigate -  Destruction.png",
                "assets/enemies/enemy 2/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Destruction/PNGs/Nairan - Fighter -  Destruction.png",
                // Type 3 — Pack 3 (Nautolan)
                "assets/enemies/enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Destruction/PNGs/Nautolan Ship - Frigate.png",
                "assets/enemies/enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Destruction/PNGs/Nautolan Ship - Bomber.png",
                "assets/enemies/enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Destruction/PNGs/Nautolan Ship - Battlecruiser.png",
                // Type 3 variant 3 — Dreadnought (index 9)
                "assets/enemies/enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Destruction/PNGs/Nautolan Ship - Dreadnought.png"
            };
            constexpr int FRAME_COUNTS[] = { 8, 9, 9, 16, 16, 16, 9, 9, 12, 12 };
            // Every enemy destruction strip skips the first three frames
            // (wind-up / intact-hull poses) so playback begins at frame
            // index 3 — the moment of impact — for all types and variants.
            constexpr int START_FRAMES[] = { 3, 3, 3, 3, 3, 3, 3, 3, 3, 3 };
            for (int i = 0; i < 10; ++i)
            {
                strips[i].texture = LoadFxTexture(PATHS[i]);
                strips[i].frameW = (strips[i].texture.id != 0) ? strips[i].texture.height : 0;
                strips[i].frameH = strips[i].frameW; // strips are square frames
                strips[i].frameCount = (strips[i].texture.id != 0)
                                     ? FRAME_COUNTS[i] : 0;
                strips[i].startFrame = START_FRAMES[i];
            }
        }
        ~EnemyDestructionAssets()
        {
            for (int i = 0; i < 10; ++i)
            {
                if (strips[i].texture.id != 0) UnloadTexture(strips[i].texture);
            }
        }
    };

    const EnemyDestructionAssets& GetEnemyDestructionAssets()
    {
        static EnemyDestructionAssets assets;
        return assets;
    }

    // ----------------------------------------------------------------------------
    // Enemy/contact audio: shared one-shot sounds owned here (same convention
    // as ExplosionAssets) and triggered by gameplay events in Game. Each
    // file is loaded exactly once for the process lifetime.
    // ----------------------------------------------------------------------------
    struct EnemyAudioAssets
    {
        Sound shoot;        // enemies/shooting enemy.mp3 — all six shooter forms
        Sound stoneTouch;   // enemies/stone touching.flac — shielded rock contact
        Sound alarm;        // player/alarm.wav — W5 Bomb Apocalypse warning

        EnemyAudioAssets()
        {
            shoot = LoadFxSound("assets/Sound effects/enemies/shooting enemy.mp3");
            if (shoot.frameCount > 0) SetSoundVolume(shoot, 0.55f);

            stoneTouch = LoadFxSound("assets/Sound effects/enemies/stone touching.flac");
            if (stoneTouch.frameCount > 0) SetSoundVolume(stoneTouch, 0.5f);

            alarm = LoadFxSound("assets/Sound effects/player/alarm.wav");
            if (alarm.frameCount > 0) SetSoundVolume(alarm, 0.60f);
        }
        ~EnemyAudioAssets()
        {
            if (shoot.frameCount > 0) UnloadSound(shoot);
            if (stoneTouch.frameCount > 0) UnloadSound(stoneTouch);
            if (alarm.frameCount > 0) UnloadSound(alarm);
        }
    };

    const EnemyAudioAssets& GetEnemyAudioAssets()
    {
        static EnemyAudioAssets assets;
        return assets;
    }

    // ----------------------------------------------------------------------------
    // Final Round boss audio: layered one-shots built ONLY from samples that
    // already exist in the project (no new assets). The shared enemy shot
    // sound is reused through GetEnemyAudioAssets() — it is deliberately
    // NOT loaded a second time here. Each boss cue is 2-3 quiet layers so
    // the boss reads heavier than regular enemies without clipping.
    // ----------------------------------------------------------------------------
    struct BossAudioAssets
    {
        Sound entranceA;    // enemies/black hole open.mp3 — dramatic swell
        Sound entranceB;    // player/explosion 2.wav — deep impact tail
        Sound whoosh;       // enemies/bomb throw.wav — low weight under shots
        Sound pulseEnergy;  // Light Bomb/magic_spell.wav — radial-burst energy
        Sound pulseFire;    // Light Bomb/magic_chorus.wav — powerful firing layer
        Sound ringSparkle;  // Light Bomb/fairy_sound.wav — circular pattern shimmer
        Sound shieldOn;     // player/Healing Shields activation.mp3
        Sound shieldOnLow;  // player/health_charge.wav — subtle low layer
        Sound shieldOff;    // player/sheilds ending.wav — shield collapse
        Sound magicShimmer; // Light Bomb/magic_shimmer.wav — sparkle layer
        Sound hit;          // player/player damage.wav — only hit sample in project
        Sound hitLow;       // player/explosion 1.wav — deeper impact layer
        Sound deathA;       // player/explosion 1.wav
        Sound deathB;       // player/explosion 2.wav
        Sound deathC;       // Light Bomb/supernatural_explosion.wav — finale layer

        BossAudioAssets()
        {
            entranceA = LoadFxSound("assets/Sound effects/enemies/black hole open.mp3");
            if (entranceA.frameCount > 0) SetSoundVolume(entranceA, 0.70f);
            entranceB = LoadFxSound("assets/Sound effects/player/explosion 2.wav");
            if (entranceB.frameCount > 0) SetSoundVolume(entranceB, 0.50f);

            whoosh = LoadFxSound("assets/Sound effects/enemies/bomb throw.wav");
            if (whoosh.frameCount > 0) SetSoundVolume(whoosh, 0.30f);

            constexpr const char* BOMB_SND =
                "assets/Light Bomb/Light Bomb/Sound/";
            pulseEnergy  = LoadFxSound((std::string(BOMB_SND) + "magic_spell.wav").c_str());
            if (pulseEnergy.frameCount > 0) SetSoundVolume(pulseEnergy, 0.55f);
            pulseFire    = LoadFxSound((std::string(BOMB_SND) + "magic_chorus.wav").c_str());
            if (pulseFire.frameCount > 0) SetSoundVolume(pulseFire, 0.45f);
            ringSparkle  = LoadFxSound((std::string(BOMB_SND) + "fairy_sound.wav").c_str());
            if (ringSparkle.frameCount > 0) SetSoundVolume(ringSparkle, 0.40f);
            magicShimmer = LoadFxSound((std::string(BOMB_SND) + "magic_shimmer.wav").c_str());
            if (magicShimmer.frameCount > 0) SetSoundVolume(magicShimmer, 0.45f);
            deathC       = LoadFxSound((std::string(BOMB_SND) + "supernatural_explosion.wav").c_str());
            if (deathC.frameCount > 0) SetSoundVolume(deathC, 0.75f);

            shieldOn     = LoadFxSound("assets/Sound effects/player/Healing Shields activation.mp3");
            if (shieldOn.frameCount > 0) SetSoundVolume(shieldOn, 0.65f);
            shieldOnLow  = LoadFxSound("assets/Sound effects/player/health_charge.wav");
            if (shieldOnLow.frameCount > 0) SetSoundVolume(shieldOnLow, 0.40f);
            shieldOff    = LoadFxSound("assets/Sound effects/player/sheilds ending.wav");
            if (shieldOff.frameCount > 0) SetSoundVolume(shieldOff, 0.75f);
            hit          = LoadFxSound("assets/Sound effects/player/player damage.wav");
            if (hit.frameCount > 0) SetSoundVolume(hit, 0.55f);
            hitLow       = LoadFxSound("assets/Sound effects/player/explosion 1.wav");
            if (hitLow.frameCount > 0) SetSoundVolume(hitLow, 0.30f);
            deathA       = LoadFxSound("assets/Sound effects/player/explosion 1.wav");
            if (deathA.frameCount > 0) SetSoundVolume(deathA, 0.85f);
            deathB       = LoadFxSound("assets/Sound effects/player/explosion 2.wav");
            if (deathB.frameCount > 0) SetSoundVolume(deathB, 0.85f);
        }
        ~BossAudioAssets()
        {
            Sound* all[] = { &entranceA, &entranceB, &whoosh, &pulseEnergy,
                             &pulseFire, &ringSparkle, &shieldOn, &shieldOnLow,
                             &shieldOff, &magicShimmer, &hit, &hitLow,
                             &deathA, &deathB, &deathC };
            for (Sound* s : all)
            {
                if (s->frameCount > 0) UnloadSound(*s);
            }
        }
    };

    const BossAudioAssets& GetBossAudioAssets()
    {
        static BossAudioAssets assets;
        return assets;
    }

    void PlayBossLayer(const Sound& sfx)
    {
        if (sfx.frameCount > 0)
        {
            PlaySound(sfx);
        }
    }
}

// ----------------------------------------------------------------------------
// SpawnAsteroidExplosion
// Queues one animated strip at the destruction point. Visual only — audio
// is triggered separately and exactly once by the qualifying collision
// event (see TriggerAsteroidExplosionSound), never by this function or
// by the animation update/draw path.
// ----------------------------------------------------------------------------
void Game::SpawnAsteroidExplosion(Vector2 pos, float collisionReach)
{
    const ExplosionAssets& assets = GetExplosionAssets();

    // Small/medium rocks get the 64px strips; anything involving a large
    // rock gets the 128px strips for a proportionally bigger fireball.
    const int stripIndex = (collisionReach > LARGE_EXPLOSION_REACH)
                         ? 2 + GetRandomValue(0, 1)
                         : GetRandomValue(0, 1);
    const ExplosionStrip& strip = assets.strips[stripIndex];
    if (strip.frameCount <= 0)
    {
        return; // asset missing — debris/blast FX still cover the event
    }

    float worldSize = collisionReach * 2.4f;
    if (worldSize < EXPLOSION_WORLD_MIN) worldSize = EXPLOSION_WORLD_MIN;
    if (worldSize > EXPLOSION_WORLD_MAX) worldSize = EXPLOSION_WORLD_MAX;

    m_asteroidExplosions.push_back({ pos, 0.0f, stripIndex,
                                     worldSize / static_cast<float>(strip.frameW) });
}

// ----------------------------------------------------------------------------
// SpawnEnemyExplosion
// Queues the hull-matched destruction strip at the enemy's position. The
// enemy itself is already dead (IsDestroyed) — this is purely the visual
// played where it died. Visual only; scoring/respawn are handled by Game.
// ----------------------------------------------------------------------------
void Game::SpawnEnemyExplosion(Vector2 pos, int enemyKind, int variant, float drawSize)
{
    const EnemyDestructionAssets& assets = GetEnemyDestructionAssets();

    int index = (enemyKind - 1) * 3 + variant;
    if (index < 0 || index >= 10) index = 0;
    const ExplosionStrip& strip = assets.strips[index];
    if (strip.frameCount <= 0 || strip.frameW <= 0)
    {
        return; // asset missing — the enemy simply vanishes as before
    }

    // Each frame is drawn at ~2x the hull's world size so the breakup reads
    // clearly; clamped so small/large hulls stay sane.
    float worldSize = drawSize * 2.0f;
    if (worldSize < EXPLOSION_WORLD_MIN) worldSize = EXPLOSION_WORLD_MIN;
    if (worldSize > EXPLOSION_WORLD_MAX) worldSize = EXPLOSION_WORLD_MAX;

    m_enemyExplosions.push_back({ pos, 0.0f, index,
                                  worldSize / static_cast<float>(strip.frameW) });
}

// ----------------------------------------------------------------------------
// SpawnBombExplosion
// The Type 3 bomb finale: the Fighter Destruction sheet (enemy 1 pack,
// strips[0]) played from frame 3 — the opening poses are skipped so the
// blast reads immediately. Drawn centered exactly on the detonation point.
// ----------------------------------------------------------------------------
void Game::SpawnBombExplosion(Vector2 pos, float worldSize)
{
    const EnemyDestructionAssets& assets = GetEnemyDestructionAssets();
    const ExplosionStrip& strip = assets.strips[0]; // Fighter Destruction
    if (strip.frameCount <= 0 || strip.frameW <= 0)
    {
        return;
    }

    if (worldSize < EXPLOSION_WORLD_MIN) worldSize = EXPLOSION_WORLD_MIN;
    if (worldSize > EXPLOSION_WORLD_MAX) worldSize = EXPLOSION_WORLD_MAX;

    // frames 3..end (the sheet has 8 frames -> 5 blast frames play).
    m_enemyExplosions.push_back({ pos, 0.0f, 0,
                                  worldSize / static_cast<float>(strip.frameW), 3 });
}

// ----------------------------------------------------------------------------
// TriggerAsteroidExplosionSound
// Plays astroids_exploision1.wav exactly once. Called only at the moment a
// qualifying collision is registered — player contact, or an
// asteroid-asteroid hit inside the camera view. Projectile kills and the
// animation update/draw paths never reach this function.
// ----------------------------------------------------------------------------
void Game::TriggerAsteroidExplosionSound()
{
    const ExplosionAssets& assets = GetExplosionAssets();
    if (assets.explosionSound.frameCount > 0)
    {
        PlaySound(assets.explosionSound);
    }
}

// ----------------------------------------------------------------------------
// PlayEnemyShootSound
// One shared shot sound for every enemy form (Type 1 Fighter/Frigate/
// Torpedo, Type 2 Torpedo/Frigate/Fighter). Called once per fire trigger —
// never per projectile inside a burst and never per frame. A short
// process-wide throttle keeps simultaneous triggers from stacking into
// an overwhelming wall of identical samples.
// ----------------------------------------------------------------------------
void Game::PlayEnemyShootSound()
{
    const EnemyAudioAssets& audio = GetEnemyAudioAssets();
    if (audio.shoot.frameCount <= 0)
    {
        return;
    }

    static double s_lastPlayTime = -1.0;
    const double now = GetTime();
    if (now - s_lastPlayTime < 0.05) // 50 ms minimum gap between plays
    {
        return;
    }
    s_lastPlayTime = now;
    PlaySound(audio.shoot);
}

// ----------------------------------------------------------------------------
// PlayStoneTouchSound
// Shielded asteroid-player contact: played once per contact entry (the
// caller edge-latches per asteroid), so sustained overlap stays silent.
// ----------------------------------------------------------------------------
void Game::PlayStoneTouchSound()
{
    const EnemyAudioAssets& audio = GetEnemyAudioAssets();
    if (audio.stoneTouch.frameCount > 0)
    {
        PlaySound(audio.stoneTouch);
    }
}

// ----------------------------------------------------------------------------
// PlayApocalypseAlarmSound
// Wave-5 Bomb Apocalypse warning: the existing alarm.wav asset, played
// once when the ~1.5s warning phase begins — never per frame, never
// during any other wave or event.
// ----------------------------------------------------------------------------
void Game::PlayApocalypseAlarmSound()
{
    const EnemyAudioAssets& audio = GetEnemyAudioAssets();
    if (audio.alarm.frameCount > 0)
    {
        PlaySound(audio.alarm);
    }
}

// ----------------------------------------------------------------------------
// Boss audio — all cues are thin layers over sounds already used by Waves
// 1-5. Called only on real boss events; nothing here runs during waves.
// ----------------------------------------------------------------------------

// Boss entrance: dramatic transition swell + a deep impact tail. Fired
// once when the Final Round is armed (PrepareFinalRound).
void Game::PlayBossEntranceSound()
{
    const BossAudioAssets& audio = GetBossAudioAssets();
    PlayBossLayer(audio.entranceA);
    PlayBossLayer(audio.entranceB);
}

// Shared volley fire cue: the same enemy shot sample every other enemy
// uses (reused via EnemyAudioAssets — not loaded twice) under a quiet
// whoosh layer for weight. Called once per volley, never per projectile.
void Game::PlayBossShotSound()
{
    const BossAudioAssets& audio = GetBossAudioAssets();
    const EnemyAudioAssets& enemy = GetEnemyAudioAssets();
    PlayBossLayer(enemy.shoot);
    PlayBossLayer(audio.whoosh);
}

// PulseBurst volley: energy charge (magic_spell) + powerful firing layer
// (magic_chorus) over the shared shot — the radial attack's signature.
void Game::PlayBossPulseSound()
{
    const BossAudioAssets& audio = GetBossAudioAssets();
    PlayBossShotSound();
    PlayBossLayer(audio.pulseEnergy);
    PlayBossLayer(audio.pulseFire);
}

// Ring volley: shared shot + a light sparkle pair so the full-circle
// pattern reads differently from the PulseBurst fan.
void Game::PlayBossRingSound()
{
    const BossAudioAssets& audio = GetBossAudioAssets();
    PlayBossShotSound();
    PlayBossLayer(audio.ringSparkle);
    PlayBossLayer(audio.magicShimmer); // magic_shimmer — quiet shimmer
}

// Landed-hit thud: the project's only hit-impact sample under a quiet
// explosion tail. Rate-limited so dense volleys cannot stack into noise.
void Game::PlayBossHitSound()
{
    static double s_lastHitSound = -1.0;
    const double now = GetTime();
    if (now - s_lastHitSound < 0.08) // 80 ms minimum gap between plays
    {
        return;
    }
    s_lastHitSound = now;

    const BossAudioAssets& audio = GetBossAudioAssets();
    PlayBossLayer(audio.hit);
    PlayBossLayer(audio.hitLow);
}

// Shield edge cue: activation = shield-up chime + low charge; depletion =
// shield-down collapse + energy discharge sparkle. Distinct by design.
void Game::PlayBossShieldSound(bool activated)
{
    const BossAudioAssets& audio = GetBossAudioAssets();
    if (activated)
    {
        PlayBossLayer(audio.shieldOn);
        PlayBossLayer(audio.shieldOnLow);
    }
    else
    {
        PlayBossLayer(audio.shieldOff);
        PlayBossLayer(audio.magicShimmer);
    }
}

// Boss death: three existing explosion samples stacked — the same
// finale Bomb.cpp uses (supernatural_explosion) plus both player
// explosion layers. Fired once at the killing blow, in sync with the
// death strip.
void Game::PlayBossDeathSound()
{
    const BossAudioAssets& audio = GetBossAudioAssets();
    PlayBossLayer(audio.deathA);
    PlayBossLayer(audio.deathB);
    PlayBossLayer(audio.deathC);
}

// ----------------------------------------------------------------------------
// SpawnAsteroidImpactFX — REMOVED
// Player<->asteroid contact now uses the full destruction package
// (SpawnAsteroidExplosion + blast + debris), same as every other kill.
// ----------------------------------------------------------------------------

void Game::UpdateAsteroidFX(float dt)
{
    const float drag = std::exp(-DEBRIS_DRAG * dt);
    for (auto it = m_asteroidDebris.begin(); it != m_asteroidDebris.end(); )
    {
        it->life -= dt;
        if (it->life <= 0.0f)
        {
            it = m_asteroidDebris.erase(it);
            continue;
        }
        it->velocity.x *= drag;
        it->velocity.y *= drag;
        it->position.x += it->velocity.x * dt;
        it->position.y += it->velocity.y * dt;
        ++it;
    }

    for (auto it = m_asteroidBlasts.begin(); it != m_asteroidBlasts.end(); )
    {
        it->timer += dt;
        if (it->timer >= BLAST_DURATION)
        {
            it = m_asteroidBlasts.erase(it);
        }
        else
        {
            ++it;
        }
    }

    for (auto it = m_asteroidExplosions.begin(); it != m_asteroidExplosions.end(); )
    {
        it->timer += dt;
        if (it->timer >= EXPLOSION_DURATION)
        {
            it = m_asteroidExplosions.erase(it);
        }
        else
        {
            ++it;
        }
    }

    for (auto it = m_enemyExplosions.begin(); it != m_enemyExplosions.end(); )
    {
        it->timer += dt;
        if (it->timer >= EXPLOSION_DURATION)
        {
            it = m_enemyExplosions.erase(it);
        }
        else
        {
            ++it;
        }
    }

    // Meteor flame motes: drift slightly, fade out, erase when dead.
    for (auto it = m_meteorFlames.begin(); it != m_meteorFlames.end(); )
    {
        it->life -= dt;
        if (it->life <= 0.0f)
        {
            it = m_meteorFlames.erase(it);
            continue;
        }
        it->position.x += it->velocity.x * dt;
        it->position.y += it->velocity.y * dt;
        ++it;
    }

}

void Game::DrawAsteroidDebris() const
{
    for (const AsteroidDebris& chip : m_asteroidDebris)
    {
        const float fade = chip.life / chip.maxLife; // 1 -> 0
        const unsigned char alpha = static_cast<unsigned char>(230.0f * fade);
        DrawCircleV(chip.position, chip.size * (0.5f + fade * 0.5f),
                    Color{ chip.color.r, chip.color.g, chip.color.b, alpha });
    }
}

// ----------------------------------------------------------------------------
// DrawAsteroidBlasts
// Expanding rock-gray shockwave ring + hot flash core per destruction.
// ----------------------------------------------------------------------------
void Game::DrawAsteroidBlasts() const
{
    for (const AsteroidBlast& blast : m_asteroidBlasts)
    {
        const float t = blast.timer / BLAST_DURATION; // 0 -> 1

        // Hot core flash in the first BLAST_FLASH_TIME seconds
        if (blast.timer < BLAST_FLASH_TIME)
        {
            const float f = 1.0f - (blast.timer / BLAST_FLASH_TIME);
            const unsigned char fa = static_cast<unsigned char>(220.0f * f);
            const float coreR = blast.radius * (0.4f + 0.6f * f);
            DrawCircleV(blast.position, coreR,
                        Color{ 255, 205, 160, fa });   // warm ember
            DrawCircleV(blast.position, coreR * 0.4f,
                        Color{ 255, 240, 210, static_cast<unsigned char>(200.0f * f) });
        }

        // Expanding shockwave ring, radius scaled to the destroyed rock
        const float maxR = blast.radius * (BLAST_MAX_RADIUS / 90.0f);
        const float ringR = blast.radius * 0.3f + t * (maxR - blast.radius * 0.3f);
        const unsigned char ra = static_cast<unsigned char>(200.0f * (1.0f - t));
        DrawCircleLinesV(blast.position, ringR,
                         Color{ 200, 190, 175, ra });   // dust-gray ring
    }
}

void Game::UpdateShieldImpacts(float dt)
{
    for (auto it = m_shieldImpacts.begin(); it != m_shieldImpacts.end(); )
    {
        it->timer += dt;
        if (it->timer >= SHIELD_IMPACT_DURATION)
        {
            it = m_shieldImpacts.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

// ----------------------------------------------------------------------------
// DrawReticle
// Minimalist cyan crosshair in screen space, glued to the cursor. Four
// separated thin lines with a clear center; alpha breathes subtly while
// continuous fire is toggled on. Drawn over the world but under GAME OVER.
// ----------------------------------------------------------------------------
void Game::DrawReticle() const
{
    const Vector2 m = GetMousePosition();

    // Restrained sci-fi cyan; slightly brighter while shooting.
    float alpha = 200.0f;
    if (m_player.m_isShooting)
    {
        alpha *= 0.8f + 0.2f * static_cast<float>(std::sin(GetTime() * 10.0));
    }
    const Color reticleColor = { 90, 225, 255,
                                 static_cast<unsigned char>(alpha) };

    constexpr float GAP   = 6.0f;  // clear center so the target stays visible
    constexpr float LEN   = 9.0f;  // line reach from the gap edge
    constexpr float THICK = 2.0f;  // pixel-friendly thin stroke

    DrawLineEx({ m.x, m.y - GAP - LEN }, { m.x, m.y - GAP }, THICK, reticleColor);
    DrawLineEx({ m.x, m.y + GAP },     { m.x, m.y + GAP + LEN }, THICK, reticleColor);
    DrawLineEx({ m.x - GAP - LEN, m.y }, { m.x - GAP, m.y }, THICK, reticleColor);
    DrawLineEx({ m.x + GAP, m.y },     { m.x + GAP + LEN, m.y }, THICK, reticleColor);
}

// ----------------------------------------------------------------------------
// DrawHealGlow
// Soft golden bloom + ring around the ship after a pickup. Drawn BEFORE
// m_player.Draw() by Game::Draw so the hull always renders on top.
// ----------------------------------------------------------------------------
void Game::DrawHealGlow() const
{
    if (m_healGlowTimer > 0.0f)
    {
        const float t = 1.0f - (m_healGlowTimer / HEAL_GLOW_DURATION); // 0->1
        const float pulse = 0.75f + 0.25f * std::sin(t * 12.0f);
        const float fade = (1.0f - t) * pulse;
        const unsigned char bloomA = static_cast<unsigned char>(26.0f * fade);
        const unsigned char ringA  = static_cast<unsigned char>(90.0f * fade);
        if (bloomA > 0)
        {
            DrawCircleV(m_player.m_position, 64.0f, Color{ 255, 205, 80, bloomA });
            DrawCircleLinesEx(m_player.m_position, 52.0f, 5.0f,
                              Color{ 255, 215, 110, ringA });
        }
    }
}

// ----------------------------------------------------------------------------
// DrawCollectEffects
// Expanding gold bursts at pickup points + homing gold/cyan motes.
// ----------------------------------------------------------------------------
void Game::DrawCollectEffects() const
{
    for (const CollectBurst& burst : m_collectBursts)
    {
        const float t = burst.timer / COLLECT_BURST_DURATION; // 0->1

        // Bright golden core phase: quick filled flash + white-hot center
        // in the first COLLECT_FLASH_TIME seconds, then it hands off to
        // the expanding ring below.
        if (burst.timer < COLLECT_FLASH_TIME)
        {
            const float f = burst.timer / COLLECT_FLASH_TIME; // 1 -> 0
            const float fr = 1.0f - f;
            const unsigned char coreA = static_cast<unsigned char>(230.0f * f);
            DrawCircleV(burst.position, 12.0f + fr * 10.0f,
                        Color{ 255, 205, 90, coreA });
            DrawCircleV(burst.position, 5.0f,
                        Color{ 255, 244, 200,
                               static_cast<unsigned char>(200.0f * f) });
        }

        // Expanding golden ripple with a soft inner fill
        const float radius = 10.0f + t * 48.0f;
        const unsigned char alpha = static_cast<unsigned char>(220.0f * (1.0f - t));
        const unsigned char fillAlpha = static_cast<unsigned char>(alpha / 2);
        DrawCircleLinesV(burst.position, radius, Color{ 255, 205, 90, alpha });
        DrawCircleV(burst.position, radius * 0.55f, Color{ 255, 235, 160, fillAlpha });
    }
    for (const CollectParticle& p : m_collectParticles)
    {
        const float fade = p.life / p.maxLife; // 1 -> 0 over lifetime
        const unsigned char alpha = static_cast<unsigned char>(255.0f * fade * fade);
        const unsigned char haloAlpha = static_cast<unsigned char>(alpha / 3);
        const unsigned char streakAlpha = static_cast<unsigned char>(alpha / 2);
        // Soft glow halo + bright core reads as energy, not a plain dot
        DrawCircleV(p.position, 5.0f, Color{ p.color.r, p.color.g, p.color.b, haloAlpha });
        DrawCircleV(p.position, 2.6f, Color{ p.color.r, p.color.g, p.color.b, alpha });
        // Short motion streak opposite the velocity
        DrawLineEx({ p.position.x - p.velocity.x * 0.02f,
                     p.position.y - p.velocity.y * 0.02f },
                   p.position, 1.5f, Color{ p.color.r, p.color.g, p.color.b,
                                            streakAlpha });
    }
}

// ----------------------------------------------------------------------------
// DrawShieldImpacts
// Brief bright flash + expanding ripple per shield-blocked projectile.
// ----------------------------------------------------------------------------
void Game::DrawShieldImpacts() const
{
    for (const ShieldImpact& imp : m_shieldImpacts)
    {
        const float t = imp.timer / SHIELD_IMPACT_DURATION; // 0 -> 1

        // Flash: near-white-hot core inside the shield color, ~0.12s
        if (imp.timer < SHIELD_IMPACT_FLASH_TIME)
        {
            const float f = 1.0f - (imp.timer / SHIELD_IMPACT_FLASH_TIME);
            const unsigned char fa = static_cast<unsigned char>(235.0f * f);
            DrawCircleV(imp.position, 8.0f * f + 3.0f,
                        Color{ imp.color.r, imp.color.g, imp.color.b, fa });
            DrawCircleV(imp.position, 3.0f,
                        Color{ 255, 255, 255, static_cast<unsigned char>(200.0f * f) });
        }

        // Ripple: expands smoothly while alpha decays to zero
        const float radius = 6.0f + t * (SHIELD_IMPACT_MAX_RADIUS - 6.0f);
        const unsigned char ra = static_cast<unsigned char>(230.0f * (1.0f - t));
        DrawCircleLinesV(imp.position, radius,
                         Color{ imp.color.r, imp.color.g, imp.color.b, ra });
    }
}

// ----------------------------------------------------------------------------
// DrawAsteroidExplosions
// Plays each queued destruction strip front-to-back at a fixed 0.5s, with a
// gentle alpha fade over the last 20% so the final frames don't pop.
// ----------------------------------------------------------------------------
void Game::DrawAsteroidExplosions() const
{
    const ExplosionAssets& assets = GetExplosionAssets();

    for (const AsteroidExplosion& boom : m_asteroidExplosions)
    {
        const ExplosionStrip& strip = assets.strips[boom.strip];
        if (strip.frameCount <= 0)
        {
            continue;
        }

        // Frames 0-2 are skipped: the strip's opening poses are skipped so
        // the blast reads as an immediate explosion. Per-frame timing is
        // unchanged (EXPLOSION_DURATION / frameCount), so playback speed
        // and total lifetime stay exactly as before.
        if (strip.frameCount <= 3)
        {
            continue;
        }
        const float frameDuration = EXPLOSION_DURATION / strip.frameCount;
        int frame = 3 + static_cast<int>(boom.timer / frameDuration);
        if (frame >= strip.frameCount) frame = strip.frameCount - 1;

        const Rectangle src = { static_cast<float>(frame * strip.frameW), 0.0f,
                                static_cast<float>(strip.frameW),
                                static_cast<float>(strip.frameH) };
        const float w = strip.frameW * boom.scale;
        const float h = strip.frameH * boom.scale;
        const Rectangle dest = { boom.position.x - w * 0.5f,
                                 boom.position.y - h * 0.5f, w, h };

        float fade = 1.0f;
        const float fadeStart = EXPLOSION_DURATION * 0.8f;
        if (boom.timer > fadeStart)
        {
            fade = 1.0f - (boom.timer - fadeStart) / (EXPLOSION_DURATION - fadeStart);
        }
        const Color tint = { 255, 255, 255,
                             static_cast<unsigned char>(255.0f * fade) };
        DrawTexturePro(strip.texture, src, dest, { 0.0f, 0.0f }, 0.0f, tint);
    }
}

// ----------------------------------------------------------------------------
// DrawEnemyExplosions
// Same playback rules as DrawAsteroidExplosions (fixed duration, fade over
// the last 20%). Every hull-matched strip begins at frame index 3 — the
// first three frames (wind-up / intact-hull poses) are skipped so the
// explosion reads as an immediate blast with no frozen pre-roll.
// ----------------------------------------------------------------------------
void Game::DrawEnemyExplosions() const
{
    const EnemyDestructionAssets& assets = GetEnemyDestructionAssets();

    for (const EnemyExplosion& boom : m_enemyExplosions)
    {
        const ExplosionStrip& strip = assets.strips[boom.strip];
        if (strip.frameCount <= 0)
        {
            continue;
        }

        // Per-strip start frame: every strip opens at frame index 3 (or a
        // per-explosion override, e.g. the bomb finale) so the blast reads
        // as immediate. Per-frame timing is unchanged
        // (EXPLOSION_DURATION / frameCount) — playback speed and total
        // lifetime stay exactly as before; the last frame holds until the
        // explosion expires, same convention as the asteroid strips.
        const float frameDuration = EXPLOSION_DURATION / strip.frameCount;
        const int startFrame = (boom.startFrameOverride >= 0)
            ? boom.startFrameOverride : strip.startFrame;
        int frame = startFrame + static_cast<int>(boom.timer / frameDuration);
        if (frame >= strip.frameCount) frame = strip.frameCount - 1;

        const Rectangle src = { static_cast<float>(frame * strip.frameW), 0.0f,
                                static_cast<float>(strip.frameW),
                                static_cast<float>(strip.frameH) };
        const float w = strip.frameW * boom.scale;
        const float h = strip.frameH * boom.scale;
        const Rectangle dest = { boom.position.x - w * 0.5f,
                                 boom.position.y - h * 0.5f, w, h };

        float fade = 1.0f;
        const float fadeStart = EXPLOSION_DURATION * 0.8f;
        if (boom.timer > fadeStart)
        {
            fade = 1.0f - (boom.timer - fadeStart) / (EXPLOSION_DURATION - fadeStart);
        }
        const Color tint = { 255, 255, 255,
                             static_cast<unsigned char>(255.0f * fade) };
        DrawTexturePro(strip.texture, src, dest, { 0.0f, 0.0f }, 0.0f, tint);
    }
}

// ----------------------------------------------------------------------------
// DrawMeteorFlames
// Fiery trail motes behind falling meteors: warm outer glow + bright core,
// alpha fading with life so the trail thins out naturally. Drawn BEFORE
// the asteroid sprites so the flame sits behind the rock.
// ----------------------------------------------------------------------------
void Game::DrawMeteorFlames() const
{
    for (const MeteorFlame& mote : m_meteorFlames)
    {
        const float fade = mote.life / mote.maxLife; // 1 -> 0
        const unsigned char alpha = static_cast<unsigned char>(230.0f * fade);
        DrawCircleV(mote.position, mote.size,
                    Color{ mote.color.r, mote.color.g, mote.color.b, alpha });
        DrawCircleV(mote.position, mote.size * 0.45f,
                    Color{ 255, 235, 180,
                           static_cast<unsigned char>(200.0f * fade) });
    }
}

// ----------------------------------------------------------------------------
// Cosmic energy gathering (black-hole teleport only)
// ----------------------------------------------------------------------------
// While m_cosmicGatherTimer runs, motes are emitted in a ring around the
// ship and steered inward; each mote lives ~0.6-1.0s so the stream tapers
// off as the timer ends. Drawn over the ship so the energy reads as being
// collected INTO the hull while MaterializeAlpha fades it in.
// ----------------------------------------------------------------------------
void Game::UpdateCosmicGather(float dt)
{
    const Vector2& ship = m_player.m_position;

    // Steer existing motes toward the ship, integrate, erase the dead.
    for (auto it = m_cosmicMotes.begin(); it != m_cosmicMotes.end(); )
    {
        CosmicMote& mote = *it;
        mote.life -= dt;
        if (mote.life <= 0.0f)
        {
            it = m_cosmicMotes.erase(it);
            continue;
        }

        const float dx = ship.x - mote.position.x;
        const float dy = ship.y - mote.position.y;
        const float dist = std::sqrt(dx * dx + dy * dy);
        if (dist > 1.0f)
        {
            // Inward pull accelerates the mote; tangential drift survives
            // from the spawn velocity so paths spiral rather than line up.
            const float pull = 560.0f;
            mote.velocity.x += (dx / dist) * pull * dt;
            mote.velocity.y += (dy / dist) * pull * dt;
        }

        // Soft speed cap keeps the gather smooth, not snappy.
        const float sp = std::sqrt(mote.velocity.x * mote.velocity.x +
                                   mote.velocity.y * mote.velocity.y);
        const float maxSp = 480.0f;
        if (sp > maxSp)
        {
            mote.velocity.x *= maxSp / sp;
            mote.velocity.y *= maxSp / sp;
        }

        mote.position.x += mote.velocity.x * dt;
        mote.position.y += mote.velocity.y * dt;
        ++it;
    }

    // Emit a few motes per frame while the gather window is open.
    if (m_cosmicGatherTimer > 0.0f)
    {
        m_cosmicGatherTimer -= dt;
        for (int n = 0; n < 6 &&
             static_cast<int>(m_cosmicMotes.size()) < COSMIC_MOTE_MAX; ++n)
        {
            const float ang = GetRandomValue(0, 360) * (PI / 180.0f);
            const float ca  = std::cos(ang);
            const float sa  = std::sin(ang);
            const float rad = COSMIC_SPAWN_MIN_RADIUS +
                static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
                (COSMIC_SPAWN_MAX_RADIUS - COSMIC_SPAWN_MIN_RADIUS);

            CosmicMote mote;
            mote.position = { ship.x + ca * rad, ship.y + sa * rad };

            // Initial velocity: mostly tangential swirl + slight inward
            // drift — motes circle in rather than sliding straight.
            const float spd = 110.0f +
                static_cast<float>(GetRandomValue(0, 1200)) / 10.0f; // 110-230
            const float swirl = (GetRandomValue(0, 1) == 0) ? 1.0f : -1.0f;
            mote.velocity = {
                -ca * spd * 0.45f - sa * spd * 0.85f * swirl,
                -sa * spd * 0.45f + ca * spd * 0.85f * swirl };

            mote.maxLife = 0.55f +
                static_cast<float>(GetRandomValue(0, 450)) / 1000.0f; // 0.55-1.0
            mote.life = mote.maxLife;
            mote.size = 1.4f +
                static_cast<float>(GetRandomValue(0, 30)) / 10.0f;    // 1.4-4.4

            // Palette: white / cyan / pale blue — cosmic, not fiery.
            const int pick = GetRandomValue(0, 5);
            mote.color = (pick < 2) ? Color{ 255, 255, 255, 255 }    // white (2/6)
                       : (pick < 4) ? Color{ 110, 225, 255, 255 }    // cyan (2/6)
                                   : Color{ 165, 205, 255, 255 };   // pale blue (2/6)

            m_cosmicMotes.push_back(mote);
        }
    }
}

void Game::DrawCosmicGather() const
{
    for (const CosmicMote& mote : m_cosmicMotes)
    {
        const float frac = mote.life / mote.maxLife; // 1 -> 0
        const unsigned char a = static_cast<unsigned char>(
            235.0f * frac * frac); // quadratic fade — soft pop-out
        // Faint wide halo + bright core = cheap bloom, no shaders.
        DrawCircleV(mote.position, mote.size * 2.8f,
                    Fade(mote.color, a / 255.0f * 0.22f));
        DrawCircleV(mote.position, mote.size,
                    Fade(mote.color, a / 255.0f));
    }
}

// ----------------------------------------------------------------------------
// DrawBlackHoleFlash
// Full-screen pale-cyan flash for exactly BLACK_HOLE_FLASH_DURATION (1.0s),
// armed the instant the ship touches the black hole. Bright at contact,
// fades smoothly to transparent; drawn last so it covers world + HUD.
// ----------------------------------------------------------------------------
void Game::DrawBlackHoleFlash() const
{
    if (m_blackHoleFlashTimer <= 0.0f)
    {
        return;
    }
    const float t = m_blackHoleFlashTimer / BLACK_HOLE_FLASH_DURATION; // 1 -> 0
    // Ease-out: most of the brightness leaves early, tail is gentle.
    const float eased = t * t;
    const unsigned char a = static_cast<unsigned char>(225.0f * eased);
    DrawRectangle(0, 0, m_screenWidth, m_screenHeight,
                  Color{ 190, 230, 255, a });
}

// ----------------------------------------------------------------------------
// Player-hit spark FX (Final Round boss feedback)
// ----------------------------------------------------------------------------
// Tiny one-shot strips from the Free Pixel Hit pack: spark-white-48 ships
// as 12 individual 48x48 frames (not a strip), so each is loaded once
// process-wide into a small static table — same ownership convention as
// the explosion/impact assets above.
namespace
{
    constexpr int   SPARK_FRAME_COUNT = 12;
    constexpr float SPARK_DURATION    = 0.45f; // seconds per spark
    constexpr float SPARK_FPS         = 26.0f; // strip frames per second
    constexpr float SPARK_DRAW_SIZE   = 58.0f; // world px, longest side

    struct SparkAssets
    {
        Texture2D frames[SPARK_FRAME_COUNT];
        int       count;

        SparkAssets()
        {
            count = 0;
            for (int i = 0; i < SPARK_FRAME_COUNT; ++i)
            {
                char rel[320];
                std::snprintf(rel, sizeof(rel),
                    "assets/free-pixel-hits/free-pixel-hits/spark/frames/"
                    "spark-white-48/spark-white-48_%02d.png", i + 1);
                frames[i] = LoadFxTexture(rel);
                if (frames[i].id == 0)
                {
                    break;
                }
                ++count;
            }
        }
        ~SparkAssets()
        {
            for (int i = 0; i < count; ++i)
            {
                UnloadTexture(frames[i]);
            }
        }
    };

    const SparkAssets& GetSparkAssets()
    {
        static SparkAssets assets;
        return assets;
    }
}

// ----------------------------------------------------------------------------
// SpawnHitSpark — queue one spark burst at a world position.
// ----------------------------------------------------------------------------
void Game::SpawnHitSpark(Vector2 pos)
{
    m_hitSparks.push_back({ pos, 0.0f });
}

// ----------------------------------------------------------------------------
// UpdateHitSparks — age sparks and drop finished ones.
// ----------------------------------------------------------------------------
void Game::UpdateHitSparks(float dt)
{
    for (auto it = m_hitSparks.begin(); it != m_hitSparks.end(); )
    {
        it->timer += dt;
        if (it->timer >= SPARK_DURATION)
        {
            it = m_hitSparks.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

// ----------------------------------------------------------------------------
// DrawHitSparks — world-space strip playback, centered on the contact
// point, fading over the last third of its life.
// ----------------------------------------------------------------------------
void Game::DrawHitSparks() const
{
    const SparkAssets& assets = GetSparkAssets();
    if (assets.count <= 0)
    {
        return;
    }

    for (const HitSpark& spark : m_hitSparks)
    {
        const int frame = std::min(
            static_cast<int>(spark.timer * SPARK_FPS), assets.count - 1);
        const Texture2D& tex = assets.frames[frame];

        // Slight pop-in scale so the burst reads as an impact, not a stamp.
        const float grow = 0.6f + 0.4f *
            std::min(spark.timer / 0.08f, 1.0f);
        const float size = SPARK_DRAW_SIZE * grow;
        const Rectangle dst{ spark.position.x - size * 0.5f,
                             spark.position.y - size * 0.5f, size, size };
        const Rectangle src{ 0.0f, 0.0f,
                             static_cast<float>(tex.width),
                             static_cast<float>(tex.height) };

        float fade = 1.0f;
        const float fadeStart = SPARK_DURATION * 0.66f;
        if (spark.timer > fadeStart)
        {
            fade = 1.0f - (spark.timer - fadeStart) /
                          (SPARK_DURATION - fadeStart);
        }
        DrawTexturePro(tex, src, dst, { 0.0f, 0.0f }, 0.0f,
                       Color{ 255, 255, 255,
                              static_cast<unsigned char>(255.0f * fade) });
    }
}
