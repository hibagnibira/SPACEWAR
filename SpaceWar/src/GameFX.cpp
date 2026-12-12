// ============================================================================
// File: GameFX.cpp
// Description: Visual-effects methods of the Game class — healing-stone
//              collection FX, shield impact FX, heal glow, aiming reticle.
//              Split from Game.cpp; all state remains private in Game.h.
// ============================================================================

#include "Game.h"
#include "GameSettings.h"
#include "UiKit.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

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
            if (explosionSound.frameCount > 0) SetSfxVolume(explosionSound, 0.65f);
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
            // Each strip's start frame was verified against its spritesheet:
            // leading frames still show the intact hull, so playback begins
            // at the first frame where the explosion itself appears.
            //   F1 Fighter 3, F1 Frigate 4, F1 Torpedo 4,
            //   Nairan Torpedo 3, Nairan Frigate 4, Nairan Fighter 3,
            //   Nautolan Frigate 4, Nautolan Bomber 2,
            //   Nautolan Battlecruiser 6, Nautolan Dreadnought 6.
            constexpr int START_FRAMES[] = { 3, 4, 4, 3, 4, 3, 4, 2, 6, 6 };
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
            if (shoot.frameCount > 0) SetSfxVolume(shoot, 0.55f);

            stoneTouch = LoadFxSound("assets/Sound effects/enemies/stone touching.flac");
            if (stoneTouch.frameCount > 0) SetSfxVolume(stoneTouch, 0.5f);

            alarm = LoadFxSound("assets/Sound effects/player/alarm.wav");
            if (alarm.frameCount > 0) SetSfxVolume(alarm, 0.60f);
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
    // 3-Life heart-loss feedback: the provided "Basic hearts" strip — seven
    // individual PNG frames (the heart dissolves across them, frame 6 is
    // empty) plus the one-shot life-lost sound. Loaded once for the process
    // lifetime, same convention as the other FX asset singletons.
    // ----------------------------------------------------------------------------
    struct LifeLostAssets
    {
        Texture2D hearts[7];
        Sound     sound;

        LifeLostAssets()
        {
            constexpr const char* FILES[] =
            {
                "sprite_0.png", "sprite_1.png", "sprite_2.png",
                "sprite_3.png", "sprite_4.png", "sprite_5.png",
                "sprite_6.png"
            };
            for (int i = 0; i < 7; ++i)
            {
                const std::string rel =
                    std::string("assets/Basic hearts/Red/Single Sprites/") +
                    FILES[i];
                hearts[i] = LoadFxTexture(rel.c_str());
            }
            sound = LoadFxSound("assets/Basic hearts/life lost.wav");
            if (sound.frameCount > 0) SetSfxVolume(sound, 0.90f);
        }
        ~LifeLostAssets()
        {
            for (int i = 0; i < 7; ++i)
            {
                if (hearts[i].id != 0) UnloadTexture(hearts[i]);
            }
            if (sound.frameCount > 0) UnloadSound(sound);
        }
    };

    const LifeLostAssets& GetLifeLostAssets()
    {
        static LifeLostAssets assets;
        return assets;
    }

    // Loads one of the supplied full-menus PNGs and removes its flat
    // design-canvas background at load time: the mockups ship fully
    // opaque on two flat greys ((176,179,180) and (212,212,212)), so
    // pixels matching either canvas colour are keyed to alpha 0 before
    // upload. The actual supplied file is the source — no substitute.
    Texture2D LoadKeyedUiTexture(const char* relPath)
    {
        std::string path = relPath;
        if (!FileExists(path.c_str()))
        {
            path = std::string("../../") + relPath;
        }
        Image img = LoadImage(path.c_str());
        if (img.data == nullptr)
        {
            return Texture2D{};
        }
        // Key ONLY the canvas pixels connected to the image border:
        // the button sprites legitimately contain the same grey tones
        // inside their frames, so a global colour key would punch
        // holes through them. Flood fill from the edges instead.
        const int W = img.width;
        const int H = img.height;
        unsigned char* px = static_cast<unsigned char*>(img.data);
        auto isCanvas = [&](int x, int y) -> bool
        {
            const unsigned char* p = px + ((size_t)y * W + x) * 4;
            const int r = p[0], g = p[1], b = p[2];
            return (std::abs(r - 176) <= 12 && std::abs(g - 179) <= 12 &&
                    std::abs(b - 180) <= 12) ||
                   (std::abs(r - 212) <= 8 && std::abs(g - 212) <= 8 &&
                    std::abs(b - 212) <= 8);
        };
        std::vector<unsigned char> open(static_cast<size_t>(W) * H, 0);
        std::vector<int> stack;
        auto seed = [&](int x, int y)
        {
            const size_t idx = static_cast<size_t>(y) * W + x;
            if (!open[idx] && isCanvas(x, y))
            {
                open[idx] = 1;
                stack.push_back(static_cast<int>(idx));
            }
        };
        for (int x = 0; x < W; ++x) { seed(x, 0); seed(x, H - 1); }
        for (int y = 0; y < H; ++y) { seed(0, y); seed(W - 1, y); }
        while (!stack.empty())
        {
            const int idx = stack.back();
            stack.pop_back();
            const int x = idx % W;
            const int y = idx / W;
            if (x > 0)     seed(x - 1, y);
            if (x < W - 1) seed(x + 1, y);
            if (y > 0)     seed(x, y - 1);
            if (y < H - 1) seed(x, y + 1);
        }
        for (size_t i = 0; i < open.size(); ++i)
        {
            if (open[i]) px[i * 4 + 3] = 0;
        }
        Texture2D tex = LoadTextureFromImage(img);
        UnloadImage(img);
        if (tex.id != 0) SetTextureFilter(tex, TEXTURE_FILTER_POINT);
        return tex;
    }

    // ----------------------------------------------------------------------------
    // Replacement HUD art from the "full menus" package: the weapon-state
    // spritesheet, the three pause-button state variants and the SPACEWAR
    // logo — the actual supplied PNGs, canvas-keyed on load.
    // ----------------------------------------------------------------------------
    struct HudMenuArtAssets
    {
        Texture2D weapSheet;  // new weap sheet.png (1342x222)
        Texture2D pauseBtn;   // pause botton new.png (567x145)
        Texture2D logo;       // ui logo new.png (333x107)

        HudMenuArtAssets()
        {
            constexpr const char* DIR =
                "assets/ui/main menu/full menus/full menus/";
            weapSheet = LoadKeyedUiTexture((std::string(DIR) +
                "new weap sheet.png").c_str());
            pauseBtn  = LoadKeyedUiTexture((std::string(DIR) +
                "pause botton new.png").c_str());
            logo      = LoadKeyedUiTexture((std::string(DIR) +
                "ui logo new.png").c_str());
        }
        ~HudMenuArtAssets()
        {
            if (weapSheet.id != 0) UnloadTexture(weapSheet);
            if (pauseBtn.id != 0)  UnloadTexture(pauseBtn);
            if (logo.id != 0)      UnloadTexture(logo);
        }
    };

    const HudMenuArtAssets& GetHudMenuArt()
    {
        static HudMenuArtAssets assets;
        return assets;
    }

    // ----------------------------------------------------------------------------
    // Wave-transition title banners from "full waves transition.png"
    // (1152x864, real alpha — no canvas keying needed). Six sprites in
    // sheet order, regions measured from the sheet's alpha components:
    // WAVE 1..5 across the two rows, then the taller FINAL BATTLE banner.
    // ----------------------------------------------------------------------------
    struct WaveTransitionAssets
    {
        Texture2D sheet;  // full waves transition.png

        WaveTransitionAssets()
        {
            const char* path = "assets/waves/full waves transition.png";
            if (!FileExists(path))
            {
                path = "../../assets/waves/full waves transition.png";
            }
            sheet = LoadTexture(path);
            if (sheet.id != 0)
            {
                SetTextureFilter(sheet, TEXTURE_FILTER_BILINEAR);
            }
        }
        ~WaveTransitionAssets()
        {
            if (sheet.id != 0) UnloadTexture(sheet);
        }
    };

    const WaveTransitionAssets& GetWaveTransitionAssets()
    {
        static WaveTransitionAssets assets;
        return assets;
    }

    constexpr Rectangle WAVE_TITLE_SRC[6] = {
        {  48.0f, 252.0f, 320.0f, 119.0f }, // WAVE 1
        { 413.0f, 253.0f, 327.0f, 118.0f }, // WAVE 2
        { 781.0f, 252.0f, 327.0f, 119.0f }, // WAVE 3
        {  42.0f, 488.0f, 329.0f, 121.0f }, // WAVE 4
        { 411.0f, 490.0f, 329.0f, 118.0f }, // WAVE 5
        { 795.0f, 454.0f, 315.0f, 191.0f }  // FINAL BATTLE (two-line banner)
    };

    // Sprite regions inside the weapon sheet cutout. Each weapon group
    // holds three state sprites left-to-right: large = active/selected
    // (brightest), mid = unlocked, small/dark = locked — same state
    // semantics as the retired "weapens icons.png" rows.
    constexpr Rectangle WEAP_SPRITE[4][3] = {
        // weapon 0 (AutoCannon)
        { { 22.0f, 49.0f, 110.0f, 111.0f },
          { 136.0f, 60.0f, 91.0f, 95.0f },
          { 239.0f, 60.0f, 91.0f, 95.0f } },
        // weapon 1 (BigSpaceGun)
        { { 351.0f, 49.0f, 111.0f, 111.0f },
          { 465.0f, 60.0f, 92.0f, 95.0f },
          { 568.0f, 60.0f, 90.0f, 95.0f } },
        // weapon 2 (Rocket)
        { { 679.0f, 50.0f, 108.0f, 110.0f },
          { 793.0f, 60.0f, 92.0f, 95.0f },
          { 896.0f, 60.0f, 90.0f, 95.0f } },
        // weapon 3 (Zapper)
        { { 1009.0f, 49.0f, 108.0f, 111.0f },
          { 1122.0f, 60.0f, 92.0f, 95.0f },
          { 1224.0f, 60.0f, 91.0f, 95.0f } }
    };

    // Pause-button state variants inside the cutout (left-to-right:
    // normal / hover / pressed).
    constexpr Rectangle PAUSE_BTN_SPRITE[3] = {
        { 26.0f, 53.0f, 66.0f, 80.0f },
        { 97.0f, 53.0f, 79.0f, 80.0f },
        { 180.0f, 53.0f, 62.0f, 80.0f }
    };

    // SPACEWAR logo artwork region (content rows ~24-78 of the 333x107
    // cutout; row 0 holds stray specks outside this rect).
    constexpr Rectangle LOGO_SPRITE = { 18.0f, 23.0f, 297.0f, 57.0f };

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
            if (entranceA.frameCount > 0) SetSfxVolume(entranceA, 0.70f);
            entranceB = LoadFxSound("assets/Sound effects/player/explosion 2.wav");
            if (entranceB.frameCount > 0) SetSfxVolume(entranceB, 0.50f);

            whoosh = LoadFxSound("assets/Sound effects/enemies/bomb throw.wav");
            if (whoosh.frameCount > 0) SetSfxVolume(whoosh, 0.30f);

            constexpr const char* BOMB_SND =
                "assets/Light Bomb/Light Bomb/Sound/";
            pulseEnergy  = LoadFxSound((std::string(BOMB_SND) + "magic_spell.wav").c_str());
            if (pulseEnergy.frameCount > 0) SetSfxVolume(pulseEnergy, 0.55f);
            pulseFire    = LoadFxSound((std::string(BOMB_SND) + "magic_chorus.wav").c_str());
            if (pulseFire.frameCount > 0) SetSfxVolume(pulseFire, 0.45f);
            ringSparkle  = LoadFxSound((std::string(BOMB_SND) + "fairy_sound.wav").c_str());
            if (ringSparkle.frameCount > 0) SetSfxVolume(ringSparkle, 0.40f);
            magicShimmer = LoadFxSound((std::string(BOMB_SND) + "magic_shimmer.wav").c_str());
            if (magicShimmer.frameCount > 0) SetSfxVolume(magicShimmer, 0.45f);
            deathC       = LoadFxSound((std::string(BOMB_SND) + "supernatural_explosion.wav").c_str());
            if (deathC.frameCount > 0) SetSfxVolume(deathC, 0.75f);

            shieldOn     = LoadFxSound("assets/Sound effects/player/Healing Shields activation.mp3");
            if (shieldOn.frameCount > 0) SetSfxVolume(shieldOn, 0.65f);
            shieldOnLow  = LoadFxSound("assets/Sound effects/player/health_charge.wav");
            if (shieldOnLow.frameCount > 0) SetSfxVolume(shieldOnLow, 0.40f);
            shieldOff    = LoadFxSound("assets/Sound effects/player/sheilds ending.wav");
            if (shieldOff.frameCount > 0) SetSfxVolume(shieldOff, 0.75f);
            hit          = LoadFxSound("assets/Sound effects/player/player damage.wav");
            if (hit.frameCount > 0) SetSfxVolume(hit, 0.55f);
            hitLow       = LoadFxSound("assets/Sound effects/player/explosion 1.wav");
            if (hitLow.frameCount > 0) SetSfxVolume(hitLow, 0.30f);
            deathA       = LoadFxSound("assets/Sound effects/player/explosion 1.wav");
            if (deathA.frameCount > 0) SetSfxVolume(deathA, 0.85f);
            deathB       = LoadFxSound("assets/Sound effects/player/explosion 2.wav");
            if (deathB.frameCount > 0) SetSfxVolume(deathB, 0.85f);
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
            PlaySfx(sfx);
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
        PlaySfx(assets.explosionSound);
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
    PlaySfx(audio.shoot);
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
        PlaySfx(audio.stoneTouch);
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
        PlaySfx(audio.alarm);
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
// the last 20%). Each strip opens at its verified explosion-onset frame
// (strip.startFrame) so intact-hull poses never play; the bomb finale
// keeps its per-explosion override.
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

        // Per-strip start frame: each strip opens at its verified
        // explosion-onset frame (or a per-explosion override, e.g. the
        // bomb finale). Per-frame timing is unchanged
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
void Game::DrawScreenFlash(float timer, float duration, Color color) const
{
    if (timer <= 0.0f || duration <= 0.0f)
    {
        return;
    }
    const float t = timer / duration; // 1 -> 0
    // Ease-out: most of the brightness leaves early, tail is gentle.
    const float eased = t * t;
    const unsigned char a = static_cast<unsigned char>(color.a * eased);
    DrawRectangle(0, 0, m_screenWidth, m_screenHeight,
                  Color{ color.r, color.g, color.b, a });
}

