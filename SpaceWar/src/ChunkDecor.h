// ChunkDecor.h
// Purpose: Deterministic per-chunk random generation for the infinite world.
//          Every chunk coordinate + salt produces the SAME sequence forever,
//          so revisiting an area regenerates identical decor — no storage,
//          no drift, no duplicate-placement bookkeeping required.
//
// Usage:
//   uint64_t rng = ChunkRand::Hash(chunkX, chunkY, salt);
//   float u = ChunkRand::Unit(rng);   // [0,1)
//   int  n = ChunkRand::Range(rng, count);
//
// Header-only: no .cpp, no raylib dependency.

#pragma once

#include <cmath>
#include <cstdint>

namespace ChunkRand
{
    // Mixes chunk coordinates and a per-feature salt into a 64-bit seed.
    // Coordinates are signed (chunks exist at negative positions too).
    inline uint64_t Hash(int64_t cx, int64_t cy, uint64_t salt)
    {
        uint64_t h = static_cast<uint64_t>(cx) * 0x9E3779B97F4A7C15ull;
        h ^= static_cast<uint64_t>(cy) * 0xC2B2AE3D27D4EB4Full;
        h ^= salt * 0x165667B19E3779F9ull;
        h ^= h >> 30;
        h *= 0xBF58476D1CE4E5B9ull;
        h ^= h >> 27;
        h *= 0x94D049BB133111EBull;
        h ^= h >> 31;
        return h;
    }

    // Advances the stream and returns a float in [0,1).
    inline float Unit(uint64_t& state)
    {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<float>((state >> 11) & 0xFFFFFFFFull) /
               4294967296.0f;
    }

    // Integer in [0, n). n must be > 0.
    inline int Range(uint64_t& state, int n)
    {
        return static_cast<int>(Unit(state) * static_cast<float>(n));
    }
}

// ----------------------------------------------------------------------------
// GalaxyField — deterministic procedural galaxy placement for the infinite
// world. ONE galaxy max per cell; cell centers are inset from cell edges so
// neighbouring galaxies can never sit closer than 2*EDGE_MARGIN apart.
// SpaceBackground renders these; Game queries the same functions for
// black-hole portal checks and spawn keep-outs — single source of truth,
// so rendering and gameplay can never disagree about where galaxies are.
// ----------------------------------------------------------------------------
namespace GalaxyField
{
    // Cell edge length: 8192wu = 2x2 decor chunks (4096). Mean density is
    // CELL_PROB per cell -> ~1 galaxy per 8 chunks on average.
    constexpr double  CELL_SIZE      = 8192.0;
    constexpr float   CELL_PROB      = 0.5f;    // chance a cell holds a galaxy
    constexpr float   EDGE_MARGIN    = 2000.0f; // center keep-in from edges
    constexpr uint64_t SALT          = 0x6A2B1D4C9E7F3058ull;

    // Pinned landmark galaxy — must match SpaceBackground's m_decor entry
    // exactly (permanent, hand-placed, and functional). The former second
    // pin at world center was a black-hole TEST placement and has been
    // removed; only this distant landmark remains.
    constexpr float PIN_X = 21000.0f;  // worldCenter.x + 9000
    constexpr float PIN_Y =  5000.0f;  // worldCenter.y - 4000

    // A generated galaxy is suppressed inside this radius of the pin
    // (no duplicates crowding the landmark) and of the player spawn point.
    constexpr float PIN_CLEAR_RADIUS   = 6000.0f;
    constexpr float SPAWN_X            = 12000.0f;
    constexpr float SPAWN_Y            =  9000.0f;
    constexpr float SPAWN_CLEAR_RADIUS =  3000.0f;

    // True minimum spacing between any two galaxy centers. EDGE_MARGIN only
    // guarantees 2*EDGE_MARGIN across a shared cell edge; this check rejects
    // candidates that would land closer than MIN_GALAXY_SPACING to a
    // neighbouring cell's galaxy, so clusters cannot form. 8000wu >> the
    // 600wu sprite diameter — galaxies read as distinct landmarks.
    constexpr float MIN_GALAXY_SPACING = 8000.0f;

    // Signed cell index containing a world coordinate (floor division —
    // chunks exist at negative positions too).
    inline int64_t CellIndex(float v)
    {
        return static_cast<int64_t>(std::floor(v / CELL_SIZE));
    }

