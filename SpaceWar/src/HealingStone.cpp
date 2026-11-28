// HealingStone.cpp
// Purpose: Implements the methods declared in HealingStone.h.

#include "HealingStone.h"
#include <cmath>
#include <string>

namespace
{
    // Foozle Void Pickups Pack — gold Invincibility Shield icon.
    // Horizontal sprite sheet: 15 frames of 32x32 px (480x32 total), RGBA
    // with real transparency. Used as the world-space healing collectible.
    constexpr const char* STONE_SHEET_PATH =
        "healing stones/Foozle_2DS0016_Void_PickupsPack/Shield Generators/PNGs/"
        "Pickup Icon - Shield Generator - Invincibility Shield.png";
    constexpr int   STONE_FRAME_COUNT = 15;
    constexpr float STONE_CELL = 32.0f;
    constexpr float STONE_FPS = 10.0f;          // idle animation speed
    constexpr float STONE_DRAW_SCALE = 1.5f;    // 32px cell -> ~48px world sprite

    // Mirrors Player::LoadPlayerTexture: try assets/ first, then the
    // ../../assets/ fallback used when running from a build output directory.
    Texture2D LoadStoneTexture()
    {
        const std::string rootPath = std::string("assets/") + STONE_SHEET_PATH;
        if (FileExists(rootPath.c_str()))
        {
            return LoadTexture(rootPath.c_str());
        }

        const std::string debugPath = std::string("../../") + rootPath;
        return LoadTexture(debugPath.c_str());
    }

    // Process-lifetime shared sheet: loaded once on first use, unloaded at
    // exit. Every HealingStone draws from this single texture — no per-
    // instance duplicates, no Game-side ownership needed.
    struct StoneSheet
    {
        Texture2D tex;
        StoneSheet()  { tex = LoadStoneTexture(); }
        ~StoneSheet() { if (tex.id != 0) UnloadTexture(tex); }
    };

    const StoneSheet& GetStoneSheet()
    {
        static StoneSheet sheet;
        return sheet;
    }
}

HealingStone::HealingStone(Vector2 spawnPos)
    : position(spawnPos)
    , lifetimeRemaining(HEALING_STONE_LIFETIME)
    , animTimer(0.0f)
{
}

void HealingStone::Update(float deltaTime)
{
    lifetimeRemaining -= deltaTime;
    animTimer += deltaTime;
}

void HealingStone::Draw() const
{
    const StoneSheet& sheet = GetStoneSheet();
    if (sheet.tex.id == 0)
    {
        // Fallback if the asset is missing: original cyan diamond placeholder.
        DrawCircleV(position, HEALING_STONE_RADIUS, Color{ 60, 230, 230, 255 });
        DrawCircleLinesV(position, HEALING_STONE_RADIUS, Color{ 220, 255, 255, 255 });
        return;
    }

    const int frame = static_cast<int>(animTimer * STONE_FPS) % STONE_FRAME_COUNT;
    const float size = STONE_CELL * STONE_DRAW_SCALE;
    const Vector2 origin = { (STONE_CELL * 0.5f) * STONE_DRAW_SCALE,
                             (STONE_CELL * 0.5f) * STONE_DRAW_SCALE };
    const Rectangle src = { static_cast<float>(frame) * STONE_CELL, 0.0f,
                            STONE_CELL, STONE_CELL };
    const Rectangle dest = { position.x, position.y, size, size };
    DrawTexturePro(sheet.tex, src, dest, origin, 0.0f, WHITE);
}

bool HealingStone::IsExpired() const
{
    return lifetimeRemaining <= 0.0f;
}

bool HealingStone::Overlaps(Vector2 otherPos, float otherRadius) const
{
    const float dx = position.x - otherPos.x;
    const float dy = position.y - otherPos.y;
    const float reach = HEALING_STONE_RADIUS + otherRadius;
    return (dx * dx + dy * dy) <= (reach * reach);
}