void Game::DrawBlackHoleFlash() const
{
    DrawScreenFlash(m_blackHoleFlashTimer, BLACK_HOLE_FLASH_DURATION,
                    Color{ 190, 230, 255, 225 });
}

// ----------------------------------------------------------------------------
// DrawGalaxyFlash
// Full-screen WHITE flash for GALAXY_FLASH_DURATION (1.0s), armed the
// instant the ship collects the Teleport Galaxy. Same ease-out envelope
// as the black-hole flash; drawn last so it covers world + HUD.
// ----------------------------------------------------------------------------
void Game::DrawGalaxyFlash() const
{
    DrawScreenFlash(m_galaxyFlashTimer, GALAXY_FLASH_DURATION,
                    Color{ 255, 255, 255, 235 });
}

// ----------------------------------------------------------------------------
// PlayLifeLostSound — one-shot life-lost.wav, fired exactly once per life
// lost on the death edge (Game::Update). Independent of the heart
// animation so the third loss still plays it after the hearts are gone.
// ----------------------------------------------------------------------------
void Game::PlayLifeLostSound()
{
    const Sound& sfx = GetLifeLostAssets().sound;
    if (sfx.frameCount > 0)
    {
        PlaySfx(sfx);
    }
}

// ----------------------------------------------------------------------------
// DrawLifeHearts — exactly 3 heart slots, top-left HUD
// Each provided sprite frame contains ALL THREE hearts side by
// side (cells at x 10/290/570, y 50-259 of the 800x320 frame), and the
// strip depletes them right-to-left — matching the life-loss order. A
// slot therefore draws only ITS cell: remaining lives show the intact
// cell of frame 0; the just-lost slot plays its own 3-frame slice once
// (intact -> shrinking -> empty) then disappears. Drawn untinted to
// preserve the asset's original colours.
// ----------------------------------------------------------------------------
void Game::DrawLifeHearts() const
{
    if (m_lives <= 0)
    {
        return; // zero lives: every heart is depleted (Game Over)
    }

    const LifeLostAssets& assets = GetLifeLostAssets();

    // HUD slot -> strip cell (left/middle/right) and that heart's first
    // animation frame. The strip removes hearts right-to-left, so the
    // rightmost slot starts at frame 0, middle at 2, left at 4.
    constexpr float CELL_X[STARTING_LIVES] = { 10.0f, 290.0f, 570.0f };
    constexpr int   SLOT_FIRST_FRAME[STARTING_LIVES] = { 4, 2, 0 };
    constexpr Rectangle CELL_SRC = { 0.0f, 50.0f, 220.0f, 210.0f };

    constexpr float HEART_H = 30.0f;
    constexpr float HEART_W = HEART_H * (220.0f / 210.0f); // ~31px, aspect kept
    constexpr float HEART_GAP = 10.0f;
    // Heart row centred inside the 150x56 plate at (20,44).
    constexpr float HEART_Y = 56.0f;
    const float totalW = STARTING_LIVES * HEART_W +
                         (STARTING_LIVES - 1) * HEART_GAP;
    const float startX = 20.0f + (150.0f - totalW) * 0.5f;
    const float y = HEART_Y;

    const float animDuration =
        static_cast<float>(LIFE_ANIM_SLOT_FRAMES) / LIFE_ANIM_FPS;

    for (int i = 0; i < STARTING_LIVES; ++i)
    {
        int frame = -1; // -1 = nothing to draw in this slot
        if (i < m_lives)
        {
            frame = 0; // remaining lives: static intact heart cell
        }
        else if (i == m_lifeAnimIndex && m_lifeAnimTimer < animDuration)
        {
            const int local = static_cast<int>(
                m_lifeAnimTimer * LIFE_ANIM_FPS);
            frame = SLOT_FIRST_FRAME[i] +
                    (local < LIFE_ANIM_SLOT_FRAMES
                         ? local : LIFE_ANIM_SLOT_FRAMES - 1);
        }
        if (frame < 0 || frame >= LIFE_ANIM_FRAMES ||
            assets.hearts[frame].id == 0)
        {
            continue;
        }

        const Rectangle src{ CELL_SRC.x + CELL_X[i], CELL_SRC.y,
                             CELL_SRC.width, CELL_SRC.height };
        const Rectangle dest{ startX + i * (HEART_W + HEART_GAP), y,
                              HEART_W, HEART_H };
        DrawTexturePro(assets.hearts[frame], src, dest,
                       Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
    }
}

// ----------------------------------------------------------------------------
// DrawHudLogo — SPACEWAR logo artwork at the top-left, directly above the
// hearts. Uses the full-menus logo cutout; aspect ratio is preserved
// (never stretched). Falls back to the kit pixel-font wordmark when the
// artwork is unavailable.
// ----------------------------------------------------------------------------
void Game::DrawHudLogo() const
{
    const HudMenuArtAssets& art = GetHudMenuArt();
    if (art.logo.id != 0)
    {
        constexpr float LOGO_H = 32.0f;
        const float w = LOGO_H * (LOGO_SPRITE.width / LOGO_SPRITE.height);
        DrawTexturePro(art.logo, LOGO_SPRITE,
            Rectangle{ 20.0f, 16.0f, w, LOGO_H },
            Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
        return;
    }
    constexpr Color HUD_YELLOW = { 255, 215, 80, 255 };
    DrawPixelText("SPACEWAR", 20, 20, 2, HUD_YELLOW);
}

// ----------------------------------------------------------------------------
// DrawWaveIntro — centered wave/final-battle banner over the frozen scene.
// "full waves transition.png" supplies the six title sprites (labels baked
// into the art); each draws inside a darkened full-screen overlay so it
// reads over any background, aspect preserved inside a fixed screen-space
// box — state changes never move or resize it. Falls back to the kit
// pixel-font text when the sheet is unavailable.
// ----------------------------------------------------------------------------
void Game::DrawWaveIntro() const
{
    const bool waveBanner =
        (m_wave1Stage == WaveStage::Announcement && m_waveAnnouncementTimer > 0.0f) ||
        m_wave2Stage == Wave2Stage::Prep ||
        m_wave3Stage == Wave3Stage::Prep ||
        m_wave4Stage == Wave4Stage::Prep ||
        m_wave5Stage == Wave5Stage::Prep;
    const bool finalBanner =
        m_finalRoundStage == FinalRoundStage::Intro &&
        m_finalBattleBannerTimer > 0.0f;
    if (!waveBanner && !finalBanner)
    {
        return;
    }

    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());

    // Fade envelope: eases 0->1 over the first FADE seconds of the
    // transition window, holds, then eases 1->0 over the last FADE
    // seconds — the sprite and overlay dissolve before the wave/boss
    // begins. The countdown clocks are the same ones the stage machines
    // run (announcement timer, shared prep hold, final banner timer);
    // m_waveIntroWindow records each window's armed length so the
    // shortened TRY AGAIN return fades correctly too.
    const float total = m_waveIntroWindow > 0.0f ? m_waveIntroWindow : 3.0f;
    constexpr float FADE  = 0.4f;
    float remain = m_respawnPrepTimer; // Wave2-5 Prep countdown
    if (finalBanner)
    {
        remain = m_finalBattleBannerTimer;
    }
    else if (m_wave1Stage == WaveStage::Announcement &&
             m_waveAnnouncementTimer > 0.0f)
    {
        remain = m_waveAnnouncementTimer;
    }
    const float elapsed = total - remain;
    float env = 1.0f;
    if (elapsed < FADE)      env = elapsed / FADE;
    else if (remain < FADE)  env = remain / FADE;
    env = env < 0.0f ? 0.0f : (env > 1.0f ? 1.0f : env);
    env = env * env * (3.0f - 2.0f * env); // smoothstep
    if (env <= 0.001f) return;

    // Darken the frozen gameplay behind the banner.
    DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                  Color{ 0, 4, 12,
                         static_cast<unsigned char>(150.0f * env) });

    const WaveTransitionAssets& art = GetWaveTransitionAssets();
    const int spriteIndex = finalBanner ? 5
        : std::clamp(m_waveNumber - 1, 0, 4);
    const Rectangle src = WAVE_TITLE_SRC[spriteIndex];

    // Fit the sprite inside a fixed centred box, aspect preserved.
    constexpr float MAX_W = 0.26f;  // fraction of screen width
    constexpr float MAX_H = 0.10f;  // fraction of screen height
    const float boxW = sw * MAX_W;
    const float boxH = sh * MAX_H;
    const float sa = src.width / src.height;
    float dw = boxW, dh = boxW / sa;
    if (dh > boxH)
    {
        dh = boxH;
        dw = boxH * sa;
    }
    const Rectangle dest = { (sw - dw) * 0.5f, (sh - dh) * 0.5f, dw, dh };

    if (art.sheet.id != 0)
    {
        DrawTexturePro(art.sheet, src, dest,
                       Vector2{ 0.0f, 0.0f }, 0.0f, Fade(WHITE, env));
        return;
    }

    // Fallback: same centred position, kit pixel font.
    const char* waveText = finalBanner
        ? "FINAL BATTLE" : TextFormat("WAVE %d", m_waveNumber);
    constexpr int waveFontSize = 52;
    const int waveWidth = MeasureText(waveText, waveFontSize);
    DrawText(waveText, static_cast<int>((sw - waveWidth) * 0.5f),
             static_cast<int>(sh * 0.5f - waveFontSize * 0.5f),
             waveFontSize, Fade(RAYWHITE, env));
}

