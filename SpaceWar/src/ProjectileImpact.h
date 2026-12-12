// ProjectileImpact.h
// Purpose: One-shot impact burst played at the point where an enemy
// projectile meets the player (or shield). The strip plays once over
// PROJECTILE_IMPACT_DURATION and the entity removes itself afterwards.
//
// The ProjectileSkin texture is owned by Game — this class holds a
// non-owning pointer, same pattern as EnemyProjectile.

#pragma once

#include "raylib.h"

class ProjectileSkin;

// ----------------------------------------------------------------------------
// Projectile Impact Tuning
// ----------------------------------------------------------------------------
constexpr float PROJECTILE_IMPACT_DURATION = 0.5f;  // seconds — one strip pass
constexpr float PROJECTILE_IMPACT_SPRITE_SIZE = 42.0f; // longest side (px)

// One-shot impact burst at projectile/player contact;
// non-owning skin pointer like EnemyProjectile.
class ProjectileImpact
{
private:
    Vector2 m_position;
    float   m_timer;        // seconds remaining (counts down to removal)
    const ProjectileSkin* m_skin; // non-owning; owned by Game

public:
    ProjectileImpact(Vector2 pos, const ProjectileSkin* skin);

    void Update(float dt);
    void Draw() const;

    bool IsFinished() const { return m_timer <= 0.0f; }
};
