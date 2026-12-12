// MagnetStone.h
// Purpose: Defines the MagnetStone class — the Final Boss reward pickup
// that grants a 10-second arena-wide stone attraction effect.
//
// The source asset (magnet.png, Foozle Void Pickups Pack) already has its
// background removed — real alpha, loaded untouched. The artwork sits
// off-center inside the frame, so the visible (non-transparent) pixel
// bounds are measured once at load: Draw() centers the ACTUAL artwork on
// the pickup position and Overlaps() tests that same visible center —
// the off-center source can never skew visuals or pickup behavior.
//
// Attributes:
// - position: World-space (x, y) of the stone's VISIBLE center.
// - lifetimeRemaining: Seconds before the stone expires (6s window).
//
// Methods:
// - Update(float dt): Ages the stone.
// - Draw(): Renders the keyed magnet sprite centered on position.
// - IsExpired(): True when lifetime reaches zero.
// - Overlaps(Vector2, float): Circle-vs-circle collection test.

#pragma once

#include "raylib.h"

// ----------------------------------------------------------------------------
// Magnet Stone Tuning
// ----------------------------------------------------------------------------
constexpr float MAGNET_STONE_LIFETIME = 6.0f;   // Seconds before expiry
constexpr float MAGNET_STONE_RADIUS   = 16.0f;  // Pickup radius (visible center)
constexpr float MAGNET_STONE_DRAW_SIZE = 40.0f; // World-space sprite size (~other stones' 48px)

// Final Boss reward pickup: 10s arena-wide stone
// attraction, visible-bounds-corrected sprite.
class MagnetStone
{
    friend class Game; // Game reads position for collection FX + overlap

private:
    Vector2 position;
    float   lifetimeRemaining;
    float   animTimer; // Drives the gentle pickup pulse

public:
    MagnetStone(Vector2 spawnPos);

    void Update(float deltaTime);
    void Draw() const;

    bool IsExpired() const;
    bool Overlaps(Vector2 otherPos, float otherRadius) const;
};
