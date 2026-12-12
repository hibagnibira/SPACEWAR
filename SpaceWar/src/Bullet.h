// Bullet.h
// Purpose: Defines the Bullet class representing projectiles fired by the
// player or by enemy spaceships.
//
// Attributes:
// - position: Current (x, y) position of the projectile.
// - velocity: Full velocity vector (shooting velocity + inherited player
//   movement velocity captured at fire time).
// - spawnPosition: Position where the bullet was created, used to measure
//   total travel distance.
// - lifetimeRemaining: Seconds left before the bullet expires.
// - distanceTraveled: Total distance covered so far in pixels.
// - damage: HP this projectile deals to an enemy on first contact.
// - sprite: Projectile spritesheet owned by Player (never unloaded here).
// - frame/frameTimer/frameCount: looping sprite animation state (dt-based).
//
// Methods:
// - Update(float deltaTime): Moves the projectile, ages timers, animates.
// - Draw(): Renders the weapon's projectile sprite, oriented to velocity.
// - IsExpired(): True when lifetime OR max travel distance is reached.
// - GetBounds(): Collision rectangle for enemy hit detection.

#pragma once

#include "raylib.h"

// ----------------------------------------------------------------------------
// Projectile Tuning Constants
// ----------------------------------------------------------------------------
constexpr float BULLET_SPEED = 900.0f;         // px/s — fast shot speed; tune after testing
constexpr float BULLET_LIFETIME = 3.0f;        // seconds before a missed bullet expires
constexpr float BULLET_MAX_DISTANCE = 3000.0f; // px of travel before a bullet expires
constexpr float BULLET_RADIUS = 4.0f;          // collision radius (unchanged by sprite)
constexpr float BULLET_CELL = 32.0f;           // projectile spritesheet cell size
constexpr float BULLET_ANIM_FPS = 14.0f;       // sprite animation speed

// Player/enemy projectile: travel, range expiry, sprite
// animation, and damage-on-contact data.
class Bullet
{
    // Grant Game direct access to private attributes (damage, position)
    // without exposing getters or setters — same pattern as Player.
    friend class Game;

private:
    Vector2 position;
    Vector2 velocity;
    float   speed; // |velocity|, computed once — velocity never changes
    Vector2 spawnPosition;
    float lifetimeRemaining;
    float distanceTraveled;
    float damage; // HP dealt to an enemy on first contact (per weapon)

    // Visual: borrowed spritesheet (owned by Player) + loop animation state
    const Texture2D* sprite;
    int   frame;
    int   frameCount;
    float frameTimer;

    // Orbit Splash exhaust trail (opt-in per projectile): three shrinking
    // gradient puffs trailing behind the bolt, flickering on a per-bullet
    // clock. Drawn before the sprite so the bolt always stays on top.
    bool  m_flameTrail;
    float m_trailTimer;
    float m_trailSeed;

public:
    Bullet(Vector2 spawnPos, Vector2 bulletVelocity,
           const Texture2D* projectileSprite, int projectileFrameCount,
           float bulletDamage, bool flameTrail = false);

    void Update(float deltaTime);
    void Draw() const;

    bool IsExpired() const;
    Rectangle GetBounds() const;

    // Marks the bullet for removal on the next expiry sweep (e.g. on hit)
    void Destroy();
};
