// EnemyShipVisual.h
// Purpose: Owns and renders a composed enemy ship sprite — animated engine
// exhaust strip + static hull — for one enemy variant.
//
// Texture ownership: this class is the sole owner of both Texture2D members;
// they are unloaded in the destructor and before any reload via Load().
// Non-copyable to prevent double-unload.
//
// Usage:
//   EnemyShipVisual visual;
//   visual.Load("assets/enemies/enemy 1/Base/PNGs/Fighter  Base.png",
//               "assets/enemies/enemy 1/Engine/PNGs/Fighter Engine.png");
//   if (visual.IsReady()) visual.Draw(pos, facingAngleRad, drawSize);
//
// The engine texture is a horizontal frame strip of square cells
// (cell size == texture height). The hull is a single square sprite.
// Both are assumed nose-up, matching the player sprite convention, so
// callers pass the facing angle in atan2 convention (0 = +X/right).
// Enemy shooting FX are not part of this visual — projectiles are drawn
// separately as independent world entities.

#pragma once

#include "raylib.h"
#include <vector>

// Hit feedback: a damaged-but-living enemy flashes white for this many
// seconds. Set via each enemy's NotifyHit() on a non-lethal
// player-projectile hit, decayed in Update, applied as a sprite tint in
// Draw — visual only, the hull always returns to WHITE afterwards.
constexpr float ENEMY_HIT_FLASH_DURATION = 0.15f; // seconds
constexpr Color  ENEMY_HIT_FLASH_TINT    = { 255, 255, 255, 255 }; // white

// Maps a flash fraction (1 at hit -> 0 after decay) to a sprite tint:
// WHITE at 0, the target flash color at 1. Shared by all enemy classes —
// every enemy flashes white on a player-projectile hit.
inline Color EnemyHitFlashTint(float flashFrac01, Color target = ENEMY_HIT_FLASH_TINT)
{
    if (flashFrac01 < 0.0f) flashFrac01 = 0.0f;
    if (flashFrac01 > 1.0f) flashFrac01 = 1.0f;
    return Color{
        static_cast<unsigned char>(255.0f + (target.r - 255.0f) * flashFrac01),
        static_cast<unsigned char>(255.0f + (target.g - 255.0f) * flashFrac01),
        static_cast<unsigned char>(255.0f + (target.b - 255.0f) * flashFrac01),
        255 };
}

// Composed enemy sprite owner: animated engine strip +
// static hull, sole owner of both textures.
class EnemyShipVisual
{
private:
    Texture2D m_hull{};
    Texture2D m_engine{};
    int       m_engineFrames = 0;  // engine strip frame count (cell = texture height)
    bool      m_ready = false;

    // Optional pod sprites: one shared texture drawn at several fixed
    // offsets on the hull (Torpedo Ship torpedo tubes). Pods slide toward
    // the nose (-y in sprite space) by m_podExtension * POD_SLIDE_PX —
    // the tube "opening" that plays before the ship fires.
    Texture2D       m_podTexture{};
    std::vector<Vector2> m_podOffsets; // pod centers, source px rel. hull center
    float           m_podExtension = 0.0f; // 0 = closed, 1 = fully extended

    // Tries "assets/<path>" then "../../assets/<path>" (editor vs exe dir).
    static bool TryLoadTexture(const char* relativePath, Texture2D& out);

public:
    EnemyShipVisual() = default;
    ~EnemyShipVisual();

    EnemyShipVisual(const EnemyShipVisual&) = delete;
    EnemyShipVisual& operator=(const EnemyShipVisual&) = delete;

    // Loads hull + engine textures. Safe to call again — unloads previous
    // textures first. Hull or engine failing leaves the visual not ready.
    void Load(const char* hullPath, const char* enginePath);

    // Loads one pod texture and registers `count` draw offsets (pod centers
    // in hull-source pixels relative to the hull image center). Returns
    // false and leaves pods empty when the texture fails — the ship still
    // renders normally without them.
    bool LoadPods(const char* relativePath, const Vector2* offsets, int count);

    // 0..1 slide amount for the pod opening animation (visual only).
    void SetPodExtension(float extension01);

    bool IsReady() const { return m_ready; }

    // Draws engine (animated, behind), hull, then extended pods on top,
    // rotated to face angleRad. tint multiplies every layer — WHITE is
    // the normal look; callers pass a flash tint for hit feedback.
    void Draw(Vector2 center, float angleRad, float drawSize,
              Color tint = WHITE) const;
};
