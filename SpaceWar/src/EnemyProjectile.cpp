// EnemyProjectile.cpp
// Purpose: Implements projectile motion, expiry, and hit test.

#include "EnemyProjectile.h"
#include "Player.h"
#include "ProjectileSkin.h"
#include <algorithm>
#include <cmath>

EnemyProjectile::EnemyProjectile(Vector2 spawnPos, Vector2 projVelocity, Color color,
                                 float damage, const ProjectileSkin* skin,
                                 const ProjectileSkin* impactSkin, bool bossShot)
    : position(spawnPos)
    , velocity(projVelocity)
    , speed(std::hypot(projVelocity.x, projVelocity.y))
    , spawnPosition(spawnPos)
    , lifetimeRemaining(ENEMY_PROJ_LIFETIME)
    , distanceTraveled(0.0f)
    , m_color(color)
    , m_damage(damage)
    , m_skin(skin)
    , m_impactSkin(impactSkin)
    , m_bossShot(bossShot)
{
}

void EnemyProjectile::Update(float dt, float worldWidth, float worldHeight)
{
    if (dt <= 0.0f) return;

    position.x += velocity.x * dt;
    position.y += velocity.y * dt;

    lifetimeRemaining -= dt;

    const float step = speed * dt;
    distanceTraveled += step;

    // Shots that leave the (symmetric, effectively infinite) world are done —
    // worldWidth/worldHeight are half-extents centered on the origin.
    if (position.x < -worldWidth || position.x > worldWidth ||
        position.y < -worldHeight || position.y > worldHeight)
    {
        lifetimeRemaining = 0.0f;
    }
}

void EnemyProjectile::Draw() const
{
    // Travelling sprite: the strip animates continuously for the whole
    // flight (frame advances with age, loops until hit/expiry). Oriented
    // along velocity; aspect preserved inside ProjectileSkin::Draw.
    if (m_skin != nullptr && m_skin->IsReady())
    {
        const float angle = std::atan2(velocity.y, velocity.x);
        const float age = ENEMY_PROJ_LIFETIME - lifetimeRemaining;
        m_skin->Draw(position, angle, ENEMY_PROJ_SPRITE_SIZE, WHITE, age);
        return;
    }

    // Placeholder fallback: a plain colored circle with a small bright core.
    DrawCircleV(position, ENEMY_PROJ_RADIUS, m_color);
    DrawCircleV(position, ENEMY_PROJ_RADIUS * 0.45f, Fade(WHITE, 220));
}

bool EnemyProjectile::IsExpired() const
{
    return lifetimeRemaining <= 0.0f || distanceTraveled >= ENEMY_PROJ_MAX_DISTANCE;
}

void EnemyProjectile::Destroy()
{
    lifetimeRemaining = 0.0f; // removed by Game's expiry sweep
}

void EnemyProjectile::ApplyToPlayer(Player& player, PlayerShieldKind* blockedBy) const
{
    // All active shields are consulted via the player's single shield
    // query: the stone bubble blocks every direction, the E-shield and
    // boost shield block their covered arcs. The projectile is still
    // destroyed by Game's hit sweep either way.
    const PlayerShieldKind kind = player.IdentifyBlockingShield(velocity);
    if (kind == PlayerShieldKind::None)
    {
        player.TakeDamage(m_damage);
        return;
    }
    if (blockedBy != nullptr)
    {
        *blockedBy = kind;
    }
}

Vector2 EnemyProjectile::ContactPointOnShip(Vector2 shipCenter, float shipRadius) const
{
    // Point on the ship's collision circle facing the projectile — the
    // spot where the shot visually meets the hull/shield surface.
    const float dx = position.x - shipCenter.x;
    const float dy = position.y - shipCenter.y;
    const float len = std::hypot(dx, dy);
    if (len < 0.001f)
    {
        return shipCenter;
    }
    return { shipCenter.x + (dx / len) * shipRadius,
             shipCenter.y + (dy / len) * shipRadius };
}

bool EnemyProjectile::Touches(Vector2 otherPos, float otherRadius) const
{
    const float dx = position.x - otherPos.x;
    const float dy = position.y - otherPos.y;
    const float reach = ENEMY_PROJ_RADIUS + otherRadius;
    return (dx * dx + dy * dy) <= (reach * reach);
}
