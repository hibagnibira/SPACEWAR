// SpaceBackground.cpp
// Purpose: Implements the hybrid infinite space backdrop for SPACEWAR.
// See SpaceBackground.h for the layer/parallax model.

#include "SpaceBackground.h"
#include "ChunkDecor.h"
#include <cmath>
#include <string>

namespace
{
    // Atlas source rectangles inside background4.png, padded around the
    // measured alpha bounding boxes of each planet / sparkle.
    // background4 layout (500x500 RGBA):
    //   Planet A 136x136 @ (45,227)  -> padded rect below
    //   Planet B 101x101 @ (19,29)
    //   Planet C  60x60  @ (268,297)
    //   Planet D  50x50  @ (296,115)
    //   Sparkle   25x25  @ (383,337) and siblings (same sprite reused)
    const Rectangle SRC_PLANET_A = { 37.0f, 219.0f, 152.0f, 152.0f };
    const Rectangle SRC_PLANET_B = { 11.0f,  21.0f, 117.0f, 117.0f };
    const Rectangle SRC_PLANET_C = { 260.0f, 289.0f, 76.0f,  76.0f  };
    const Rectangle SRC_PLANET_D = { 288.0f, 107.0f, 66.0f,  66.0f  };
    const Rectangle SRC_SPARKLE  = { 379.0f, 333.0f, 33.0f,  33.0f  };

    // Parallax factors: lower = farther away / slower apparent motion.
    constexpr float PARALLAX_ATMOSPHERE = 0.25f;
    constexpr float PARALLAX_SPARKLE   = 0.40f;
    // Fumes / nebulae (background2), planets and the galaxy use 1.0f =
    // locked to world space — fixed positions, camera-independent.

    // Decor layer passes — required render order is:
    // bg1 universe -> LAYER_FUMES (bg2) -> LAYER_GALAXY (bg5) ->
    // bg3 starfield + LAYER_BG3 clusters -> LAYER_BG4 -> gameplay.
    // Meteors draw after all decor, still behind gameplay.
    constexpr int LAYER_FUMES   = 0;
    constexpr int LAYER_GALAXY  = 1;
    constexpr int LAYER_BG3     = 2;
    constexpr int LAYER_BG4     = 3;

    // Tiled layer world-space tile sizes (500px textures).
    constexpr float TILE_ATMOSPHERE = 800.0f; // universe base clouds
    constexpr float TILE_STARS     = 500.0f; // native star sprites

    // Ambient drift velocities (world units / second). Extremely slow —
    // just enough to feel like travelling through space, never distracting.
    const Vector2 DRIFT_ATMOSPHERE = { 2.5f, 1.0f };
    const Vector2 DRIFT_STARS      = { 4.0f, 1.5f };  // single slow star layer

    // Shooting star tuning — frequent enough to be part of the atmosphere.
    constexpr float METEOR_PARALLAX    = 0.60f;  // mid-depth layer
    constexpr float METEOR_SPEED_MIN   = 1800.0f; // wu/s — fast streaks
    constexpr float METEOR_SPEED_MAX   = 2800.0f;
    constexpr float METEOR_LIFE_MIN    = 0.45f;  // seconds
    constexpr float METEOR_LIFE_MAX    = 0.85f;
    constexpr float METEOR_SPAWN_FIRST = 0.8f;   // first meteor appears quickly
    constexpr float METEOR_SPAWN_MIN   = 1.6f;   // then every ~1.6-3.4s
    constexpr float METEOR_SPAWN_MAX   = 3.4f;
    constexpr float METEOR_CHANCE_PAIR = 0.25f;  // odds a spawn is a pair
    constexpr float METEOR_TRAIL_MIN   = 0.10f;  // seconds of trail behind head
    constexpr float METEOR_TRAIL_MAX   = 0.18f;

    // --- Infinite-world chunk decor ---
    // Chunk edge length in world units. Each chunk independently rolls a
    // deterministic decor set from ChunkRand::Hash(cx, cy, salt), so a
    // revisited area always regenerates the identical sprites.
    constexpr float CHUNK_DECOR_SIZE = 4096.0f;