namespace
{
// Word-wrap pixel-font text to a pixel width for the storyline dialogue.
// Tokens are re-joined with explicit spaces so words are never
// concatenated; sentences contain no word wider than the wrap width, so
// no hard-split fallback is needed here.
std::vector<std::string> WrapStoryLines(const std::string& text, int maxWidth,
                                        int scale)
{
    std::vector<std::string> lines;
    std::string line;
    size_t pos = 0;
    while (pos < text.size())
    {
        const size_t sp = text.find(' ', pos);
        const std::string word = text.substr(
            pos, sp == std::string::npos ? std::string::npos : sp - pos);
        pos = (sp == std::string::npos) ? text.size() : sp + 1;
        if (word.empty()) continue;

        const std::string trial =
            line.empty() ? word : line + " " + word;
        if (!line.empty() &&
            PixelTextWidth(trial.c_str(), scale) > maxWidth)
        {
            lines.push_back(line);
            line = word;
        }
        else
        {
            line = trial;
        }
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}
} // namespace

// ----------------------------------------------------------------------------
// DrawStoryline — Commander transmission intro (fresh runs only). The
// asset is a dialogue panel floating over the living game backdrop:
// ~65% of screen width, aspect preserved, horizontally centred and
// bottom-anchored. COMMANDER is drawn into the panel's top nameplate
// strip, the current sentence types out inside the ruled dialogue
// area, and a subtle CONTINUE hint appears once the line is complete.
// Lifetime and click handling live in Game::UpdateStoryline.
// ----------------------------------------------------------------------------
void Game::DrawStoryline() const
{
    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());

