// ProjectileSkin.h
// Purpose: Optional sprite-sheet skin for travelling projectiles and one-shot
// impact bursts. The sheet is a horizontal strip of uniform cells; Draw()
// loops the strip during flight, DrawOnce() plays it a single time.
//
// Usage:
//   ProjectileSkin skin;
//   skin.Load("Warped shooting fx files/Warped shooting fx files/Assets/Pixelart/Bolt/spritesheet.png", 4);
//   if (skin.IsReady()) skin.Draw(pos, angleRad, size, WHITE, ageSeconds);
//
// Cells need not be square — the frame width is texture.width / frameCount
// and the sprite's LONGEST side is scaled to drawSize (aspect preserved).
// forwardDeg rotates the sprite so its authored forward axis matches the
// velocity angle (0 = sprite already faces +X).
//
// Ownership: the class owns its Texture2D (RAII unload); non-copyable.

#pragma once

#include "raylib.h"

// Horizontal-strip projectile skin: looping flight
// animation and one-shot impact playback.
class ProjectileSkin
{
private:
    Texture2D m_texture{};
    int       m_frameCount = 1;
    float     m_forwardDeg = 0.0f;
    bool      m_ready = false;

    // Tries "assets/<path>" then "../../assets/<path>" (editor vs exe dir).
    static bool TryLoadTexture(const char* relativePath, Texture2D& out);

    // Draws one strip frame centered at `center`, rotated to angleRad.
    void DrawFrame(int frame, Vector2 center, float angleRad,
                   float drawSize, Color tint) const;

public:
    ProjectileSkin() = default;
    ~ProjectileSkin();

    ProjectileSkin(const ProjectileSkin&) = delete;
    ProjectileSkin& operator=(const ProjectileSkin&) = delete;

    // Loads the strip; frameCount = number of uniform cells across the width.
    // Safe to call again — unloads the previous texture first.
    bool Load(const char* relativePath, int frameCount, float forwardDeg = 0.0f);

    bool IsReady() const { return m_ready; }

    // Looping flight animation: frame advances with ageSeconds at a fixed
    // rate and wraps — call every frame while the projectile travels.
    void Draw(Vector2 center, float angleRad, float drawSize, Color tint,
              float ageSeconds) const;

    // One-shot animation: progress01 in [0,1] maps across the whole strip
    // (0 = first frame, 1 = last). Used for impact bursts.
    void DrawOnce(Vector2 center, float angleRad, float drawSize,
                  Color tint, float progress01) const;
};
