// Asteroid.cpp
// Purpose: Implements the methods declared in Asteroid.h.
//
// Sprite source: assets/background/steroids.png — a single 512x512 RGBA
// sheet containing 16 irregular asteroid sprites of mixed sizes. The
// regions below were measured from the sheet's alpha channel (connected
// components), NOT a uniform grid, so each rect hugs its own sprite.
// The sheet is loaded once process-wide and shared by every asteroid.

#include "Asteroid.h"
#include <cmath>
#include <string>

namespace
{
    // ----------------------------------------------------------------------------
    // Sprite sheet regions (x0, y0, x1, y1 inclusive, ~3px padding, clamped)
    // Indexed 0-15. Grouped into size classes below.
    // ----------------------------------------------------------------------------
    struct AsteroidSprite
    {
        Rectangle rect;
        float     nativeRadius; // ~half the sprite's longest side * fill factor
    };

    constexpr AsteroidSprite ASTEROID_SPRITES[] =
    {
        // --- Small pool (~25-54px native) ---
        { {   0,   1, 32, 31 }, 11.0f }, // 0
        { {   2,  33, 29, 32 }, 11.0f }, // 1
        { {  33,   1, 30, 31 }, 11.0f }, // 2
        { {  33,  33, 31, 32 }, 11.0f }, // 3
        { {  67,   4, 54, 59 }, 22.0f }, // 4
        { {   4,  67, 53, 59 }, 22.0f }, // 5
        { {  64,  66, 60, 58 }, 23.0f }, // 6
        // --- Medium pool (~100-116px native, incl. tall variants) ---
        { { 133,   6, 54, 119 }, 48.0f }, // 7
        { { 200,   4, 53, 122 }, 49.0f }, // 8
        { { 270,   9, 106, 113 }, 45.0f }, // 9
        { {  15, 141, 106, 105 }, 43.0f }, // 10
        { { 139, 132, 106, 118 }, 48.0f }, // 11
        { { 259, 133, 116, 111 }, 47.0f }, // 12
        // --- Large pool (~215-233px native) ---
        { { 397,  11, 107, 239 }, 99.0f }, // 13
        { {  21, 273, 228, 233 }, 94.0f }, // 14
        { { 269, 266, 221, 234 }, 91.0f }, // 15
    };

    // Sprite indices available per size class.
    constexpr int SMALL_SPRITES[]  = { 0, 1, 2, 3, 4, 5, 6 };
    constexpr int MEDIUM_SPRITES[] = { 7, 8, 9, 10, 11, 12 };
    constexpr int LARGE_SPRITES[]  = { 13, 14, 15 };

    // Per-class tuning: bigger rocks are slower-spinning, tankier, wider.
    struct ClassTuning
    {
        float collisionRadius;
        float health;
        float rotSpeedMin; // rad/s magnitude range (sign randomized)
        float rotSpeedMax;
        const int* sprites;
        int        spriteCount;
    };

    constexpr ClassTuning CLASS_TUNING[] =
    {
        { 24.0f,   3.0f, 0.50f, 1.30f, SMALL_SPRITES,  7 }, // Small
        { 48.0f,   9.0f, 0.25f, 0.80f, MEDIUM_SPRITES, 6 }, // Medium
        { 90.0f,  22.0f, 0.08f, 0.35f, LARGE_SPRITES,  3 }, // Large
    };

    // Mirrors HealingStone's loader: try assets/ first, then the
    // ../../assets/ fallback used when running from a build output dir.
    Texture2D LoadAsteroidSheet()
    {
        const std::string rootPath = std::string("assets/background/steroids.png");
        if (FileExists(rootPath.c_str()))
        {
            Texture2D tex = LoadTexture(rootPath.c_str());
            SetTextureFilter(tex, TEXTURE_FILTER_POINT); // keep pixel-art crisp
            return tex;
        }

        const std::string debugPath = std::string("../../") + rootPath;
        Texture2D tex = LoadTexture(debugPath.c_str());
        SetTextureFilter(tex, TEXTURE_FILTER_POINT);
        return tex;
    }

    // Process-lifetime shared sheet: loaded once on first use, unloaded at
    // exit. Every Asteroid draws from this single texture — no per-instance
    // duplicates, no Game-side ownership needed.
    struct AsteroidSheet
    {
        Texture2D tex;
        AsteroidSheet()  { tex = LoadAsteroidSheet(); }
        ~AsteroidSheet() { if (tex.id != 0) UnloadTexture(tex); }
    };

    const AsteroidSheet& GetAsteroidSheet()
    {
        static AsteroidSheet sheet;
        return sheet;
    }
}