    const float sa = static_cast<float>(m_storyline.width) /
                     static_cast<float>(m_storyline.height);
    const float dw = sw * 0.65f;           // substantial lower panel
    const float dh = dw / sa;              // aspect preserved, never stretched
    const float dx = (sw - dw) * 0.5f;     // horizontally centred
    const float dy = sh - dh - sh * 0.02f; // bottom-anchored, ~2% margin
    const Rectangle dest = { dx, dy, dw, dh };
    const Rectangle src = { 0.0f, 0.0f,
                            static_cast<float>(m_storyline.width),
                            static_cast<float>(m_storyline.height) };
    DrawTexturePro(m_storyline, src, dest,
                   Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);

    // Asset-space -> screen-space mapping for the text zones. The
    // artwork's dark interior runs roughly x[40,1480] y[95,548]; the
    // nameplate strip sits above the first rule (~y150) and the ruled
    // bands below it are the dialogue area.
    const float k = dw / static_cast<float>(m_storyline.width);
    const auto ax = [&](float v) { return dx + v * k; };
    const auto ay = [&](float v) { return dy + v * k; };

    // --- Speaker nameplate ---
    constexpr int NAME_SCALE = 3;
    DrawPixelText("COMMANDER",
                  static_cast<int>(ax(92.0f)),
                  static_cast<int>(ay(112.0f)),
                  NAME_SCALE, Color{ 255, 205, 90, 255 });

