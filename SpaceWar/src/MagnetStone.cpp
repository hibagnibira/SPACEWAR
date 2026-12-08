// MagnetStone.cpp
// Purpose: Implements the methods declared in MagnetStone.h.

#include "MagnetStone.h"
#include <cmath>
#include <string>
#include <vector>

namespace
{
    // Foozle Void Pickups Pack — magnet icon (magnet.png). The artist
    // already removed the background: the PNG carries real alpha, so the
    // image loads as-is — no color-keying or other processing. The
    // artwork sits off-center in the frame, so the visible (non-
    // transparent) pixel bounds are measured once at load to center the
    // sprite and drive pickup collision correctly.
    constexpr const char* MAGNET_PATH =
        "healing stones/Foozle_2DS0016_Void_PickupsPack/magnet.png";

    struct MagnetSheet
    {
        Texture2D tex;
        Rectangle src;   // visible-bounds sub-rect inside the texture
        MagnetSheet();
        ~MagnetSheet() { if (tex.id != 0) UnloadTexture(tex); }
    };

    // Process-lifetime shared texture: keyed once on first use, unloaded
    // at exit. Every MagnetStone draws from this single texture.
    const MagnetSheet& GetMagnetSheet()
    {
        static MagnetSheet sheet;
        return sheet;
    }

    bool ResolveAssetPath(const char* relative, std::string& outPath)
    {
        const std::string rootPath = std::string("assets/") + relative;
        if (FileExists(rootPath.c_str()))
        {
            outPath = rootPath;
            return true;
        }
        outPath = std::string("../../") + rootPath;
        return FileExists(outPath.c_str());
    }

    MagnetSheet::MagnetSheet()
        : tex{ 0 }
        , src{ 0.0f, 0.0f, 0.0f, 0.0f }
    {
        std::string path;
        if (!ResolveAssetPath(MAGNET_PATH, path))
        {
            return;
        }

        Image img = LoadImage(path.c_str());
        if (img.data == nullptr)
        {
            return;
        }

        const int w = img.width;
        const int h = img.height;

        // Measure the visible bounds: pixels with real alpha. The source
        // frame is larger than the artwork and off-center, so the src
        // rect below maps only the magnet itself onto the pickup point.
        int minX = w, minY = h, maxX = -1, maxY = -1;
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                if (GetImageColor(img, x, y).a > 8)
                {
                    if (x < minX) minX = x;
                    if (x > maxX) maxX = x;
                    if (y < minY) minY = y;
                    if (y > maxY) maxY = y;
                }
            }
        }

        if (maxX >= minX && maxY >= minY)
        {
            // Alpha already baked into the PNG — upload untouched.
            tex = LoadTextureFromImage(img);

            // Visible bounds -> the src rect Draw() maps onto the pickup
            // position, so the artwork's own center lands on `position`.
            src = { static_cast<float>(minX), static_cast<float>(minY),
                    static_cast<float>(maxX - minX + 1),
                    static_cast<float>(maxY - minY + 1) };
        }
        UnloadImage(img);
    }
}

MagnetStone::MagnetStone(Vector2 spawnPos)
    : position(spawnPos)
    , lifetimeRemaining(MAGNET_STONE_LIFETIME)
    , animTimer(0.0f)
{
}

void MagnetStone::Update(float deltaTime)
{
    lifetimeRemaining -= deltaTime;
    animTimer += deltaTime;
}

void MagnetStone::Draw() const
{
    const MagnetSheet& sheet = GetMagnetSheet();
    if (sheet.tex.id == 0 || sheet.src.width <= 0.0f)
    {
        // Fallback if the asset is missing: red horseshoe hint.
        DrawCircleV(position, MAGNET_STONE_RADIUS,
                    Color{ 220, 60, 60, 255 });
        DrawCircleLinesV(position, MAGNET_STONE_RADIUS,
                         Color{ 255, 220, 220, 255 });
        return;
    }

    // Gentle pickup pulse (~±8%) so the stone reads as collectible.
    const float pulse = 1.0f + 0.08f * std::sin(animTimer * 4.0f);
    const float size = MAGNET_STONE_DRAW_SIZE * pulse;
    // Preserve the artwork's aspect: the visible-bounds src rect is not
    // necessarily square, so the dest keeps src's width/height ratio
    // instead of stretching it into MAGNET_STONE_DRAW_SIZE square.
    const float aspect = sheet.src.height > 0.0f
        ? sheet.src.width / sheet.src.height : 1.0f;
    const float drawW = (aspect >= 1.0f) ? size : size * aspect;
    const float drawH = (aspect >= 1.0f) ? size / aspect : size;
    const Vector2 origin = { drawW * 0.5f, drawH * 0.5f };
    const Rectangle dest = { position.x - origin.x, position.y - origin.y,
                             drawW, drawH };
    DrawTexturePro(sheet.tex, sheet.src, dest, origin, 0.0f, WHITE);
}

bool MagnetStone::IsExpired() const
{
    return lifetimeRemaining <= 0.0f;
}

bool MagnetStone::Overlaps(Vector2 otherPos, float otherRadius) const
{
    const float dx = position.x - otherPos.x;
    const float dy = position.y - otherPos.y;
    const float reach = MAGNET_STONE_RADIUS + otherRadius;
    return (dx * dx + dy * dy) <= (reach * reach);
}