Asteroid::Asteroid()
    : position{ 0.0f, 0.0f }
    , velocity{ 0.0f, 0.0f }
    , rotation(0.0f)
    , rotationSpeed(0.0f)
    , collisionRadius(0.0f)
    , health(0.0f)
    , sizeClass(AsteroidSizeClass::Small)
    , srcRect{ 0.0f, 0.0f, 0.0f, 0.0f }
    , drawScale(1.0f)
    , drawWidth(0.0f)
    , drawHeight(0.0f)
    , isMeteor(false)
    , m_contactSoundLatch(false)
{
}

Asteroid::Asteroid(Vector2 spawnPos, Vector2 driftVelocity, AsteroidSizeClass cls,
                   bool meteor)
    : position(spawnPos)
    , velocity(driftVelocity)
    , rotation(static_cast<float>(GetRandomValue(0, 628)) / 100.0f) // random start angle
    , rotationSpeed(0.0f)
    , collisionRadius(0.0f)
    , health(0.0f)
    , sizeClass(cls)
    , srcRect{ 0.0f, 0.0f, 0.0f, 0.0f }
    , drawScale(1.0f)
    , drawWidth(0.0f)
    , drawHeight(0.0f)
    , isMeteor(meteor)
    , m_contactSoundLatch(false)
{
    InitFromClass(cls);
}

void Asteroid::InitFromClass(AsteroidSizeClass cls)
{
    const ClassTuning& tuning = CLASS_TUNING[static_cast<int>(cls)];

    // Random sprite variant from the class pool
    const int pick = GetRandomValue(0, tuning.spriteCount - 1);
    const AsteroidSprite& sprite = ASTEROID_SPRITES[tuning.sprites[pick]];

    // Scale the sprite so its visual radius matches the class collision
    // radius (sprites don't fill their bounding boxes — nativeRadius
    // already carries the ~0.85 irregular-fill estimate).
    collisionRadius = tuning.collisionRadius;
    health = tuning.health;
    srcRect = sprite.rect;
    drawScale = collisionRadius / sprite.nativeRadius;
    drawWidth = sprite.rect.width * drawScale;
    drawHeight = sprite.rect.height * drawScale;

    // Random spin: magnitude in class range, direction fully random
    const float mag = tuning.rotSpeedMin +
        static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
        (tuning.rotSpeedMax - tuning.rotSpeedMin);
    rotationSpeed = (GetRandomValue(0, 1) == 0 ? -mag : mag);
}

float Asteroid::RadiusForClass(AsteroidSizeClass cls)
{
    return CLASS_TUNING[static_cast<int>(cls)].collisionRadius;
}

void Asteroid::Update(float deltaTime)
{
    position.x += velocity.x * deltaTime;
    position.y += velocity.y * deltaTime;
    rotation += rotationSpeed * deltaTime;
}

void Asteroid::Draw() const
{
    if (IsDestroyed())
    {
        return;
    }

    const AsteroidSheet& sheet = GetAsteroidSheet();
    if (sheet.tex.id == 0)
    {
        // Fallback if the asset is missing: plain rock-colored circle.
        DrawCircleV(position, collisionRadius, Color{ 110, 105, 100, 255 });
        DrawCircleLinesV(position, collisionRadius, Color{ 70, 66, 62, 255 });
        return;
    }

    // Rotate around the sprite's own center; raylib wants degrees.
    const Rectangle dest = { position.x, position.y, drawWidth, drawHeight };
    DrawTexturePro(sheet.tex, srcRect, dest,
                   { drawWidth * 0.5f, drawHeight * 0.5f },
                   rotation * RAD2DEG, WHITE);
}

void Asteroid::TakeDamage(float damageAmount)
{
    if (damageAmount <= 0.0f || IsDestroyed())
    {
        return;
    }
    health -= damageAmount;
    if (health < 0.0f)
    {
        health = 0.0f;
    }
}

bool Asteroid::IsDestroyed() const
{
    return health <= 0.0f;
}

bool Asteroid::Touches(Vector2 otherPos, float otherRadius) const
{
    if (IsDestroyed())
    {
        return false; // corpses never collide again this frame
    }
    const float dx = position.x - otherPos.x;
    const float dy = position.y - otherPos.y;
    const float reach = collisionRadius + otherRadius;
    return (dx * dx + dy * dy) <= (reach * reach);
}

float Asteroid::DistanceTo(Vector2 worldPos) const
{
    return std::hypot(position.x - worldPos.x, position.y - worldPos.y);
}
