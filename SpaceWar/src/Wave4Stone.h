// Wave4Stone.h
// Purpose: Defines the Wave4Stone class — a Wave-4 collectible pickup.
// Two kinds share one lifetime/collection contract:
//   DamageBooster — arena spawn, temporarily doubles weapon damage.
//   Energy        — enemy drop, adds one Energy Wave charge.
//
// Attributes:
// - position: World-space (x, y) of the stone.
// - lifetimeRemaining: Seconds before the stone expires.
// - kind: Which ability the stone feeds.
//
// Methods:
// - Update(float dt): Ages the stone.
// - Draw(): Renders the kind's pickup-sheet animation.
// - IsExpired(): True when lifetime reaches zero.
// - Overlaps(Vector2, float): Circle-vs-circle collection test.

#pragma once

#include "raylib.h"

// ----------------------------------------------------------------------------
// Wave-4 Stone Tuning
// ----------------------------------------------------------------------------
constexpr float W4_STONE_LIFETIME = 5.0f;   // Seconds before expiry
constexpr float W4_STONE_RADIUS   = 10.0f;  // Collision/draw radius

enum class Wave4StoneKind
{
    DamageBooster = 0, // arena spawn -> x2 weapon damage
    Energy        = 1  // enemy drop   -> +1 Energy Wave charge
};

// Wave-4 collectible: DamageBooster (arena) or Energy
// charge (enemy drop).
class Wave4Stone
{
    friend class Game; // Game reads kind/position for collection effects

private:
    Vector2        position;
    Wave4StoneKind kind;
    float          lifetimeRemaining;
    float          animTimer; // Drives the 15-frame pickup idle animation

public:
    Wave4Stone(Vector2 spawnPos, Wave4StoneKind stoneKind);

    void Update(float deltaTime);
    void Draw() const;

    bool IsExpired() const;
    bool Overlaps(Vector2 otherPos, float otherRadius) const;
};
