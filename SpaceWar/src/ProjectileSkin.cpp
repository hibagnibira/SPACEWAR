// ProjectileSkin.cpp
// Purpose: Implements texture loading and rotated, aspect-preserving
// frame drawing for projectile sprites. See ProjectileSkin.h.

#include "ProjectileSkin.h"
#include <string>

namespace
{
    constexpr float SKIN_ANIM_FPS = 14.0f; // strip playback rate
}

ProjectileSkin::~ProjectileSkin()
{
    if (m_texture.id != 0) UnloadTexture(m_texture);
}

bool ProjectileSkin::TryLoadTexture(const char* relativePath, Texture2D& out)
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

bool ProjectileSkin::Load(const char* relativePath, int frameCount, float forwardDeg)
{
    if (m_texture.id != 0) { UnloadTexture(m_texture); m_texture = {}; }
    m_ready = false;
    m_forwardDeg = forwardDeg;

    if (!TryLoadTexture(relativePath, m_texture)) return false;
    if (m_texture.width <= 0 || m_texture.height <= 0) return false;

    m_frameCount = (frameCount > 0) ? frameCount : 1;
    if (m_frameCount > m_texture.width) m_frameCount = m_texture.width;
    m_ready = true;
    return true;
}

void ProjectileSkin::DrawFrame(int frame, Vector2 center, float angleRad,
                               float drawSize, Color tint) const
{
    if (!m_ready) return;
    if (frame < 0) frame = 0;
    if (frame >= m_frameCount) frame = m_frameCount - 1;

    const float frameW = static_cast<float>(m_texture.width) / m_frameCount;
    const float frameH = static_cast<float>(m_texture.height);

    // Preserve aspect: the sprite's longest side gets drawSize.
    const float longSide = (frameW > frameH) ? frameW : frameH;
    const float scale = (longSide > 0.0f) ? (drawSize / longSide) : 1.0f;
    const float destW = frameW * scale;
    const float destH = frameH * scale;

    const Rectangle src{ frame * frameW, 0.0f, frameW, frameH };
    const Rectangle dst{ center.x - destW * 0.5f, center.y - destH * 0.5f,
                         destW, destH };
    DrawTexturePro(m_texture, src, dst, { 0.0f, 0.0f },
                   angleRad * (180.0f / PI) + m_forwardDeg, tint);
}

void ProjectileSkin::Draw(Vector2 center, float angleRad, float drawSize, Color tint,
                          float ageSeconds) const
{
    // Current strip frame (static sprites always frame 0).
    const int frame = (m_frameCount > 1)
        ? static_cast<int>(ageSeconds * SKIN_ANIM_FPS) % m_frameCount
        : 0;
    DrawFrame(frame, center, angleRad, drawSize, tint);
}

void ProjectileSkin::DrawOnce(Vector2 center, float angleRad, float drawSize,
                              Color tint, float progress01) const
{
    if (!m_ready) return;
    int frame = (m_frameCount > 1)
        ? static_cast<int>(progress01 * m_frameCount)
        : 0;
    DrawFrame(frame, center, angleRad, drawSize, tint);
}