    // --- Typewriter dialogue ---
    const int lineIndex =
        std::clamp(m_storylineLine, 0, STORYLINE_LINE_COUNT - 1);
    const std::string full = STORYLINE_LINES[lineIndex];
    const int shown = std::clamp(
        static_cast<int>(m_storylineReveal), 0,
        static_cast<int>(full.size()));
    const std::string visible = full.substr(0, static_cast<size_t>(shown));
    const bool lineComplete = shown >= static_cast<int>(full.size());

    constexpr int TEXT_SCALE = 3;
    constexpr int TEXT_LEADING = 38;   // screen px between wrapped lines
    const int textX = static_cast<int>(ax(95.0f));
    const int wrapW = static_cast<int>(ax(1425.0f)) - textX;
    const std::vector<std::string> lines =
        WrapStoryLines(visible, wrapW, TEXT_SCALE);

    // Vertically centre the wrapped block inside the ruled dialogue
    // area (asset y ~165..530).
    const float areaTop = ay(168.0f);
    const float areaBottom = ay(528.0f);
    const float blockH =
        lines.empty() ? 0.0f
                      : static_cast<float>(lines.size() - 1) * TEXT_LEADING +
                        30.0f;
    float textY = areaTop + (areaBottom - areaTop - blockH) * 0.5f;
    for (const std::string& ln : lines)
    {
        DrawPixelText(ln.c_str(), textX, static_cast<int>(textY),
                      TEXT_SCALE, Color{ 228, 224, 240, 255 });
        textY += TEXT_LEADING;
    }

    // --- CONTINUE hint: only once the sentence is fully revealed ---
    if (lineComplete)
    {
        constexpr int HINT_SCALE = 2;
        const char* hint = "CONTINUE";
        const int hintW = PixelTextWidth(hint, HINT_SCALE);
        // Gentle pulse so it reads as a prompt, not a label.
        const float pulse = static_cast<float>(
            150.0 + 70.0 * std::sin(GetTime() * 4.0));
        DrawPixelText(hint,
                      static_cast<int>(ax(1400.0f)) - hintW,
                      static_cast<int>(ay(505.0f)),
                      HINT_SCALE,
                      Color{ 140, 220, 255,
                             static_cast<unsigned char>(pulse) });
    }

