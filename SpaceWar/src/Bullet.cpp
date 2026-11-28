// Bullet.cpp
// Purpose: Implements the methods declared in Bullet.h.
//
// This file contains projectile movement, lifetime/distance expiry,
// placeholder rendering, and collision bounds for future enemy integration.

#include "Bullet.h"
#include <cmath>

Bullet::Bullet(Vector2 spawnPos, Vector2 bulletVelocity,
               const Texture2D* projectileSprite, int projectileFrameCount,
               float bulletDamage)
    : position(spawnPos)
    , velocity(bulletVelocity)
    , speed(std::hypot(bulletVelocity.x, bulletVelocity.y))
    , spawnPosition(spawnPos)
    , lifetimeRemaining(BULLET_LIFETIME)
    , distanceTraveled(0.0f)
    , damage(bulletDamage)
    , sprite(projectileSprite)
    , frame(0)
    , frameCount(projectileFrameCount > 0 ? projectileFrameCount : 1)
    , frameTimer(0.0f)
{
}

void Bullet::Update(float deltaTime)
{
    position.x += velocity.x * deltaTime;
    position.y += velocity.y * deltaTime;

    lifetimeRemaining -= deltaTime;
    distanceTraveled += speed * deltaTime;

    // Loop the projectile sprite at BULLET_ANIM_FPS (dt-based, FPS-independent)
    frameTimer += deltaTime;
    const float frameTime = 1.0f / BULLET_ANIM_FPS;
    while (frameTimer >= frameTime)
    {
        frameTimer -= frameTime;
        frame = (frame + 1) % frameCount;
    }
}

void Bullet::Draw() const
{
    if (sprite == nullptr)
    {
        DrawCircleV(position, BULLET_RADIUS, Color{ 255, 220, 80, 255 });
        return;
    }

    // Sprite is nose-up like the hull: rotate by velocity angle + 90 deg so
    // the art's forward axis aligns with the projectile's travel direction.
    const float rotDeg = std::atan2(velocity.y, velocity.x) * RAD2DEG + 90.0f;
    const Rectangle src = { frame * BULLET_CELL, 0.0f, BULLET_CELL, BULLET_CELL };
    const Rectangle dest = { position.x, position.y, BULLET_CELL, BULLET_CELL };
    DrawTexturePro(*sprite, src, dest,
                   { BULLET_CELL * 0.5f, BULLET_CELL * 0.5f }, rotDeg, WHITE);
}

bool Bullet::IsExpired() const
{
    // Whichever limit is hit first removes the projectile
    return lifetimeRemaining <= 0.0f || distanceTraveled >= BULLET_MAX_DISTANCE;
}

Rectangle Bullet::GetBounds() const
{
    // Square bounds centered on the projectile, ready for future collision
    return Rectangle{ position.x - BULLET_RADIUS,
                      position.y - BULLET_RADIUS,
                      BULLET_RADIUS * 2.0f,
                      BULLET_RADIUS * 2.0f };
}

void Bullet::Destroy()
{
    // Force expiry so UpdateBullets removes it on the next sweep
    lifetimeRemaining = 0.0f;
}
