// SpaceBackground.h
// Purpose: Renders the hybrid infinite space backdrop behind all gameplay.
//
// Layers (back to front):
// - background1: universe base, tiled infinitely (slow parallax).
// - background2: fumes/nebula elements at fixed world positions.
// - background5: two distant galaxies at random world positions.
// - background3: tiled starfield + scattered star clusters (drifting).
// - background4: planets + decorative stars from the atlas.
//
// Parallax model: inside Game's BeginMode2D(m_camera), an element is drawn
// at  drawPos = elementPos + camera.target * (1 - parallaxFactor).
// factor 1.0 = normal world space, 0.0 = fixed on screen. Tiled layers use
// the same rule with their tile grid anchored in "layer space" at
// camera.target * parallaxFactor, giving seamless infinite coverage.
//
// The class owns its textures (loaded once, unloaded on destruction) and
// all decorative placements. It has no gameplay interaction.
//
// Attributes:
// - m_atmosphere, m_starLayer, m_nebula, m_planetSheet, m_galaxy: tex.
// - m_decor: fixed decorative sprites (fumes, planets, sparkles, galaxies).
// - m_screenWidth/m_screenHeight, m_worldWidth/m_worldHeight: layout data.
//
// Methods:
// - Draw(const Camera2D&): renders all layers; call INSIDE BeginMode2D.

#pragma once

#include "raylib.h"
#include <vector>

// Infinite parallax backdrop: tiled base/starfield plus
// fixed-position nebula, galaxies, planets, decor.
class SpaceBackground
{
private:
    Texture2D m_atmosphere;   // background1.png — universe base (tiled)
    Texture2D m_starLayer;    // background3.png — tiled star sprites
    Texture2D m_nebula;       // background2.png — fumes
    Texture2D m_planetSheet;  // background4.png — planets/stars atlas
    Texture2D m_galaxy;       // background5.png — distant galaxy sprite

    // One fixed decorative sprite: a source rect of an atlas texture placed
    // at a world position with a world-space size, alpha, and parallax.
    struct DecorElement
    {
        Texture2D* texture;   // atlas the source rect belongs to
        Rectangle  src;       // pixel rect inside the texture
        Vector2    worldPos;  // anchor point in world space
        float      worldSize; // drawn edge length in world units (square)
        float      alpha;     // 0-255 tint alpha
        float      parallax;  // 0.0 screen-fixed .. 1.0 world-locked
        Vector2    drift;     // wu/s ambient drift (0,0 = fixed, e.g. planets)
        int        layer = 0; // decor pass: fumes < galaxy < stars < bg4
    };
    std::vector<DecorElement> m_decor;

    int   m_screenWidth;
    int   m_screenHeight;
    float m_worldWidth;
    float m_worldHeight;
    float m_animTime; // accumulated seconds — drives ambient drift

    // Shooting stars: fast diagonal streaks, purely decorative.
    struct Meteor
    {
        Vector2 pos;       // layer-space position (parallax applied at draw)
        Vector2 vel;       // wu/s — fast diagonal trajectory
        float   life;      // seconds remaining
        float   maxLife;   // lifetime at spawn (for end-fade)
        float   brightness;// 0-1 alpha scale (randomized per meteor)
        float   trailTime; // seconds of travel behind the head (trail length)
        float   size;      // 0-1 scale on head/glow radii (per-meteor variety)
    };
    std::vector<Meteor> m_meteors;
    float m_meteorTimer; // seconds until the next shooting star spawns

    // Loads one texture, trying the run-from-root path first, then the
    // run-from-x64/Debug path (Visual Studio working directory).
    // subdir is relative to assets/ (e.g. "background", "planets/1x").
    static Texture2D LoadTextureSafe(const char* subdir, const char* fileName);

    // Spawns one shooting star at a random position inside the current
    // camera view with a randomized diagonal trajectory.
    void SpawnMeteor(const Camera2D& camera);

    // Draws a texture tiled over the whole camera view at the given
    // parallax factor, world-space tile size, and ambient drift (wu/s).
    // Covers the screen even outside world bounds (infinite backdrop).
    void DrawTiledLayer(Texture2D texture, float tileWorldSize,
                        float parallax, Vector2 drift,
                        const Camera2D& camera, unsigned char alpha = 255) const;

    // Draws all decor elements belonging to one layer pass, in order.
    void DrawDecorLayer(const Camera2D& camera, int layer) const;

    // INFINITE WORLD: generates and draws one decor kind for every chunk
    // intersecting the camera view. Deterministic per chunk (ChunkRand),
    // so revisiting regenerates identical sprites with zero storage.
    // kind selects the sprite set: 0=fumes, 1=star clusters, 2=planets,
    // 3=sparkles (mid-parallax).
    void DrawChunkDecor(const Camera2D& camera, int kind) const;

    // INFINITE WORLD: draws every procedural galaxy (GalaxyField cells)
    // intersecting the camera view — same sprite/size/parallax as the two
    // pinned landmarks. Deterministic, nothing stored.
    void DrawChunkGalaxies(const Camera2D& camera) const;

public:
    SpaceBackground(int screenWidth, int screenHeight,
                    float worldWidth, float worldHeight);
    ~SpaceBackground();

    // Advances ambient animation time and updates shooting stars.
    // Call once per frame with dt and the current camera (used to spawn
    // meteors inside the visible view).
    void Update(float dt, const Camera2D& camera);

    // Renders atmosphere -> star layer -> meteors -> nebulae -> planets.
    // MUST be called between BeginMode2D/EndMode2D.
    void Draw(const Camera2D& camera) const;

    // Galaxy travel warp (screen space — call OUTSIDE BeginMode2D).
    // Draws the distant-galaxy sprite growing from a small swirl to
    // screen-filling and back. cover is 0->1->0 across the sequence.
    void DrawGalaxyTravel(float cover) const;

    // Final Round reward pickup: draws the same galaxy sprite centered
    // on an arbitrary world position (call INSIDE BeginMode2D). Used by
    // the Teleport Galaxy reward so the pickup matches the procedural
    // galaxies exactly.
    void DrawGalaxySprite(Vector2 worldPos, float worldSize) const;
};