    // --- SKIP button: top-right corner, outside the dialogue panel ---
    // Kit nine-slice plate + pixel label; hover brightens to gold so the
    // affordance is obvious without distracting from the transmission.
    const Rectangle skip = StorySkipRect();
    const bool skipHover =
        CheckCollisionPointRec(GetMousePosition(), skip);
    DrawUiPanel(skip.x, skip.y, skip.width, skip.height);
    constexpr int SKIP_SCALE = 2;
    const char* skipText = "SKIP";
    const int skipTextW = PixelTextWidth(skipText, SKIP_SCALE);
    // Glyph cell is 7px*scale tall, drawn yoff*scale below the pen —
    // pen sits ~11px above the button's visual centre at scale 2.
    DrawPixelText(skipText,
                  static_cast<int>(skip.x + (skip.width - skipTextW) * 0.5f),
                  static_cast<int>(skip.y + skip.height * 0.5f - 11.0f),
                  SKIP_SCALE,
                  skipHover ? Color{ 255, 224, 140, 255 }
                            : Color{ 165, 190, 225, 255 });
}

// ----------------------------------------------------------------------------
// DrawPauseIcon — clickable pause button, extreme top-right corner.
// Full-menus button sprite with baked normal/hover/pressed variants.
// The click itself is handled in Game::Update.
// ----------------------------------------------------------------------------
void Game::DrawPauseIcon() const
{
    const int size = PAUSE_ICON_SIZE;
    const int x = GetScreenWidth() - PAUSE_ICON_MARGIN - size;
    const int y = PAUSE_ICON_MARGIN;

    // Press feedback: Game::Update stamps m_menuPressTime on every icon
    // click. The whole button dips ~2px, easing back over
    // PRESS_SECONDS. Purely visual: the hit-test rect below stays
    // fixed, so clicks during the animation still land correctly.
    constexpr double PRESS_SECONDS = 0.16;
    const double sincePress = GetTime() - m_menuPressTime;
    const bool pressed =
        sincePress >= 0.0 && sincePress < PRESS_SECONDS;
    const float pressK = pressed
        ? static_cast<float>(1.0 - sincePress / PRESS_SECONDS) : 0.0f;
    const int pressDrop = static_cast<int>(pressK * 2.0f);
    const int sy = y + pressDrop;

    // Availability dim: where CanOpenPauseMenu() is false (cinematics,
    // wave intros/prep, warp, Game Over, post-Victory freeze) the icon
    // renders faded and inert — Game::Update ignores its clicks there.
    const bool available = CanOpenPauseMenu();
    const Color faceTint = available ? WHITE
        : Color{ 255, 255, 255, 110 };

    const bool hover = available && CheckCollisionPointRec(
        GetMousePosition(),
        Rectangle{ static_cast<float>(x), static_cast<float>(sy),
                   static_cast<float>(size), static_cast<float>(size) });

    // Button face: the full-menus pause button carries its own state
    // variants (normal / hover / pressed) and a baked pause glyph.
    // Aspect is preserved inside the same 28px hit area; if the
    // artwork is unavailable nothing is drawn (clicks still work).
    const HudMenuArtAssets& art = GetHudMenuArt();
    if (art.pauseBtn.id == 0) return;

    const int variant = pressed ? 2 : (hover ? 1 : 0);
    const Rectangle src = PAUSE_BTN_SPRITE[variant];
    const float dw = size * (src.width / src.height);
    DrawTexturePro(art.pauseBtn, src,
        Rectangle{ x + (size - dw) * 0.5f, static_cast<float>(sy),
                   dw, static_cast<float>(size) },
        Vector2{ 0.0f, 0.0f }, 0.0f, faceTint);
}


// ----------------------------------------------------------------------------
// DrawEnergyWaveHud — segmented charge indicator, bottom-left corner.
// Exactly 10 socket segments, one per Energy Stone charge; a segment
// fills mint while charging and turns gold at full charge (READY).
// Drawn only while the Wave-4 EnergyWave session unlock is held —
// nothing is rendered before that, so no empty space is reserved.
// Charge count is the real m_energyWaveCharge (0..10).
// ----------------------------------------------------------------------------
void Game::DrawEnergyWaveHud() const
{
    if (!m_unlocks.IsUnlocked(SessionReward::EnergyWave))
    {
        return;
    }

    constexpr int SEGMENTS = 10; // matches W4_ENERGY_MAX_CHARGE in Game.cpp
    const UiKit& kit = GetUiKit();
    constexpr Color KYELLOW = { 255, 215, 80, 255 };
    constexpr Color DIM    = { 255, 215, 80, 110 };

    const char* label = "EWAVE";
    const int labelW = PixelTextWidth(label, 1);
    const int segX0 = 20 + labelW + 10;
    const int segY = m_screenHeight - 26;
    constexpr int SEG_W = 18;
    constexpr int SEG_H = 12;
    constexpr int SEG_GAP = 2;

    DrawPixelText(label, 20, segY - 1, 1, KYELLOW);

    const bool ready = m_energyWaveCharge >= SEGMENTS;
    const Texture2D& fill = ready ? kit.barFillXp : kit.barFill;

    for (int i = 0; i < SEGMENTS; ++i)
    {
        const int sx = segX0 + i * (SEG_W + SEG_GAP);
        // Empty socket always drawn so the 10 slots stay visible.
        DrawUiSprite(kit.slot, static_cast<float>(sx),
                     static_cast<float>(segY),
                     static_cast<float>(SEG_W), static_cast<float>(SEG_H),
                     WHITE);
        if (i < m_energyWaveCharge)
        {
            DrawUiSprite(fill, static_cast<float>(sx + 3),
                         static_cast<float>(segY + 3), 12.0f, 6.0f, WHITE);
        }
    }

    const int rx = segX0 + SEGMENTS * (SEG_W + SEG_GAP) - SEG_GAP + 8;
    // Ready prompt: only while the charge is full AND activation is
    // actually available — hidden while Q is held growing the ring
    // (m_energyWaveCharging) or before the charge completes. Q is the
    // real activation key (IsKeyDown(KEY_Q) in UpdateEnergyWaveStone).
    if (ready && !m_energyWaveCharging)
    {
        DrawPixelText("PRESS Q", rx, segY - 1, 1,
                      Color{ 150, 150, 150, 255 });
    }
    else if (!ready)
    {
        // Charge count after the segments, dim yellow — the lit
        // sockets stay the focus.
        char buf[8];
        snprintf(buf, sizeof(buf), "%d", m_energyWaveCharge);
        DrawPixelText(buf, rx, segY - 1, 1, DIM);
    }
}