    // Decor kinds passed to DrawChunkDecor.
    constexpr int CHUNK_FUMES    = 0;
    constexpr int CHUNK_CLUSTERS = 1;
    constexpr int CHUNK_PLANETS  = 2;
    constexpr int CHUNK_SPARKLES = 3;

    // Elements never spawn within this radius of the original world
    // center — preserves the old "clear of the ship at spawn" rule.
    constexpr float CHUNK_SPAWN_CLEAR_X = 12000.0f;
    constexpr float CHUNK_SPAWN_CLEAR_Y =  9000.0f;
    constexpr float CHUNK_SPAWN_CLEAR_R =   800.0f;
}

// ----------------------------------------------------------------------------
// LoadTextureSafe
// Tries the path relative to the project root first (running the exe from
// the repo root), then relative to x64/Debug (Visual Studio default).
// ----------------------------------------------------------------------------
Texture2D SpaceBackground::LoadTextureSafe(const char* subdir, const char* fileName)
{
    std::string rootPath = std::string("assets/") + subdir + "/" + fileName;
    if (FileExists(rootPath.c_str()))
    {
        return LoadTexture(rootPath.c_str());
    }

    std::string debugPath = std::string("../../assets/") + subdir + "/" + fileName;
    return LoadTexture(debugPath.c_str());
}

// ----------------------------------------------------------------------------
// Constructor — loads the four assets once and places all decor elements.
// Positions are fractions of the world size so they stay proportional if
// the world dimensions ever change again.
// ----------------------------------------------------------------------------
SpaceBackground::SpaceBackground(int screenWidth, int screenHeight,
                                 float worldWidth, float worldHeight)
    : m_screenWidth(screenWidth)
    , m_screenHeight(screenHeight)
    , m_worldWidth(worldWidth)
    , m_worldHeight(worldHeight)
    , m_animTime(0.0f)
    , m_meteorTimer(METEOR_SPAWN_FIRST)
{
    m_atmosphere  = LoadTextureSafe("background", "background1.png");
    m_starLayer   = LoadTextureSafe("background", "background3.png");
    m_nebula      = LoadTextureSafe("background", "background2.png");
    m_planetSheet = LoadTextureSafe("background", "background4.png");
    m_galaxy      = LoadTextureSafe("background", "background5.png");
    // Slightly soft upscale for the pixel-art backdrop (no shader needed)
    SetTextureFilter(m_galaxy, TEXTURE_FILTER_BILINEAR);

    // Soften the galaxy and bake a radial alpha falloff into its texture so
    // it blends into the background with no hard edges. Done once at load:
    // GPU downsample->upsample through render textures (cheap blur), then a
    // single CPU alpha pass. Zero per-frame cost, no shader.
    if (m_galaxy.id != 0)
    {
        const int gw = m_galaxy.width;
        const int gh = m_galaxy.height;
        const Rectangle fullSrc = { 0.0f, 0.0f, static_cast<float>(gw),
                                    static_cast<float>(gh) };

        // 1. Downsample to 1/4, then upsample back — bilinear filtering on
        //    both passes produces a soft, natural blur.
        RenderTexture2D rtSmall = LoadRenderTexture(gw / 4, gh / 4);
        RenderTexture2D rtBig   = LoadRenderTexture(gw, gh);

        BeginTextureMode(rtSmall);
            ClearBackground({ 0, 0, 0, 0 });
            DrawTexturePro(m_galaxy, fullSrc,
                           { 0.0f, 0.0f, static_cast<float>(rtSmall.texture.width),
                             static_cast<float>(rtSmall.texture.height) },
                           { 0.0f, 0.0f }, 0.0f, WHITE);
        EndTextureMode();

        BeginTextureMode(rtBig);
            ClearBackground({ 0, 0, 0, 0 });
            // Render-texture sources are vertically flipped: negate height.
            DrawTexturePro(rtSmall.texture,
                           { 0.0f, 0.0f, static_cast<float>(rtSmall.texture.width),
                             -static_cast<float>(rtSmall.texture.height) },
                           { 0.0f, 0.0f, static_cast<float>(gw),
                             static_cast<float>(gh) },
                           { 0.0f, 0.0f }, 0.0f, WHITE);
        EndTextureMode();

        // 2. Pull the blurred result back and apply the edge fade.
        Image galaxyImg = LoadImageFromTexture(rtBig.texture);
        ImageFlipVertical(&galaxyImg); // RT readback is upside down

        const float cx = (gw - 1) * 0.5f;
        const float cy = (gh - 1) * 0.5f;
        const float maxR = std::sqrt(cx * cx + cy * cy);

        unsigned char* px = static_cast<unsigned char*>(galaxyImg.data);
        const int bpp = 4; // R8G8B8A8 — 4 bytes per pixel
        for (int y = 0; y < gh; ++y)
        {
            for (int x = 0; x < gw; ++x)
            {
                const float dx = (x - cx) / maxR;
                const float dy = (y - cy) / maxR;
                const float r = std::sqrt(dx * dx + dy * dy); // 0 center -> 1 edge

                // Fade starts at r=0.45, reaches 0 at r=1.0 (smoothstep) —
                // wider feather than before so edges melt into space.
                float fade = 1.0f;
                if (r > 0.45f)
                {
                    const float t = std::min(1.0f, (r - 0.45f) / 0.55f);
                    fade = 1.0f - t * t * (3.0f - 2.0f * t); // smoothstep
                }

                unsigned char& a = px[(y * gw + x) * bpp + 3];
                a = static_cast<unsigned char>(a * fade);
            }
        }
        UpdateTexture(m_galaxy, galaxyImg.data);

        UnloadImage(galaxyImg);
        UnloadRenderTexture(rtSmall);
        UnloadRenderTexture(rtBig);
    }

    // --- Fumes / nebulae, planets, sparkles, star clusters ---
    // INFINITE WORLD: these decor kinds are no longer scattered once at
    // init — they are generated deterministically per chunk around the
    // camera every frame (see DrawChunkDecor). Only the two pinned
    // galaxy landmarks below remain in m_decor permanently.

    // --- Distant galaxy (background5, whole 1254x1254 texture) ---
    // ONE permanent pinned landmark sharing the processed texture — the
    // position is the GalaxyField::PIN constant so Game's portal logic and
    // the procedural generator's exclusion zone can never disagree.
    // (The former world-center pin was a black-hole TEST placement and has
    // been removed; procedural galaxies now populate the whole world.)
    const Rectangle GALAXY_SRC = { 0.0f, 0.0f, 1254.0f, 1254.0f };
    m_decor.push_back({ &m_galaxy, GALAXY_SRC,
                        { GalaxyField::PIN_X, GalaxyField::PIN_Y },
                        600.0f, 245.0f, 1.0f, { 0.0f, 0.0f }, LAYER_GALAXY });

}

