// TeleportGalaxy.h
// Purpose: Defines the TeleportGalaxy class — the Final Boss reward
// pickup that appears once when the boss drops to 25% HP and teleports
// the player to the boss's far side on collection.
//
// The entity owns only its world state (position + animation clock);
// Game renders it through SpaceBackground's galaxy sprite so the pickup
// looks identical to the universe's procedural galaxies.
//
// Attributes:
// - position: World-space (x, y) of the galaxy center.
// - animTimer: Drives the slow visual pulse.
//
// Methods:
// - Update(float dt): Advances the animation clock.
// - Overlaps(Vector2, float): Circle-vs-circle collection test.

#pragma once

#include "raylib.h"

// ----------------------------------------------------------------------------
// Teleport Galaxy Tuning
// ----------------------------------------------------------------------------
constexpr float TELEPORT_GALAXY_RADIUS = 40.0f;  // Pickup radius — the black-hole core only; the sprite's spiral arms/edges never trigger it
constexpr float TELEPORT_GALAXY_SIZE   = 520.0f;  // World-space sprite size
constexpr float GALAXY_HP_THRESHOLD   = 0.25f;   // boss HP fraction that spawns it

// Boss-reward pickup: appears at 25% boss HP, teleports
// the player on collection.
class TeleportGalaxy
{
    friend class Game; // Game reads position/animTimer for draw + overlap

private:
    Vector2 position;
    float   animTimer;

public:
    explicit TeleportGalaxy(Vector2 spawnPos);

    void Update(float deltaTime);

    bool Overlaps(Vector2 otherPos, float otherRadius) const;
};
