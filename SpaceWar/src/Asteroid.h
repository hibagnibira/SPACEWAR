// Asteroid.h
// Purpose: Defines the Asteroid class — an environmental hazard that drifts
// through the world, rotates slowly, damages the player on contact, and can
// be destroyed by player projectiles.
//
// Attributes:
// - position: World-space (x, y) of the asteroid center.
// - velocity: Drift vector (pixels per second), set by Game at spawn.
// - rotation / rotationSpeed: Spin state in radians / radians per second.
// - collisionRadius: Approximate circular hit radius for collisions.
// - health: Hit points; the asteroid is destroyed at 0.
// - sizeClass: Small / Medium / Large tuning bucket.
// - srcRect / drawScale / drawWidth / drawHeight: sprite region inside the
//   shared 512x512 asteroid sheet plus its world-space draw size.
//
// Methods:
// - Update(float dt): Moves and rotates the asteroid (frame-rate independent).
// - Draw(): Renders the rotating sprite from the shared sheet.
// - TakeDamage(float) / IsDestroyed(): projectile damage path.
// - Touches(Vector2, float) / DistanceTo(Vector2): collision queries.

#pragma once

#include "raylib.h"

// Size buckets drive health, collision radius, sprite pool, and rotation feel.
enum class AsteroidSizeClass { Small, Medium, Large };

// Environmental hazard: drifts, rotates, damages on contact,
// destroyed by projectiles.
class Asteroid
{
    // Grant Game direct access to position/sizeClass for debris FX and
    // culling — same friendship pattern as Player/Enemy, no getters.
    friend class Game;

private:
    Vector2 position;
    Vector2 velocity;
    float   rotation;        // radians
    float   rotationSpeed;   // radians per second (sign = direction)
    float   collisionRadius;
    float   health;
    AsteroidSizeClass sizeClass;

    Rectangle srcRect;   // region inside the shared asteroid sprite sheet
    float     drawScale; // world pixels per source pixel
    float     drawWidth;
    float     drawHeight;

    // Critical-health meteor rain marker: Game sets this on rocks spawned
    // by the rain event so it can emit flame particles for them. Gameplay
    // (movement, collisions, damage) is identical to field asteroids.
    bool isMeteor;

    // Edge latch for the shielded-contact "stone touching" sound: set while
    // the rock overlaps the player under an active shield so the one-shot
    // sound fires once per contact, not every frame. Game-owned via friend.
    bool m_contactSoundLatch;

    // Picks a sprite variant for the size class and derives draw scale,
    // collision radius, health, and a randomized spin from class tuning.
    void InitFromClass(AsteroidSizeClass cls);

public:
    Asteroid();
    Asteroid(Vector2 spawnPos, Vector2 driftVelocity, AsteroidSizeClass cls,
             bool meteor = false);

    void Update(float deltaTime);
    void Draw() const;

    // Collision radius for a size class — used by Game for spawn separation
    // before an Asteroid instance exists. Centralizes class tuning here.
    static float RadiusForClass(AsteroidSizeClass cls);

    // Projectile damage entry point (same pattern as Enemy::TakeDamage)
    void TakeDamage(float damageAmount);
    bool IsDestroyed() const;

    // Circle-vs-circle tests used by Game for player/bullet collisions
    bool Touches(Vector2 otherPos, float otherRadius) const;
    float DistanceTo(Vector2 worldPos) const;
};