// ----------------------------------------------------------------------------
// UpdateHudIconOrder — maintain m_hudIconOrder from live ability state.
// Runs every frame: entries whose effect ended are erased (remaining
// order preserved) and newly-active effects are appended, so the stack
// always reflects activation-start order and a re-activation counts as
// a new start. Duplicate entries for one continuous effect are
// impossible — membership is checked before appending.
// ----------------------------------------------------------------------------
void Game::UpdateHudIconOrder()
{
    const bool active[] = {
        // Shield: any active layer — boost (accelerating), E-key
        // directional shield, or healing-stone shield. Same three
        // sources the shields-ending sting uses.
        m_player.m_isAccelerating ||
            m_player.m_directionalShieldTimer > 0.0f ||
            m_player.m_stoneShieldTimer > 0.0f,
        m_energyWaveFxTimer > 0.0f,   // expansion ring playing
        m_damageBoostTimer > 0.0f,
        m_orbitSplashTimer > 0.0f,
        m_timeSlowTimer > 0.0f
    };
    constexpr int KIND_COUNT = 5;

    m_hudIconOrder.erase(
        std::remove_if(m_hudIconOrder.begin(), m_hudIconOrder.end(),
            [&](HudIconKind k)
            {
                return !active[static_cast<int>(k)];
            }),
        m_hudIconOrder.end());

    for (int k = 0; k < KIND_COUNT; ++k)
    {
        const HudIconKind kind = static_cast<HudIconKind>(k);
        if (active[k] &&
            std::find(m_hudIconOrder.begin(), m_hudIconOrder.end(), kind) ==
                m_hudIconOrder.end())
        {
            m_hudIconOrder.push_back(kind);
        }
    }
}

// ----------------------------------------------------------------------------
// DrawHudIconColumn — vertical stack of active ability/status icons
// directly under the pause button (top-right). One 32px kit icon per
// active effect, in activation-start order; static, no panels.
// ----------------------------------------------------------------------------
void Game::DrawHudIconColumn() const
{
    if (m_hudIconOrder.empty()) return;

    const UiKit& kit = GetUiKit();
    constexpr int ICON = 32;
    constexpr int GAP  = 6;
    const int x = GetScreenWidth() - PAUSE_ICON_MARGIN - ICON;
    const int y0 = PAUSE_ICON_MARGIN + PAUSE_ICON_SIZE + GAP;

    int slot = 0;
    for (HudIconKind kind : m_hudIconOrder)
    {
        const Texture2D* tex = nullptr;
        switch (kind)
        {
            case HudIconKind::Shield:      tex = &kit.shieldIcon;  break;
            case HudIconKind::EnergyWave:  tex = &kit.iconVoltage; break;
            case HudIconKind::DamageBoost: tex = &kit.iconChip;    break;
            case HudIconKind::OrbitSplash: tex = &kit.iconAlert;   break;
            case HudIconKind::TimeSlow:    tex = &kit.iconCell;    break;
        }
        if (tex != nullptr && tex->id != 0)
        {
            DrawUiSprite(*tex, static_cast<float>(x),
                         static_cast<float>(y0 + slot * (ICON + GAP)),
                         static_cast<float>(ICON), static_cast<float>(ICON),
                         WHITE);
        }
        ++slot;
    }
}

// ----------------------------------------------------------------------------
// DrawAlarmIcon — dedicated blinking alert indicator, NOT part of the
// ability stack. Active while any alarm-worthy event runs: critical
// health (<=10%) or the Wave-5 Bomb Apocalypse (warning + bombardment).
// One icon only — multiple simultaneous alarms share it and it blinks
// until ALL alarms end. Normal position: below the score, right of
// centre; during the Final Boss it sits under the boss health bar.
// ----------------------------------------------------------------------------
void Game::DrawAlarmIcon() const
{
    const bool alarm =
        m_player.IsCriticalHealth() ||
        m_w5ApocWarnTimer > 0.0f ||
        m_w5ApocCooldown > 0.0f;
    if (!alarm) return;

    const UiKit& kit = GetUiKit();
    if (kit.iconAlert.id == 0) return;

    // Strobe: ~3 Hz square blink with a short bright phase.
    const double phase = std::fmod(GetTime() * 3.0, 1.0);
    const unsigned char alpha = phase < 0.55f ? 255 : 70;

    // Beside the top-centre SCORE readout, vertically centred on it —
    // during the Final Boss this also sits beside the boss HUD column
    // directly below the score. Still separate from the ability stack.
    constexpr int ICON = 40; // slightly larger than the 32px stack icons
    const char* scoreText = TextFormat("SCORE %06d", m_score);
    const int scoreRight =
        (m_screenWidth + PixelTextWidth(scoreText, 2)) / 2;
    const int x = scoreRight + 10;
    const int y = 6; // centres the 40px icon on the ~20px score text

    DrawUiSprite(kit.iconAlert, static_cast<float>(x),
                 static_cast<float>(y),
                 static_cast<float>(ICON), static_cast<float>(ICON),
                 Color{ 255, 255, 255, alpha });
}

