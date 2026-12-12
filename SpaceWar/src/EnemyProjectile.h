// EnemyProjectile.h
// Purpose: Projectile fired by enemy spaceships at the player.
//
// Fixed-trajectory shot (no homing). Visual = the assigned sprite-sheet
// strip animated continuously during flight; a plain circle is the
// fallback when no skin is available.
//
// Attributes:
// - position / velocity: world-space motion (px/s).
// - spawnPosition / distanceTraveled: travel bookkeeping for expiry.
// - lifetimeRemaining: seconds before the shot expires.
// - m_color: shot color / fallback tint.
// - m_skin / m_impactSkin: non-owning strip refs owned by Game.
//
// Methods:
// - Update(dt, worldW, worldH): move, expire on limits/world edge.
// - Draw(): travelling sprite or placeholder circle (world space).
// - Touches(): circle test vs the player ship.
// - IsExpired() / Destroy(): lifetime management for Game's sweep.

#pragma once

#include "raylib.h"
#include "Player.h" // PlayerShieldKind used in ApplyToPlayer signature

class ProjectileSkin; // forward declaration — visual skin, owned by Game

// ----------------------------------------------------------------------------
// Enemy Projectile Tuning
// ----------------------------------------------------------------------------
constexpr float ENEMY_PROJ_RADIUS        = 4.5f;   // projectile radius (hit test)
constexpr float ENEMY_PROJ_LIFETIME      = 2.5f;   // seconds before expiry
constexpr float ENEMY_PROJ_MAX_DISTANCE  = 1600.0f;// px of travel before expiry
constexpr float ENEMY_PROJ_SPRITE_SIZE   = 30.0f;  // longest side of flight sprite

// Enemy-fired shot: fixed trajectory, sprite-strip flight
// animation, travel expiry.
class EnemyProjectile
{
    // Grant Game access to m_impactSkin when spawning impact bursts.
    friend class Game;

private:
    Vector2 position;
    Vector2 velocity;
    float   speed; // |velocity|, computed once — velocity never changes
    Vector2 spawnPosition;
    float   lifetimeRemaining;
    float   distanceTraveled;
    Color   m_color;
    float   m_damage;     // health damage this shot deals on a player hit
    const ProjectileSkin* m_skin;        // flight strip (non-owning; null = circle)
    const ProjectileSkin* m_impactSkin;  // hit burst strip (non-owning; may be null)
    bool   m_bossShot;     // fired by the Final Round boss (hit FX differs)

public:
    EnemyProjectile(Vector2 spawnPos, Vector2 projVelocity, Color color,
                     float damage, const ProjectileSkin* skin = nullptr,
                     const ProjectileSkin* impactSkin = nullptr,
                     bool bossShot = false);

    void Update(float dt, float worldWidth, float worldHeight);
    void Draw() const;

    bool IsExpired() const;
    void Destroy();

    // Circle overlap test vs the player (no position getter needed)
    bool Touches(Vector2 otherPos, float otherRadius) const;

    // Applies this shot's damage through the player's damage path
    // (respects invulnerability/death rules inside Player::TakeDamage).
    // When a shield blocks the shot no damage is dealt; blockedBy (when
    // non-null) receives which shield layer stopped it for impact FX.
    void ApplyToPlayer(Player& player, PlayerShieldKind* blockedBy = nullptr) const;

    // World-space point where this shot meets the player's collision
    // circle — used to place the shield impact flash/ripple.
    Vector2 ContactPointOnShip(Vector2 shipCenter, float shipRadius) const;

    // True for Final Round boss projectiles — Game uses it to spawn the
    // Spark hit effect on player contact.
    bool IsBossShot() const { return m_bossShot; }
};