SpaceBackground::~SpaceBackground()
{
    UnloadTexture(m_atmosphere);
    UnloadTexture(m_starLayer);
    UnloadTexture(m_nebula);
    UnloadTexture(m_planetSheet);
    UnloadTexture(m_galaxy);
}

// ----------------------------------------------------------------------------
// SpawnMeteor
// Places a shooting star at a random point inside the visible view (in the
// meteor parallax layer space) with a randomized ~45-degree diagonal
// trajectory, speed, lifetime, trail length, and brightness.
// ----------------------------------------------------------------------------
void SpaceBackground::SpawnMeteor(const Camera2D& camera)
{
    const float halfViewW = (m_screenWidth * 0.5f) / camera.zoom;
    const float halfViewH = (m_screenHeight * 0.5f) / camera.zoom;
    const float centerLX = camera.target.x * METEOR_PARALLAX;
    const float centerLY = camera.target.y * METEOR_PARALLAX;

    const float rx = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
    const float ry = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;

    // Diagonal heading: one of four ~45-degree directions + jitter.
    const int quadrant = GetRandomValue(0, 3);
    const float baseAngle = quadrant * (PI / 2.0f) + PI / 4.0f;
    const float jitter = (static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f
                          - 0.5f) * 0.5f; // ±0.25 rad
    const float angle = baseAngle + jitter;

    const float speed = METEOR_SPEED_MIN +
        static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
        (METEOR_SPEED_MAX - METEOR_SPEED_MIN);

    Meteor meteor;
    meteor.pos = {
        centerLX + (rx * 2.0f - 1.0f) * (halfViewW + 100.0f),
        centerLY + (ry * 2.0f - 1.0f) * (halfViewH + 100.0f)
    };
    meteor.vel = { std::cos(angle) * speed, std::sin(angle) * speed };
    meteor.life = METEOR_LIFE_MIN +
        static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
        (METEOR_LIFE_MAX - METEOR_LIFE_MIN);
    meteor.maxLife = meteor.life;
    meteor.brightness = 0.75f +
        static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f * 0.25f;
    meteor.trailTime = METEOR_TRAIL_MIN +
        static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
        (METEOR_TRAIL_MAX - METEOR_TRAIL_MIN);
    meteor.size = 0.85f +
        static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f * 0.30f;
    m_meteors.push_back(meteor);
}