// ----------------------------------------------------------------------------
// DrawWeaponColumn — vertical weapon selector under the hearts (left
// side). Four slots from the full-menus weapon spritesheet, one per
// weapon; each sprite IS the complete button for its state: large
// bright = active, mid = unlocked, dark = locked. Unlock rules mirror
// the selection gates exactly (AutoCannon always, BigSpaceGun after
// Wave 1, Rocket on the Weapon5 reward, Zapper during the Final
// Round).
// ----------------------------------------------------------------------------
void Game::DrawWeaponColumn() const
{
    const HudMenuArtAssets& art = GetHudMenuArt();
    if (art.weapSheet.id == 0) return;

    const bool unlocked[4] = {
        true,                            // AutoCannon — always available
        m_player.m_weapon2Allowed,       // BigSpaceGun — Wave-1 complete
        m_player.Weapon5Allowed(),       // Rocket — Wave-2 reward
        m_player.m_weapon6Allowed        // Zapper — Final Round only
    };

    const int x = WEAPON_SLOT_X;
    const int y0 = WEAPON_SLOT_Y0;

    // Press feedback: SelectWeapon stamps slot+time on every successful
    // selection (keys and clicks share that path). The slot dips ~2px
    // and the glow flares, easing back over PRESS_SECONDS.
    constexpr double PRESS_SECONDS = 0.16;
    const double sincePress =
        GetTime() - m_player.m_weaponSelectAnimTime;

    // Discrete 1px neighbour offsets for the neon edge — first four are
    // the cross (N,W,E,S), last four the diagonals. Integer offsets keep
    // the 8-bit pixels crisp: no scaled or bilinear-blurred glow.
    static const int NB_DX[8] = { 0, -1, 1, 0, -1, 1, -1, 1 };
    static const int NB_DY[8] = { -1, 0, 0, 1, -1, -1, 1, 1 };

    for (int i = 0; i < WEAPON_SLOT_COUNT; ++i)
    {
        const int sx = x;
        const int sy = y0 + i * (WEAPON_SLOT_SIZE + WEAPON_SLOT_GAP);

        const bool pressed =
            m_player.m_weaponSelectAnimSlot == i &&
            sincePress >= 0.0 && sincePress < PRESS_SECONDS;
        const int pressDrop = pressed
            ? static_cast<int>((1.0 - sincePress / PRESS_SECONDS) * 2.0)
            : 0;
        const int sy2 = sy + pressDrop;

        const Player::WeaponType wt =
            static_cast<Player::WeaponType>(i);
        int stateRow;
        if (m_player.m_weapon == wt)      stateRow = 0; // active
        else if (unlocked[i])             stateRow = 1; // unlocked
        else                              stateRow = 2; // locked

        const Rectangle src = WEAP_SPRITE[i][stateRow];
        const Rectangle dst{
            static_cast<float>(sx), static_cast<float>(sy2),
            static_cast<float>(WEAPON_SLOT_SIZE),
            static_cast<float>(WEAPON_SLOT_SIZE) };

        // Pink neon edge glow: locked weapons get none, unlocked-but-
        // inactive a faint hint (cross only), the active weapon a
        // stronger full halo — plus a brief flare while pressed.
        if (stateRow < 2)
        {
            const bool strong = (stateRow == 0);
            unsigned char ga = strong ? 105 : 26;
            if (pressed)
            {
                ga = static_cast<unsigned char>(ga + 60);
            }
            const Color glow{ 255, 85, 175, ga };
            const int dirs = strong ? 8 : 4;
            for (int d = 0; d < dirs; ++d)
            {
                Rectangle gd = dst;
                gd.x += static_cast<float>(NB_DX[d]);
                gd.y += static_cast<float>(NB_DY[d]);
                DrawTexturePro(art.weapSheet, src, gd,
                               Vector2{ 0.0f, 0.0f }, 0.0f, glow);
            }
        }

        DrawTexturePro(art.weapSheet, src, dst,
                       Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
    }
}

// ----------------------------------------------------------------------------
// DrawTryAgain — TRY AGAIN life-state sprite
// Third sprite of assets/waves/life states.png (VICTORY / GAME OVER /
// TRY AGAIN). Shown for the WHOLE respawnable death window (any lost
// life while lives remain) as a small subtle title above centre; the
// 3-2-1 countdown draws below it in the final seconds, and the
// third-life Game Over path never reaches this gate. Aspect preserved.
// ----------------------------------------------------------------------------
void Game::DrawTryAgain() const
{
    if (m_lifeStates.id == 0 || m_gameOver || !m_player.m_isDead ||
        m_respawnTimer <= 0.0f)
    {
        return;
    }

    // TRY AGAIN sprite bounds inside the 1344x756 sheet (third element).
    const Rectangle src = { 976.0f, 269.0f, 303.0f, 217.0f };
    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());

    const float sa = src.width / src.height;
    const float dw = sw * 0.15f;   // small subtle title above the countdown
    const float dh = dw / sa;
    const Rectangle dest = { (sw - dw) * 0.5f, sh * 0.40f - dh * 0.5f,
                              dw, dh };
    DrawTexturePro(m_lifeStates, src, dest,
                   Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
}

// ----------------------------------------------------------------------------
// DrawRespawnCountdown — placeholder respawn countdown
// Simple centered numeral during the last RESPAWN_COUNTDOWN_SECONDS of
// the 5s death delay: ceil(remaining) shows 3, then 2, then 1. Deliberately
// plain — final countdown presentation comes later.
// ----------------------------------------------------------------------------
void Game::DrawRespawnCountdown() const
{
    if (m_respawnTimer <= 0.0f ||
        m_respawnTimer > RESPAWN_COUNTDOWN_SECONDS ||
        !m_player.m_isDead)
    {
        return;
    }
    const int n = static_cast<int>(
        std::ceil(m_respawnTimer - 0.0001f));
    if (n < 1) return;

    const char* text = TextFormat("%d", n);
    constexpr int FONT = 64;
    // Sits below the TRY AGAIN title card (which owns the upper third
    // during a respawnable death) with a clear gap between them.
    DrawText(text,
             (m_screenWidth - MeasureText(text, FONT)) / 2,
             static_cast<int>(m_screenHeight * 0.58f) - FONT / 2,
             FONT, YELLOW);
}

// (DrawGameOver retired: the third-life end screen is now the dedicated
// GameOverMenu — "game over assets.png" tab strip — drawn by Game.)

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

