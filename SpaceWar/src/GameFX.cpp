// ============================================================================
// File: GameFX.cpp
// Description: Visual-effects methods of the Game class — healing-stone
//              collection FX, shield impact FX, heal glow, aiming reticle.
//              Split from Game.cpp; all state remains private in Game.h.
// ============================================================================

#include "Game.h"
#include <algorithm>
#include <cmath>

// ----------------------------------------------------------------------------
// Healing-stone collection FX (visual only — no gameplay effect)
// ----------------------------------------------------------------------------
constexpr int   COLLECT_PARTICLE_COUNT  = 14;    // gold/cyan motes per pickup
constexpr float COLLECT_PARTICLE_LIFE   = 0.60f; // seconds to reach the ship
constexpr float COLLECT_PARTICLE_SPEED  = 520.0f;// homing speed, world px/s
constexpr float COLLECT_BURST_DURATION  = 0.38f; // expanding ring lifetime
constexpr float COLLECT_FLASH_TIME     = 0.12f; // bright core phase of burst
constexpr float HEAL_GLOW_DURATION      = 1.2f;  // yellow glow around player

// ----------------------------------------------------------------------------
// Shield impact FX (visual only — projectiles already disappear on block)
// ----------------------------------------------------------------------------
constexpr float SHIELD_IMPACT_DURATION    = 0.30f; // flash + ripple lifetime
constexpr float SHIELD_IMPACT_FLASH_TIME  = 0.12f; // bright flash portion
constexpr float SHIELD_IMPACT_MAX_RADIUS  = 36.0f; // ripple end radius, px

// ----------------------------------------------------------------------------
// Healing-stone collection FX
// ----------------------------------------------------------------------------

void Game::SpawnStoneCollectEffect(Vector2 pos)
{
    // One burst ring at the exact collection point.
    m_collectBursts.push_back({ pos, 0.0f });

    // Gold + cyan motes flung outward, then homing onto the player.
    for (int i = 0; i < COLLECT_PARTICLE_COUNT; ++i)
    {
        const float angle = static_cast<float>(GetRandomValue(0, 628)) / 100.0f;
        const float speed = 140.0f + static_cast<float>(GetRandomValue(0, 140));
        const bool gold = (i % 3) != 2; // ~2 gold : 1 cyan mix
        CollectParticle p;
        p.position = pos;
        p.velocity = { std::cos(angle) * speed, std::sin(angle) * speed };
        p.life = COLLECT_PARTICLE_LIFE * (0.8f + static_cast<float>(GetRandomValue(0, 40)) / 100.0f);
        p.maxLife = p.life;
        p.color = gold ? Color{ 255, 205, 90, 255 }  // warm gold
                       : Color{ 110, 225, 255, 255 }; // cool cyan
        m_collectParticles.push_back(p);
    }

    // Brief yellow glow communicates the health restoration on the ship.
    m_healGlowTimer = HEAL_GLOW_DURATION;
}

void Game::UpdateCollectEffects(float dt)
{
    const Vector2 target = m_player.m_position;

    // Homing particles: velocity eases toward the player each frame, so
    // they arc smoothly in rather than snapping to a straight line.
    for (auto it = m_collectParticles.begin(); it != m_collectParticles.end(); )
    {
        it->life -= dt;
        const float dx = target.x - it->position.x;
        const float dy = target.y - it->position.y;
        const float dist = std::hypot(dx, dy);

        if (it->life <= 0.0f || dist < 10.0f)
        {
            it = m_collectParticles.erase(it);
            continue;
        }

        const Vector2 desired = { (dx / dist) * COLLECT_PARTICLE_SPEED,
                                  (dy / dist) * COLLECT_PARTICLE_SPEED };
        const float k = std::min(1.0f, 9.0f * dt); // exponential-ish ease
        it->velocity.x += (desired.x - it->velocity.x) * k;
        it->velocity.y += (desired.y - it->velocity.y) * k;
        it->position.x += it->velocity.x * dt;
        it->position.y += it->velocity.y * dt;
        ++it;
    }

    for (auto it = m_collectBursts.begin(); it != m_collectBursts.end(); )
    {
        it->timer += dt;
        if (it->timer >= COLLECT_BURST_DURATION)
        {
            it = m_collectBursts.erase(it);
        }
        else
        {
            ++it;
        }
    }

    if (m_healGlowTimer > 0.0f)
    {
        m_healGlowTimer -= dt;
        if (m_healGlowTimer < 0.0f) m_healGlowTimer = 0.0f;
    }
}

