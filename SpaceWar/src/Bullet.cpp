// Bullet.cpp
// Purpose: Implements the methods declared in Bullet.h.
//
// This file contains projectile movement, lifetime/distance expiry,
// placeholder rendering, and collision bounds for future enemy integration.

#include "Bullet.h"
#include <cmath>

Bullet::Bullet(Vector2 spawnPos, Vector2 bulletVelocity,
               const Texture2D* projectileSprite, int projectileFrameCount,
               float bulletDamage, bool flameTrail)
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
    , m_flameTrail(flameTrail)
    , m_trailTimer(0.0f)
    , m_trailSeed(static_cast<float>(GetRandomValue(0, 628)) / 100.0f)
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

    // Orbit Splash trail clock (only trails pay the cost)
    if (m_flameTrail)
    {
        m_trailTimer += deltaTime;
    }
}

void Bullet::Draw() const
{
    // Orbit Splash exhaust: three shrinking gradient puffs trailing
    // behind the bolt along its velocity axis, flickering on the
    // per-bullet clock so the flames never pulse in sync. Drawn first so
    // the projectile sprite always renders on top of its own trail.
    if (m_flameTrail && speed > 0.0001f)
    {
        const float invSpeed = 1.0f / speed;
        const float backX = -velocity.x * invSpeed;
        const float backY = -velocity.y * invSpeed;
        const float flick = 0.7f + 0.3f *
            std::sin(m_trailTimer * 34.0f + m_trailSeed);
        for (int i = 0; i < 3; ++i)
        {
            const float dist = 9.0f + i * 8.0f;
            const float radius = (6.5f - i * 1.7f) * flick;
            const Color hot = (i == 0)
                ? Color{ 255, 205, 95, 200 }
                : (i == 1 ? Color{ 255, 140, 45, 140 }
                          : Color{ 215, 75, 20, 95 });
            DrawCircleGradient(
                { position.x + backX * dist, position.y + backY * dist },
                radius, hot, Color{ 0, 0, 0, 0 });
        }
    }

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
