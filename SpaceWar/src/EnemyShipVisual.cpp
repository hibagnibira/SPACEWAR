// EnemyShipVisual.cpp
// Purpose: Implements texture loading, strip animation, and rotated drawing
// for composed enemy ship sprites. See EnemyShipVisual.h for ownership rules.

#include "EnemyShipVisual.h"
#include <cmath>
#include <string>

namespace
{
    constexpr float ENGINE_ANIM_FPS = 12.0f; // engine strip playback rate
    constexpr float POD_SLIDE_PX = 13.0f;    // hull-source px pods travel forward
}

EnemyShipVisual::~EnemyShipVisual()
{
    if (m_hull.id != 0)      UnloadTexture(m_hull);
    if (m_engine.id != 0)    UnloadTexture(m_engine);
    if (m_podTexture.id != 0) UnloadTexture(m_podTexture);
}

bool EnemyShipVisual::TryLoadTexture(const char* relativePath, Texture2D& out)
{
    const std::string base = relativePath;

    const std::string local = "assets/" + base;
    if (FileExists(local.c_str()))
    {
        out = LoadTexture(local.c_str());
        return out.id != 0;
    }

    const std::string parent = "../../assets/" + base;
    if (FileExists(parent.c_str()))
    {
        out = LoadTexture(parent.c_str());
        return out.id != 0;
    }

    return false;
}

void EnemyShipVisual::Load(const char* hullPath, const char* enginePath)
{
    // Unload any previously loaded textures before reloading.
    if (m_hull.id != 0)    { UnloadTexture(m_hull);    m_hull = {}; }
    if (m_engine.id != 0)  { UnloadTexture(m_engine);  m_engine = {}; }
    if (m_podTexture.id != 0) { UnloadTexture(m_podTexture); m_podTexture = {}; }
    m_podOffsets.clear();
    m_podExtension = 0.0f;
    m_engineFrames = 0;
    m_ready = false;

    if (!TryLoadTexture(hullPath, m_hull))   return;
    if (!TryLoadTexture(enginePath, m_engine)) { UnloadTexture(m_hull); m_hull = {}; return; }

    // Engine strips are horizontal rows of square cells (cell = height).
    if (m_engine.height > 0)
    {
        m_engineFrames = m_engine.width / m_engine.height;
    }

    m_ready = (m_engineFrames > 0);
}

// ----------------------------------------------------------------------------
// LoadPods / SetPodExtension
// ----------------------------------------------------------------------------
bool EnemyShipVisual::LoadPods(const char* relativePath, const Vector2* offsets, int count)
{
    if (m_podTexture.id != 0) { UnloadTexture(m_podTexture); m_podTexture = {}; }
    m_podOffsets.clear();
    m_podExtension = 0.0f;

    if (!TryLoadTexture(relativePath, m_podTexture)) return false;
    if (m_podTexture.width <= 0 || m_podTexture.height <= 0) return false;
    if (offsets == nullptr || count <= 0) return false;

    m_podOffsets.assign(offsets, offsets + count);
    return true;
}

void EnemyShipVisual::SetPodExtension(float extension01)
{
    m_podExtension = std::max(0.0f, std::min(1.0f, extension01));
}

void EnemyShipVisual::Draw(Vector2 center, float angleRad, float drawSize,
                           Color tint) const
{
    if (!m_ready) return;

    // Sprites are authored nose-up; rotate so the nose follows the facing
    // angle (same +90 deg convention as the player hull).
    const float rotationDeg = angleRad * (180.0f / PI) + 90.0f;
    const float half = drawSize * 0.5f;

    // --- Engine exhaust (behind hull): animate strip frame ---
    const int frame = m_engineFrames > 0
        ? static_cast<int>(GetTime() * ENGINE_ANIM_FPS) % m_engineFrames
        : 0;
    const Rectangle engineSrc{ frame * static_cast<float>(m_engine.height), 0.0f,
                               static_cast<float>(m_engine.height),
                               static_cast<float>(m_engine.height) };
    const Rectangle engineDst{ center.x - half, center.y - half, drawSize, drawSize };
    DrawTexturePro(m_engine, engineSrc, engineDst, { 0.0f, 0.0f }, rotationDeg, tint);

    // --- Hull ---
    const Rectangle hullSrc{ 0.0f, 0.0f, static_cast<float>(m_hull.width),
                             static_cast<float>(m_hull.height) };
    const Rectangle hullDst{ center.x - half, center.y - half, drawSize, drawSize };
    DrawTexturePro(m_hull, hullSrc, hullDst, { 0.0f, 0.0f }, rotationDeg, tint);

    // --- Pods (torpedo tubes etc.): slide toward the nose (-y in sprite
    // space) as m_podExtension grows. Offsets rotate with the ship exactly
    // like the hull: sprite-space vector -> world via the same +90 deg
    // convention the hull texture rotation uses. ---
    if (m_podExtension > 0.0f && !m_podOffsets.empty() && m_podTexture.id != 0)
    {
        const float podScale = drawSize / static_cast<float>(m_hull.width);
        const float slide = m_podExtension * POD_SLIDE_PX;
        const float cs = std::cos(angleRad + PI * 0.5f); // sprite -y -> facing
        const float sn = std::sin(angleRad + PI * 0.5f);
        const float pw = static_cast<float>(m_podTexture.width) * podScale;
        const float ph = static_cast<float>(m_podTexture.height) * podScale;
        const Rectangle podSrc{ 0.0f, 0.0f,
                                static_cast<float>(m_podTexture.width),
                                static_cast<float>(m_podTexture.height) };

        for (const Vector2& off : m_podOffsets)
        {
            // Pod center in sprite space, slid forward (-y) by extension.
            const float lx = off.x;
            const float ly = off.y - slide;
            const Vector2 world{ center.x + lx * cs - ly * sn,
                                 center.y + lx * sn + ly * cs };
            const Rectangle podDst{ world.x - pw * 0.5f, world.y - ph * 0.5f,
                                    pw, ph };
            DrawTexturePro(m_podTexture, podSrc, podDst, { 0.0f, 0.0f },
                           rotationDeg, tint);
        }
    }
}
