// Wave4Stone.cpp
// Purpose: Implements the methods declared in Wave4Stone.h.

#include "Wave4Stone.h"
#include <cmath>
#include <string>

namespace
{
    // Foozle Void Pickups Pack sprites — both are horizontal sprite
    // sheets: 15 frames of 32x32 px (480x32 total), RGBA with real
    // transparency, identical layout to the healing stone's sheet.
    constexpr const char* BOOSTER_SHEET_PATH =
        "healing stones/Foozle_2DS0016_Void_PickupsPack/Engines/PNGs/"
        "Pickup Icon - Engines - Supercharged Engine.png";
    constexpr const char* ENERGY_SHEET_PATH =
        "healing stones/Foozle_2DS0016_Void_PickupsPack/Weapons/PNGs/"
        "Pickup Icon - Weapons - Zapper.png";

    constexpr int   STONE_FRAME_COUNT = 15;
    constexpr float STONE_CELL = 32.0f;
    constexpr float STONE_FPS = 10.0f;          // idle animation speed
    constexpr float STONE_DRAW_SCALE = 1.5f;    // 32px cell -> ~48px world sprite

    // Mirrors HealingStone::LoadStoneTexture: try assets/ first, then the
    // ../../assets/ fallback used when running from a build output dir.
    Texture2D LoadStoneSheet(const char* relativePath)
    {
        const std::string rootPath = std::string("assets/") + relativePath;
        if (FileExists(rootPath.c_str()))
        {
            return LoadTexture(rootPath.c_str());
        }

        const std::string debugPath = std::string("../../") + rootPath;
        return LoadTexture(debugPath.c_str());
    }

    // Process-lifetime shared sheets: loaded once on first use per kind,
    // unloaded at exit. Every Wave4Stone draws from these — no per-instance
    // duplicates, no Game-side ownership needed.
    struct StoneSheets
    {
        Texture2D booster;
        Texture2D energy;
        StoneSheets()
            : booster(LoadStoneSheet(BOOSTER_SHEET_PATH))
            , energy(LoadStoneSheet(ENERGY_SHEET_PATH))
        {
        }
        ~StoneSheets()
        {
            if (booster.id != 0) UnloadTexture(booster);
            if (energy.id != 0)  UnloadTexture(energy);
        }
    };

    const StoneSheets& GetStoneSheets()
    {
        static StoneSheets sheets;
        return sheets;
    }
}

Wave4Stone::Wave4Stone(Vector2 spawnPos, Wave4StoneKind stoneKind)
    : position(spawnPos)
    , kind(stoneKind)
    , lifetimeRemaining(W4_STONE_LIFETIME)
    , animTimer(0.0f)
{
}

void Wave4Stone::Update(float deltaTime)
{
    lifetimeRemaining -= deltaTime;
    animTimer += deltaTime;
}

void Wave4Stone::Draw() const
{
    const StoneSheets& sheets = GetStoneSheets();
    const Texture2D tex = (kind == Wave4StoneKind::DamageBooster)
                              ? sheets.booster : sheets.energy;

    if (tex.id == 0)
    {
        // Fallback if the asset is missing: restrained kind-colored diamond.
        const Color c = (kind == Wave4StoneKind::DamageBooster)
                            ? Color{ 255, 170, 40, 255 }
                            : Color{ 80, 200, 255, 255 };
        DrawCircleV(position, W4_STONE_RADIUS, c);
        DrawCircleLinesV(position, W4_STONE_RADIUS, WHITE);
        return;
    }

    const int frame = static_cast<int>(animTimer * STONE_FPS) % STONE_FRAME_COUNT;
    const float size = STONE_CELL * STONE_DRAW_SCALE;
    const Vector2 origin = { (STONE_CELL * 0.5f) * STONE_DRAW_SCALE,
                             (STONE_CELL * 0.5f) * STONE_DRAW_SCALE };
    const Rectangle src = { static_cast<float>(frame) * STONE_CELL, 0.0f,
                            STONE_CELL, STONE_CELL };
    const Rectangle dest = { position.x, position.y, size, size };
    DrawTexturePro(tex, src, dest, origin, 0.0f, WHITE);
}

bool Wave4Stone::IsExpired() const
{
    return lifetimeRemaining <= 0.0f;
}

bool Wave4Stone::Overlaps(Vector2 otherPos, float otherRadius) const
{
    const float dx = position.x - otherPos.x;
    const float dy = position.y - otherPos.y;
    const float reach = W4_STONE_RADIUS + otherRadius;
    return (dx * dx + dy * dy) <= (reach * reach);
}