void Game::UpdateShieldImpacts(float dt)
{
    for (auto it = m_shieldImpacts.begin(); it != m_shieldImpacts.end(); )
    {
        it->timer += dt;
        if (it->timer >= SHIELD_IMPACT_DURATION)
        {
            it = m_shieldImpacts.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

// ----------------------------------------------------------------------------
// DrawReticle
// Minimalist cyan crosshair in screen space, glued to the cursor. Four
// separated thin lines with a clear center; alpha breathes subtly while
// continuous fire is toggled on. Drawn over the world but under GAME OVER.
// ----------------------------------------------------------------------------
void Game::DrawReticle() const
{
    const Vector2 m = GetMousePosition();

    // Restrained sci-fi cyan; slightly brighter while shooting.
    float alpha = 200.0f;
    if (m_player.m_isShooting)
    {
        alpha *= 0.8f + 0.2f * static_cast<float>(std::sin(GetTime() * 10.0));
    }
    const Color reticleColor = { 90, 225, 255,
                                 static_cast<unsigned char>(alpha) };

    constexpr float GAP   = 6.0f;  // clear center so the target stays visible
    constexpr float LEN   = 9.0f;  // line reach from the gap edge
    constexpr float THICK = 2.0f;  // pixel-friendly thin stroke

    DrawLineEx({ m.x, m.y - GAP - LEN }, { m.x, m.y - GAP }, THICK, reticleColor);
    DrawLineEx({ m.x, m.y + GAP },     { m.x, m.y + GAP + LEN }, THICK, reticleColor);
    DrawLineEx({ m.x - GAP - LEN, m.y }, { m.x - GAP, m.y }, THICK, reticleColor);
    DrawLineEx({ m.x + GAP, m.y },     { m.x + GAP + LEN, m.y }, THICK, reticleColor);
}

// ----------------------------------------------------------------------------
// DrawHealGlow
// Soft golden bloom + ring around the ship after a pickup. Drawn BEFORE
// m_player.Draw() by Game::Draw so the hull always renders on top.
// ----------------------------------------------------------------------------
void Game::DrawHealGlow() const
{
    if (m_healGlowTimer > 0.0f)
    {
        const float t = 1.0f - (m_healGlowTimer / HEAL_GLOW_DURATION); // 0->1
        const float pulse = 0.75f + 0.25f * std::sin(t * 12.0f);
        const float fade = (1.0f - t) * pulse;
        const unsigned char bloomA = static_cast<unsigned char>(26.0f * fade);
        const unsigned char ringA  = static_cast<unsigned char>(90.0f * fade);
        if (bloomA > 0)
        {
            DrawCircleV(m_player.m_position, 64.0f, Color{ 255, 205, 80, bloomA });
            DrawCircleLinesEx(m_player.m_position, 52.0f, 5.0f,
                              Color{ 255, 215, 110, ringA });
        }
    }
}

// ----------------------------------------------------------------------------
// DrawCollectEffects
// Expanding gold bursts at pickup points + homing gold/cyan motes.
// ----------------------------------------------------------------------------
void Game::DrawCollectEffects() const
{
    for (const CollectBurst& burst : m_collectBursts)
    {
        const float t = burst.timer / COLLECT_BURST_DURATION; // 0->1

        // Bright golden core phase: quick filled flash + white-hot center
        // in the first COLLECT_FLASH_TIME seconds, then it hands off to
        // the expanding ring below.
        if (burst.timer < COLLECT_FLASH_TIME)
        {
            const float f = burst.timer / COLLECT_FLASH_TIME; // 1 -> 0
            const float fr = 1.0f - f;
            const unsigned char coreA = static_cast<unsigned char>(230.0f * f);
            DrawCircleV(burst.position, 12.0f + fr * 10.0f,
                        Color{ 255, 205, 90, coreA });
            DrawCircleV(burst.position, 5.0f,
                        Color{ 255, 244, 200,
                               static_cast<unsigned char>(200.0f * f) });
        }

        // Expanding golden ripple with a soft inner fill
        const float radius = 10.0f + t * 48.0f;
        const unsigned char alpha = static_cast<unsigned char>(220.0f * (1.0f - t));
        const unsigned char fillAlpha = static_cast<unsigned char>(alpha / 2);
        DrawCircleLinesV(burst.position, radius, Color{ 255, 205, 90, alpha });
        DrawCircleV(burst.position, radius * 0.55f, Color{ 255, 235, 160, fillAlpha });
    }
    for (const CollectParticle& p : m_collectParticles)
    {
        const float fade = p.life / p.maxLife; // 1 -> 0 over lifetime
        const unsigned char alpha = static_cast<unsigned char>(255.0f * fade * fade);
        const unsigned char haloAlpha = static_cast<unsigned char>(alpha / 3);
        const unsigned char streakAlpha = static_cast<unsigned char>(alpha / 2);
        // Soft glow halo + bright core reads as energy, not a plain dot
        DrawCircleV(p.position, 5.0f, Color{ p.color.r, p.color.g, p.color.b, haloAlpha });
        DrawCircleV(p.position, 2.6f, Color{ p.color.r, p.color.g, p.color.b, alpha });
        // Short motion streak opposite the velocity
        DrawLineEx({ p.position.x - p.velocity.x * 0.02f,
                     p.position.y - p.velocity.y * 0.02f },
                   p.position, 1.5f, Color{ p.color.r, p.color.g, p.color.b,
                                            streakAlpha });
    }
}

// ----------------------------------------------------------------------------
// DrawShieldImpacts
// Brief bright flash + expanding ripple per shield-blocked projectile.
// ----------------------------------------------------------------------------
void Game::DrawShieldImpacts() const
{
    for (const ShieldImpact& imp : m_shieldImpacts)
    {
        const float t = imp.timer / SHIELD_IMPACT_DURATION; // 0 -> 1

        // Flash: near-white-hot core inside the shield color, ~0.12s
        if (imp.timer < SHIELD_IMPACT_FLASH_TIME)
        {
            const float f = 1.0f - (imp.timer / SHIELD_IMPACT_FLASH_TIME);
            const unsigned char fa = static_cast<unsigned char>(235.0f * f);
            DrawCircleV(imp.position, 8.0f * f + 3.0f,
                        Color{ imp.color.r, imp.color.g, imp.color.b, fa });
            DrawCircleV(imp.position, 3.0f,
                        Color{ 255, 255, 255, static_cast<unsigned char>(200.0f * f) });
        }

        // Ripple: expands smoothly while alpha decays to zero
        const float radius = 6.0f + t * (SHIELD_IMPACT_MAX_RADIUS - 6.0f);
        const unsigned char ra = static_cast<unsigned char>(230.0f * (1.0f - t));
        DrawCircleLinesV(imp.position, radius,
                         Color{ imp.color.r, imp.color.g, imp.color.b, ra });
    }
}