    // Raw per-cell roll: probability gate + hashed position inside the
    // cell's interior. NO suppression checks — callers layer those on.
    // Deterministic: same cell always yields the same result/position.
    inline bool RollGalaxy(int64_t cx, int64_t cy, float& outX, float& outY)
    {
        uint64_t rng = ChunkRand::Hash(cx, cy, SALT);
        if (ChunkRand::Unit(rng) >= CELL_PROB)
        {
            return false;
        }

        const double span = CELL_SIZE - 2.0 * EDGE_MARGIN;
        const double ox = static_cast<double>(cx) * CELL_SIZE + EDGE_MARGIN;
        const double oy = static_cast<double>(cy) * CELL_SIZE + EDGE_MARGIN;
        outX = static_cast<float>(ox + ChunkRand::Unit(rng) * span);
        outY = static_cast<float>(oy + ChunkRand::Unit(rng) * span);
        return true;
    }

    // Returns true and the galaxy center when cell (cx, cy) holds one.
    // Deterministic: same cell always yields the same result/position.
    // A candidate is rejected when it would sit closer than
    // MIN_GALAXY_SPACING to any of the 8 neighbouring cells' rolled
    // galaxies — neighbours beyond one cell can never be that close
    // (their centers are >= ~12k wu away by construction).
    inline bool TryGetGalaxy(int64_t cx, int64_t cy, float& outX, float& outY)
    {
        if (!RollGalaxy(cx, cy, outX, outY))
        {
            return false;
        }

        // Suppress near the pinned landmark and the spawn clearing.
        const float pdx = outX - PIN_X, pdy = outY - PIN_Y;
        const float spdx = outX - SPAWN_X, spdy = outY - SPAWN_Y;
        const float pinClearSq  = PIN_CLEAR_RADIUS * PIN_CLEAR_RADIUS;
        const float spawnClearSq = SPAWN_CLEAR_RADIUS * SPAWN_CLEAR_RADIUS;
        if (pdx * pdx + pdy * pdy < pinClearSq ||
            spdx * spdx + spdy * spdy < spawnClearSq)
        {
            return false;
        }

        // Minimum-spacing enforcement vs neighbouring cells. Uses the raw
        // RollGalaxy (unsuppressed) so clearance also holds around pins
        // and spawn — deterministic and side-effect free.
        const float spacingSq = MIN_GALAXY_SPACING * MIN_GALAXY_SPACING;
        for (int64_t dx = -1; dx <= 1; ++dx)
        {
            for (int64_t dy = -1; dy <= 1; ++dy)
            {
                if (dx == 0 && dy == 0)
                {
                    continue;
                }
                float nx, ny;
                if (!RollGalaxy(cx + dx, cy + dy, nx, ny))
                {
                    continue;
                }
                const float ddx = outX - nx, ddy = outY - ny;
                if (ddx * ddx + ddy * ddy < spacingSq)
                {
                    return false;
                }
            }
        }
        return true;
    }

    // True when a galaxy center (pinned or generated) lies within
    // `radius` of (x, y). Checks the point's own cell plus its 8
    // neighbours — robust for any radius, still only ~9 hash evals.
    // outX/outY receive the nearest matching center when found.
    inline bool GalaxyCenterNear(float x, float y, float radius,
                                 float& outX, float& outY)
    {
        const int64_t bx = CellIndex(x);
        const int64_t by = CellIndex(y);
        const float rSq = radius * radius;
        float bestSq = rSq;
        bool found = false;

        for (int64_t dx = -1; dx <= 1; ++dx)
        {
            for (int64_t dy = -1; dy <= 1; ++dy)
            {
                float gx, gy;
                if (!TryGetGalaxy(bx + dx, by + dy, gx, gy))
                {
                    continue;
                }
                const float ddx = gx - x, ddy = gy - y;
                const float dSq = ddx * ddx + ddy * ddy;
                if (dSq <= bestSq)
                {
                    bestSq = dSq;
                    outX = gx; outY = gy;
                    found = true;
                }
            }
        }

        // The pinned landmark is a portal too — always a candidate.
        const float ddx = PIN_X - x, ddy = PIN_Y - y;
        const float dSq = ddx * ddx + ddy * ddy;
        if (dSq <= bestSq)
        {
            bestSq = dSq;
            outX = PIN_X; outY = PIN_Y;
            found = true;
        }
        return found;
    }
}
