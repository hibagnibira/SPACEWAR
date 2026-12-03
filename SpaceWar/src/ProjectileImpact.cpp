// ProjectileImpact.cpp
// Purpose: Implements one-shot impact burst timing and drawing.
// See ProjectileImpact.h.

#include "ProjectileImpact.h"
#include "ProjectileSkin.h"

ProjectileImpact::ProjectileImpact(Vector2 pos, const ProjectileSkin* skin)
    : m_position(pos)
    , m_timer(PROJECTILE_IMPACT_DURATION)
    , m_skin(skin)
{
}

void ProjectileImpact::Update(float dt)
{
    if (dt <= 0.0f) return;
    m_timer -= dt;
    if (m_timer < 0.0f) m_timer = 0.0f;
}

void ProjectileImpact::Draw() const
{
    if (m_skin == nullptr || m_timer <= 0.0f) return;

    // progress runs 0 -> 1 across the burst's lifetime; DrawOnce maps it
    // onto the strip so all frames play exactly once, in order.
    const float progress =
        1.0f - (m_timer / PROJECTILE_IMPACT_DURATION);
    m_skin->DrawOnce(m_position, 0.0f, PROJECTILE_IMPACT_SPRITE_SIZE,
                     WHITE, progress);
}