// ----------------------------------------------------------------------------
// DrawTiledLayer
// Covers the camera view with a repeating texture. The tile grid lives in
// "layer space" centered on camera.target * parallax; each tile is then
// drawn at layerPos + camera.target * (1 - parallax) inside world space,
// which produces the parallax offset on screen.
// ----------------------------------------------------------------------------
void SpaceBackground::Update(float dt, const Camera2D& camera)
{
    if (dt <= 0.0f)
    {
        return;
    }
    m_animTime += dt;

    // --- Shooting star spawning ---
    m_meteorTimer -= dt;
    if (m_meteorTimer <= 0.0f)
    {
        m_meteorTimer = METEOR_SPAWN_MIN +
            static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f *
            (METEOR_SPAWN_MAX - METEOR_SPAWN_MIN);

        SpawnMeteor(camera);

        // Occasionally two streaks cross at once — still rare enough to
        // avoid clutter (25% of spawns).
        if (static_cast<float>(GetRandomValue(0, 1000)) / 1000.0f
            < METEOR_CHANCE_PAIR)
        {
            SpawnMeteor(camera);
        }
    }

    // --- Meteor motion, expiry, and view culling ---
    const float halfViewW = (m_screenWidth * 0.5f) / camera.zoom;
    const float halfViewH = (m_screenHeight * 0.5f) / camera.zoom;
    const float centerLX = camera.target.x * METEOR_PARALLAX;
    const float centerLY = camera.target.y * METEOR_PARALLAX;
    const float margin = 300.0f;

    for (auto it = m_meteors.begin(); it != m_meteors.end(); )
    {
        it->pos.x += it->vel.x * dt;
        it->pos.y += it->vel.y * dt;
        it->life -= dt;

        const bool offView =
            it->pos.x < centerLX - halfViewW - margin ||
            it->pos.x > centerLX + halfViewW + margin ||
            it->pos.y < centerLY - halfViewH - margin ||
            it->pos.y > centerLY + halfViewH + margin;

        if (it->life <= 0.0f || offView)
        {
            it = m_meteors.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

void SpaceBackground::DrawTiledLayer(Texture2D texture, float tileWorldSize,
                                      float parallax, Vector2 drift,
                                      const Camera2D& camera,
                                      unsigned char alpha) const
{
    if (texture.id == 0 || tileWorldSize <= 0.0f)
    {
        return;
    }

    const float halfViewW = (m_screenWidth * 0.5f) / camera.zoom;
    const float halfViewH = (m_screenHeight * 0.5f) / camera.zoom;

    // Layer-space view center and the world-space draw offset for this layer.
    const float centerLX = camera.target.x * parallax;
    const float centerLY = camera.target.y * parallax;
    const float offsetX = camera.target.x * (1.0f - parallax);
    const float offsetY = camera.target.y * (1.0f - parallax);

    const float scale = tileWorldSize / static_cast<float>(texture.width);
    const Color tint = { 255, 255, 255, alpha };

    // Ambient drift: shifts the whole infinite tile grid — seamless by
    // construction since the pattern repeats forever in every direction.
    const float driftX = drift.x * m_animTime;
    const float driftY = drift.y * m_animTime;

    // Tiles are DRAWN at (lx + drift + offset), so the layer-space window
    // that lands on screen is centered at centerL - drift, NOT centerL.
    // m_animTime grows for the whole session: without this correction the
    // drawn grid slides away from the loop bounds and the layer visibly
    // erodes to the blue backdrop after a few minutes of play.
    const float viewCenterLX = centerLX - driftX;
    const float viewCenterLY = centerLY - driftY;

    const float startX = std::floor((viewCenterLX - halfViewW - tileWorldSize) / tileWorldSize)
                         * tileWorldSize;
    const float startY = std::floor((viewCenterLY - halfViewH - tileWorldSize) / tileWorldSize)
                         * tileWorldSize;
    const float endX = viewCenterLX + halfViewW + tileWorldSize;
    const float endY = viewCenterLY + halfViewH + tileWorldSize;

    for (float lx = startX; lx < endX; lx += tileWorldSize)
    {
        for (float ly = startY; ly < endY; ly += tileWorldSize)
        {
            DrawTextureEx(texture,
                          { lx + driftX + offsetX, ly + driftY + offsetY },
                          0.0f, scale, tint);
        }
    }
}

// ----------------------------------------------------------------------------
// DrawDecorLayer
// Draws every decor element assigned to the given layer pass, preserving
// m_decor order within the pass.
// ----------------------------------------------------------------------------
void SpaceBackground::DrawDecorLayer(const Camera2D& camera, int layer) const
{
    for (const DecorElement& elem : m_decor)
    {
        if (elem.layer != layer || elem.texture == nullptr || elem.texture->id == 0)
        {
            continue;
        }

        // drawPos = worldPos + camera.target * (1 - parallax) + drift * t
        const float drawX = elem.worldPos.x + camera.target.x * (1.0f - elem.parallax)
                            + elem.drift.x * m_animTime;
        const float drawY = elem.worldPos.y + camera.target.y * (1.0f - elem.parallax)
                            + elem.drift.y * m_animTime;

        const Rectangle dest = {
            drawX - elem.worldSize * 0.5f,
            drawY - elem.worldSize * 0.5f,
            elem.worldSize,
            elem.worldSize
        };
        const Color tint = { 255, 255, 255, static_cast<unsigned char>(elem.alpha) };

        DrawTexturePro(*elem.texture, elem.src, dest, { 0.0f, 0.0f }, 0.0f, tint);
    }
}

// ----------------------------------------------------------------------------
// Draw — required back-to-front order:
//   bg1 universe -> bg2 fumes -> bg5 galaxies -> bg3 starfield + clusters ->
//   bg4 planets -> shooting stars -> (gameplay drawn by Game).
// ----------------------------------------------------------------------------
void SpaceBackground::Draw(const Camera2D& camera) const
{
    // 1. Background 1: universe base — tiled cloud layer, slow parallax.
    DrawTiledLayer(m_atmosphere, TILE_ATMOSPHERE, PARALLAX_ATMOSPHERE,
                   DRIFT_ATMOSPHERE, camera);

    // 2. Background 2: fumes/nebulae — chunk-generated around the camera.
    DrawChunkDecor(camera, CHUNK_FUMES);

    // 3. Background 5: the two pinned galaxy landmarks (m_decor) plus
    //    every procedural galaxy in the explored chunks (same layer).
    DrawDecorLayer(camera, LAYER_GALAXY);
    DrawChunkGalaxies(camera);

    // 4. Background 3: ONE tiled star layer at far parallax — slow ambient
    //    drift keeps the depth motion. (A second same-texture layer was
    //    removed earlier: identical sprites at two parallax factors
    //    produced ghosted stars.)
    DrawTiledLayer(m_starLayer, TILE_STARS, 0.08f, DRIFT_STARS, camera);

    // 4b. Background 3 continued: scattered star-cluster sprites (chunks).
    DrawChunkDecor(camera, CHUNK_CLUSTERS);

    // 5. Background 4: planets then sparkles over the starfield (chunks).
    DrawChunkDecor(camera, CHUNK_PLANETS);
    DrawChunkDecor(camera, CHUNK_SPARKLES);

    // 6. Shooting stars: bright head + fading diagonal trail, drawn at
    //    the meteor parallax layer (mid-depth, behind all gameplay).
    for (const Meteor& meteor : m_meteors)
    {
        // Same parallax transform as decor elements.
        const float ox = camera.target.x * (1.0f - METEOR_PARALLAX);
        const float oy = camera.target.y * (1.0f - METEOR_PARALLAX);
        const Vector2 head = { meteor.pos.x + ox, meteor.pos.y + oy };

        // Tapered trail: three segments behind the head, each shorter,
        // thinner, and dimmer toward the tail — reads as a streak, not a laser.
        const float t = meteor.trailTime;
        const Vector2 tail = {
            meteor.pos.x - meteor.vel.x * t + ox,
            meteor.pos.y - meteor.vel.y * t + oy
        };
        const Vector2 mid1 = {
            meteor.pos.x - meteor.vel.x * t * 0.66f + ox,
            meteor.pos.y - meteor.vel.y * t * 0.66f + oy
        };
        const Vector2 mid2 = {
            meteor.pos.x - meteor.vel.x * t * 0.33f + ox,
            meteor.pos.y - meteor.vel.y * t * 0.33f + oy
        };

        // Fade out over the last ~0.12s of life.
        const float fade = std::min(1.0f, meteor.life / 0.12f) * meteor.brightness;
        const unsigned char aTail  = static_cast<unsigned char>( 60.0f * fade);
        const unsigned char aMid1  = static_cast<unsigned char>(120.0f * fade);
        const unsigned char aMid2  = static_cast<unsigned char>(190.0f * fade);
        const unsigned char aGlow  = static_cast<unsigned char>( 80.0f * fade);
        const unsigned char aHead  = static_cast<unsigned char>(240.0f * fade);
        const unsigned char aCore  = static_cast<unsigned char>(255.0f * fade);

        const float s = meteor.size;
        DrawLineEx(tail, mid1, 1.0f * s, Color{ 150, 190, 255, aTail });
        DrawLineEx(mid1, mid2, 1.6f * s, Color{ 175, 210, 255, aMid1 });
        DrawLineEx(mid2, head, 2.4f * s, Color{ 205, 228, 255, aMid2 });
        // Soft glow halo around the head, then the bright head + white core.
        DrawCircleV(head, 9.0f * s, Color{ 120, 165, 255, aGlow });
        DrawCircleV(head, 4.5f * s, Color{ 210, 230, 255, aHead });
        DrawCircleV(head, 1.8f * s, Color{ 255, 255, 255, aCore });
    }
}

// ----------------------------------------------------------------------------
// DrawGalaxyTravel
// Screen-space warp backdrop for the galaxy-transportation sequence: the
// existing distant-galaxy sprite swells from a small off-center swirl to
// fill the whole screen at peak coverage, then recedes to reveal the
// destination. cover is expected as 0 -> 1 -> 0 across the sequence.
// ----------------------------------------------------------------------------
void SpaceBackground::DrawGalaxyTravel(float cover) const
{
    if (cover <= 0.0f || m_galaxy.id == 0)
    {
        return;
    }

    const float cx = static_cast<float>(m_screenWidth) * 0.5f;
    const float cy = static_cast<float>(m_screenHeight) * 0.5f;

    // Grow factor: small bright swirl -> screen-filling disc -> recede.
    const float grow = 0.30f + cover * 3.2f;

    // Preserve the sprite's aspect ratio (galaxy is not necessarily square).
    const float texW = static_cast<float>(m_galaxy.width);
    const float texH = static_cast<float>(m_galaxy.height);
    const float longest = (texW > texH) ? texW : texH;
    const float scale = (static_cast<float>(m_screenHeight) * grow) / longest;
    const float dw = texW * scale;
    const float dh = texH * scale;

    const Rectangle src = { 0.0f, 0.0f, texW, texH };
    const Rectangle dest = { cx - dw * 0.5f, cy - dh * 0.5f, dw, dh };

    // Slow rotation sells the "travel" motion; alpha peaks at full cover.
    const unsigned char alpha = static_cast<unsigned char>(235.0f * cover);
    DrawTexturePro(m_galaxy, src, dest,
                   { dw * 0.5f, dh * 0.5f },
                   cover * 140.0f, Color{ 255, 255, 255, alpha });
}

// ----------------------------------------------------------------------------
// DrawChunkDecor
// Infinite-world decor: for the requested kind, walks every chunk that
// intersects the camera view (in that kind's anchor/parallax space) and
// draws the deterministically generated sprites. Counts and ranges match
// the densities the old one-time scatter used, scaled per 4096wu chunk.
// Elements are drawn immediately — nothing is stored, so there is no
// cleanup and no memory growth during exploration.
// ----------------------------------------------------------------------------
void SpaceBackground::DrawChunkDecor(const Camera2D& camera, int kind) const
{
    // Per-kind sprite parameters (same ranges as the old scatter).
    const Texture2D* tex = nullptr;
    Rectangle  srcs[4];
    int        srcCount = 1;
    float      sizeMin = 0.0f, sizeMax = 0.0f;
    float      alphaMin = 0.0f, alphaMax = 0.0f;
    float      parallax = 1.0f;
    int        countMin = 0, countMax = 0;   // inclusive roll range
    uint64_t   salt = 0;

    switch (kind)
    {
        case CHUNK_FUMES:
            tex = &m_nebula;
            srcs[0] = { 0.0f, 0.0f, 500.0f, 500.0f };
            sizeMin = 1100.0f; sizeMax = 1600.0f;
            alphaMin = 120.0f; alphaMax = 165.0f;
            countMin = 1; countMax = 2; salt = 11;
            break;
        case CHUNK_CLUSTERS:
            tex = &m_starLayer;
            srcs[0] = { 0.0f, 0.0f, 500.0f, 500.0f };
            sizeMin = 400.0f; sizeMax = 800.0f;
            alphaMin = 200.0f; alphaMax = 255.0f;
            countMin = 3; countMax = 3; salt = 22;
            break;
        case CHUNK_PLANETS:
            tex = &m_planetSheet;
            srcs[0] = SRC_PLANET_A; srcs[1] = SRC_PLANET_B;
            srcs[2] = SRC_PLANET_C; srcs[3] = SRC_PLANET_D;
            srcCount = 4;
            sizeMin = 260.0f; sizeMax = 560.0f;
            alphaMin = 205.0f; alphaMax = 235.0f;
            countMin = 3; countMax = 3; salt = 33;
            break;
        case CHUNK_SPARKLES:
            tex = &m_planetSheet;
            srcs[0] = SRC_SPARKLE;
            sizeMin = 60.0f; sizeMax = 95.0f;
            alphaMin = 255.0f; alphaMax = 255.0f;
            parallax = PARALLAX_SPARKLE;
            countMin = 3; countMax = 4; salt = 44;
            break;
        default:
            return;
    }

    if (tex == nullptr || tex->id == 0)
    {
        return;
    }

    // Visible region in ANCHOR space: a decor element at anchor pos draws
    // at pos + target*(1-parallax), so the anchors that land on screen are
    // centered on target*parallax. Margin covers the largest sprite plus
    // a buffer so nothing pops in at the screen edge.
    const float halfViewW = (m_screenWidth * 0.5f) / camera.zoom;
    const float halfViewH = (m_screenHeight * 0.5f) / camera.zoom;
    const float margin = halfViewW > halfViewH ? halfViewW : halfViewH;
    const float centerX = camera.target.x * parallax;
    const float centerY = camera.target.y * parallax;
    const float reach = margin + 2200.0f; // > largest decor radius (800)

    const int cx0 = static_cast<int>(std::floor((centerX - reach) / CHUNK_DECOR_SIZE));
    const int cx1 = static_cast<int>(std::floor((centerX + reach) / CHUNK_DECOR_SIZE));
    const int cy0 = static_cast<int>(std::floor((centerY - reach) / CHUNK_DECOR_SIZE));
    const int cy1 = static_cast<int>(std::floor((centerY + reach) / CHUNK_DECOR_SIZE));

    const float drawOffX = camera.target.x * (1.0f - parallax);
    const float drawOffY = camera.target.y * (1.0f - parallax);

    for (int cx = cx0; cx <= cx1; ++cx)
    {
        for (int cy = cy0; cy <= cy1; ++cy)
        {
            uint64_t rng = ChunkRand::Hash(cx, cy, salt);
            const int count = countMin + ChunkRand::Range(rng, countMax - countMin + 1);

            for (int i = 0; i < count; ++i)
            {
                const float ax = static_cast<float>(cx) * CHUNK_DECOR_SIZE +
                                 ChunkRand::Unit(rng) * CHUNK_DECOR_SIZE;
                const float ay = static_cast<float>(cy) * CHUNK_DECOR_SIZE +
                                 ChunkRand::Unit(rng) * CHUNK_DECOR_SIZE;

                // Keep the spawn area clear, same as the old scatter did.
                const float scx = ax - CHUNK_SPAWN_CLEAR_X;
                const float scy = ay - CHUNK_SPAWN_CLEAR_Y;
                if (scx * scx + scy * scy < CHUNK_SPAWN_CLEAR_R * CHUNK_SPAWN_CLEAR_R)
                {
                    continue;
                }

                const Rectangle& src = srcs[ChunkRand::Range(rng, srcCount)];
                const float size = sizeMin + ChunkRand::Unit(rng) * (sizeMax - sizeMin);
                const float alpha = alphaMin + ChunkRand::Unit(rng) * (alphaMax - alphaMin);
                const Color tint = { 255, 255, 255, static_cast<unsigned char>(alpha) };

                const float dx = ax + drawOffX - size * 0.5f;
                const float dy = ay + drawOffY - size * 0.5f;
                DrawTexturePro(*tex, src,
                               { dx, dy, size, size },
                               { 0.0f, 0.0f }, 0.0f, tint);
            }
        }
    }
}

// ----------------------------------------------------------------------------
// DrawChunkGalaxies
// Procedural galaxies: walks every GalaxyField cell intersecting the
// camera view (parallax 1.0 -> world space) and draws the deterministic
// galaxy sprite where one exists. Identical sprite/size/alpha/parallax as
// the two pinned landmarks; nothing is stored between frames.
// ----------------------------------------------------------------------------
void SpaceBackground::DrawChunkGalaxies(const Camera2D& camera) const
{
    if (m_galaxy.id == 0)
    {
        return;
    }

    constexpr float GALAXY_WORLD_SIZE = 600.0f;
    constexpr unsigned char GALAXY_ALPHA = 245;
    const Rectangle src = { 0.0f, 0.0f, 1254.0f, 1254.0f };
    const Color tint = { 255, 255, 255, GALAXY_ALPHA };

    // Galaxy centers are world-locked (parallax 1.0): visible cells are
    // those overlapping the camera view expanded by the sprite radius
    // plus a small pop-in margin.
    const float halfViewW = (m_screenWidth * 0.5f) / camera.zoom;
    const float halfViewH = (m_screenHeight * 0.5f) / camera.zoom;
    const float reach = (halfViewW > halfViewH ? halfViewW : halfViewH)
                        + GALAXY_WORLD_SIZE * 0.5f + 200.0f;

    const int64_t cx0 = GalaxyField::CellIndex(camera.target.x - reach);
    const int64_t cx1 = GalaxyField::CellIndex(camera.target.x + reach);
    const int64_t cy0 = GalaxyField::CellIndex(camera.target.y - reach);
    const int64_t cy1 = GalaxyField::CellIndex(camera.target.y + reach);

    for (int64_t cx = cx0; cx <= cx1; ++cx)
    {
        for (int64_t cy = cy0; cy <= cy1; ++cy)
        {
            float gx, gy;
            if (!GalaxyField::TryGetGalaxy(cx, cy, gx, gy))
            {
                continue;
            }
            DrawTexturePro(m_galaxy, src,
                           { gx - GALAXY_WORLD_SIZE * 0.5f,
                             gy - GALAXY_WORLD_SIZE * 0.5f,
                             GALAXY_WORLD_SIZE, GALAXY_WORLD_SIZE },
                           { 0.0f, 0.0f }, 0.0f, tint);
        }
    }
}

// ----------------------------------------------------------------------------
// DrawGalaxySprite
// Final Round reward pickup: the same galaxy sprite the procedural field
// uses, centered on an arbitrary world position at a caller-chosen size.
// ----------------------------------------------------------------------------
void SpaceBackground::DrawGalaxySprite(Vector2 worldPos, float worldSize) const
{
    if (m_galaxy.id == 0 || worldSize <= 0.0f)
    {
        return;
    }
    const Rectangle src = { 0.0f, 0.0f, 1254.0f, 1254.0f };
    const Rectangle dest = { worldPos.x - worldSize * 0.5f,
                             worldPos.y - worldSize * 0.5f,
                             worldSize, worldSize };
    DrawTexturePro(m_galaxy, src, dest, { 0.0f, 0.0f }, 0.0f,
                   Color{ 255, 255, 255, 245 });
}
