// TeleportGalaxy.cpp
// Purpose: Implements the methods declared in TeleportGalaxy.h.

#include "TeleportGalaxy.h"
#include <cmath>

TeleportGalaxy::TeleportGalaxy(Vector2 spawnPos)
    : position(spawnPos)
    , animTimer(0.0f)
{
}

void TeleportGalaxy::Update(float deltaTime)
{
    animTimer += deltaTime;
}

bool TeleportGalaxy::Overlaps(Vector2 otherPos, float otherRadius) const
{
    const float dx = position.x - otherPos.x;
    const float dy = position.y - otherPos.y;
    const float reach = TELEPORT_GALAXY_RADIUS + otherRadius;
    return (dx * dx + dy * dy) <= (reach * reach);
}
