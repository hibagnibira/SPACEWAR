// Boss.cpp
// Purpose: Final Round boss — Dreadnought hull + engine visual, animated
// shield strip, slow dramatic death strip, shield-first damage intake,
// protected-zone push-out, and radial attack scheduling.
//
// The boss never rotates (fixed upright sprite), never targets the
// player, and its attack pacing only depends on remaining health
// fraction — volleys are queued here and spawned by Game.

#include "Boss.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
    // Attack pacing curves: every value is interpolated smoothly between
    // its full-HP and last-stand endpoints by HealthFraction().
    constexpr float ATTACK_INTERVAL_MAX = 2.3f;  // s between volleys, fresh boss
    constexpr float ATTACK_INTERVAL_MIN = 0.85f; // s between volleys, near death
    constexpr float PROJ_SPEED_MAX      = 210.0f;// px/s, fresh boss
    constexpr float PROJ_SPEED_MIN      = 390.0f;// px/s, near death
    constexpr int   PULSE_COUNT_MAX     = 9;     // fan projectiles, fresh
    constexpr int   PULSE_COUNT_MIN     = 14;    // fan projectiles, near death
    constexpr float PULSE_ARC           = 3.6f;  // fan width in radians (~206 deg)
    constexpr int   RING_COUNT_MAX      = 14;    // full-circle projectiles, fresh
    constexpr int   RING_COUNT_MIN      = 26;    // full-circle projectiles, near death

    // Protected-zone push: the ship is displaced gently — a soft
    // exponential ease, never a hard teleport.
    constexpr float ZONE_PUSH_SPEED     = 260.0f;// px/s max push rate

    // Hover: the boss floats this far above the player's position.
    constexpr float HOVER_OFFSET_Y      = -380.0f;
    // Combat drift: how fast the boss chases its hover point (px/s).
    // Deliberately tiny — it should read as floating, not hunting.
    constexpr float DRIFT_SPEED         = 42.0f;
    // Gentle bob so the hull never looks glued to a point.
    constexpr float BOB_AMPLITUDE       = 14.0f;
    constexpr float BOB_RATE            = 0.9f;

    // Death strip playback: frames 3..end of the 12-frame sheet, spread
    // over DEATH_DURATION — noticeably slower than a normal enemy pop.
    constexpr int   DEATH_START_FRAME   = 3;
    constexpr float DEATH_FPS           = 3.0f;  // strip frames per second

    // Shield strip playback while the bubble is up.
    constexpr float SHIELD_FPS          = 10.0f;

    // Hull hit flash (white) — same convention as EnemyShipVisual users.
    constexpr float HIT_FLASH_DURATION  = 0.15f;
}

Boss::Boss()
    : m_position{ 0.0f, 0.0f }
    , m_health(MAX_HEALTH)
    , m_maxHealth(MAX_HEALTH)
    , m_hitCounter(0)
    , m_hoverTarget{ 0.0f, 0.0f }
    , m_introTimer(0.0f)
    , m_combatTimer(0.0f)
    , m_inCombat(false)
    , m_dying(false)
    , m_deathTimer(0.0f)
    , m_attackTimer(FIRST_ATTACK_DELAY)
    , m_attackIndex(0.0f)
    , m_shieldPoints(SHIELD_MAX_POINTS)
    , m_shieldActive(true)
    , m_vulnTimer(0.0f)
    , m_vulnDuration(VULN_TIME_TOP)
    , m_shieldHitFlash(0.0f)
    , m_zonePush(0.0f)
    , m_hitFlashTimer(0.0f)
{
    // Hull + engine: same Dreadnought assets the enemy-1 pack provides.
    m_visual.Load("enemies/enemy 1/Base/PNGs/Dreadnought Base.png",
                  "enemies/enemy 1/Engine/PNGs/Dreadnought Engine.png");

    Texture2D shield{};
    if (TryLoadTexture("enemies/enemy 1/Shield/PNGs/Dreadnought Shield.png", shield))
    {
        if (m_shieldTexture.id != 0) UnloadTexture(m_shieldTexture);
        m_shieldTexture = shield;
        m_shieldFrames = shield.height > 0 ? shield.width / shield.height : 0;
    }
    else
    {
        m_shieldFrames = 0;
    }

    Texture2D death{};
    if (TryLoadTexture("enemies/enemy 1/Destruction/PNGs/Dreadnought Destruction.png", death))
    {
        m_deathTexture = death;
        m_deathFrames = death.height > 0 ? death.width / death.height : 0;
    }
    else
    {
        m_deathFrames = 0;
    }
}

Boss::~Boss()
{
    if (m_shieldTexture.id != 0) UnloadTexture(m_shieldTexture);
    if (m_deathTexture.id != 0) UnloadTexture(m_deathTexture);
    // m_visual unloads itself (RAII owner).
}

bool Boss::TryLoadTexture(const char* relativePath, Texture2D& out)
{
    // Same dual-prefix convention as EnemyShipVisual/ProjectileSkin:
    // "assets/..." from the project root, "../../assets/..." from x64/Debug.
    std::string path = std::string("assets/") + relativePath;
    if (FileExists(path.c_str()))
    {
        out = LoadTexture(path.c_str());
        SetTextureFilter(out, TEXTURE_FILTER_POINT);
        return out.id != 0;
    }
    path = std::string("../../assets/") + relativePath;
    if (FileExists(path.c_str()))
    {
        out = LoadTexture(path.c_str());
        SetTextureFilter(out, TEXTURE_FILTER_POINT);
        return out.id != 0;
    }
    return false;
}

// ----------------------------------------------------------------------------
// Init — place the boss off-screen above the hover point and begin entry.
// ----------------------------------------------------------------------------
void Boss::Init(Vector2 hoverTarget)
{
    m_hoverTarget = hoverTarget;
    m_position = { hoverTarget.x, hoverTarget.y - 1100.0f }; // above the view
    m_introTimer = 0.0f;
    m_combatTimer = 0.0f;
    m_inCombat = false;
    m_dying = false;
    m_deathTimer = 0.0f;
    m_attackTimer = FIRST_ATTACK_DELAY;
    m_attackIndex = 0.0f;
    m_volleyQueue.clear();
    m_health = MAX_HEALTH;
    m_maxHealth = MAX_HEALTH;
    m_hitCounter = 0;
    m_shieldPoints = SHIELD_MAX_POINTS;
    m_shieldActive = true;
    m_vulnTimer = 0.0f;
    m_vulnDuration = VULN_TIME_TOP;
    m_shieldHitFlash = 0.0f;
    m_hitFlashTimer = 0.0f;
    m_zonePush = 0.0f;
}

// ----------------------------------------------------------------------------
// UpdateIntro — entrance flight: ease from off-screen to the hover point.
// ----------------------------------------------------------------------------
void Boss::UpdateIntro(float dt, Vector2 playerPos)
{
    m_hoverTarget = { playerPos.x, playerPos.y + HOVER_OFFSET_Y };

    // Smoothstep-ish ease: fast off the mark, gentle on arrival.
    m_introTimer += dt;
    const float t = std::min(m_introTimer / INTRO_DURATION, 1.0f);
    const float ease = t * t * (3.0f - 2.0f * t);

    const float startY = m_hoverTarget.y - 1100.0f;
    m_position.x = m_hoverTarget.x;
    m_position.y = startY + (m_hoverTarget.y - startY) * ease;

    if (t >= 1.0f && !m_inCombat)
    {
        m_inCombat = true;
        m_position = m_hoverTarget;
    }
}

// ----------------------------------------------------------------------------
// UpdateCombat — slow drift toward the hover point + attack scheduling.
// ----------------------------------------------------------------------------
void Boss::UpdateCombat(float dt, Vector2 playerPos)
{
    m_combatTimer += dt;
    m_hoverTarget = { playerPos.x, playerPos.y + HOVER_OFFSET_Y };

    // Extremely slow chase of the hover point — reads as floating.
    const Vector2 toTarget{ m_hoverTarget.x - m_position.x,
                            m_hoverTarget.y - m_position.y };
    const float dist = std::hypot(toTarget.x, toTarget.y);
    if (dist > 0.5f)
    {
        const float step = std::min(DRIFT_SPEED * dt, dist);
        m_position.x += toTarget.x / dist * step;
        m_position.y += toTarget.y / dist * step;
    }

    // Gentle bob — visual only, does not move the logical position.
    const float bob = std::sin(m_combatTimer * BOB_RATE) * BOB_AMPLITUDE;

    // --- Shield cycle ---
    if (m_shieldHitFlash > 0.0f) m_shieldHitFlash -= dt;
    if (m_hitFlashTimer > 0.0f)   m_hitFlashTimer -= dt;

    if (!m_shieldActive)
    {
        m_vulnTimer -= dt;
        if (m_vulnTimer <= 0.0f)
        {
            // Vulnerability over: the shield regenerates at full strength.
            m_shieldActive = true;
            m_shieldPoints = SHIELD_MAX_POINTS;
            m_shieldHitFlash = 0.0f;
        }
    }

    // --- Attack scheduling: every value lerps smoothly by HP fraction ---
    const float frac = HealthFraction(); // 1 fresh -> 0 near death
    const float interval = ATTACK_INTERVAL_MAX +
        (ATTACK_INTERVAL_MIN - ATTACK_INTERVAL_MAX) * (1.0f - frac);
    const float speed = PROJ_SPEED_MAX +
        (PROJ_SPEED_MIN - PROJ_SPEED_MAX) * (1.0f - frac);

    m_attackTimer -= dt;
    if (m_attackTimer <= 0.0f)
    {
        m_attackTimer = interval;

        const bool pulse = (static_cast<int>(m_attackIndex) % 2 == 0);
        ++m_attackIndex;

        if (pulse)
        {
            const int count = PULSE_COUNT_MAX + static_cast<int>(
                (PULSE_COUNT_MIN - PULSE_COUNT_MAX) * (1.0f - frac) + 0.5f);
            m_volleyQueue.push_back({ VolleyKind::PulseBurst,
                                      static_cast<float>(GetRandomValue(0, 628)) / 100.0f,
                                      count, PULSE_ARC, speed });
        }
        else
        {
            const int count = RING_COUNT_MAX + static_cast<int>(
                (RING_COUNT_MIN - RING_COUNT_MAX) * (1.0f - frac) + 0.5f);
            m_volleyQueue.push_back({ VolleyKind::Ring,
                                      static_cast<float>(GetRandomValue(0, 628)) / 100.0f,
                                      count, 2.0f * PI, speed });
        }
    }

    (void)bob; // bob is applied in Draw — position stays the logical centre
}

// ----------------------------------------------------------------------------
// UpdateDeath — slow dramatic destruction strip playback.
// ----------------------------------------------------------------------------
void Boss::UpdateDeath(float dt)
{
    m_deathTimer += dt;
}

// ----------------------------------------------------------------------------
// TryGetVolley — Game drains one queued attack per call.
// ----------------------------------------------------------------------------
bool Boss::TryGetVolley(Volley& out)
{
    if (m_volleyQueue.empty()) return false;
    out = m_volleyQueue.front();
    m_volleyQueue.erase(m_volleyQueue.begin());
    return true;
}

// ----------------------------------------------------------------------------
// TakeDamage — shield absorbs everything while up; HP only drops while the
// boss is vulnerable. Every landed hit increments the visual counter.
// ----------------------------------------------------------------------------
void Boss::TakeDamage(float shieldDamage, float hullDamage)
{
    if (m_dying || m_health <= 0.0f || hullDamage <= 0.0f) return;

    ++m_hitCounter; // visual feedback only — never multiplies damage
    m_hitFlashTimer = HIT_FLASH_DURATION;

    if (m_shieldActive)
    {
        // The shield absorbs the projectile's actual damage — the
        // weapon-vs-boss multiplier applies to the HULL only, so the
        // protection window lasts a meaningful number of hits instead of
        // melting in two or three boosted impacts.
        m_shieldPoints -= shieldDamage;
        m_shieldHitFlash = 0.12f;
        if (m_shieldPoints <= 0.0f)
        {
            m_shieldPoints = 0.0f;
            m_shieldActive = false;
            // Vulnerable window is stepped by the boss's CURRENT
            // remaining HP at the moment the shield breaks: 10s while
            // above 75%, 8s above 50%, 6s above 25%, 4s below that.
            const float frac = HealthFraction();
            m_vulnDuration =
                frac >= 0.75f ? VULN_TIME_TOP  :
                frac >= 0.50f ? VULN_TIME_HIGH :
                frac >= 0.25f ? VULN_TIME_MID  : VULN_TIME_LOW;
            m_vulnTimer = m_vulnDuration;
        }
        return; // absorbed — the hull takes nothing
    }

    m_health -= hullDamage;
    if (m_health <= 0.0f)
    {
        m_health = 0.0f;
        m_dying = true;
        m_deathTimer = 0.0f;
        m_volleyQueue.clear(); // no further attacks after the killing blow
    }
}

// ----------------------------------------------------------------------------
// ResolvePlayerContact — gentle push-out from the protected zone. The
// player remains free to move/aim/shoot everywhere outside the circle;
// inside it they are displaced along the contact normal at a capped rate.
// ----------------------------------------------------------------------------
void Boss::ResolvePlayerContact(Vector2& playerPos, float shipRadius) const
{
    const float dx = playerPos.x - m_position.x;
    const float dy = playerPos.y - m_position.y;
    const float minDist = BOSS_ZONE_RADIUS + shipRadius;
    const float distSq = dx * dx + dy * dy;
    if (distSq >= minDist * minDist || distSq < 0.0001f)
    {
        return;
    }

    const float dist = std::sqrt(distSq);
    const float push = (minDist - dist);
    // Cap the per-frame displacement so the push reads gentle, not violent.
    const float maxPush = ZONE_PUSH_SPEED * GetFrameTime();
    const float amount = std::min(push, maxPush);
    playerPos.x += (dx / dist) * amount;
    playerPos.y += (dy / dist) * amount;
}

// ----------------------------------------------------------------------------
// Draw — hull + animated engine, fixed upright (no rotation toward player).
// ----------------------------------------------------------------------------
void Boss::Draw() const
{
    if (m_dying) return; // death strip replaces the hull
    if (!m_visual.IsReady()) return;

    Color tint = WHITE;
    if (m_hitFlashTimer > 0.0f)
    {
        // Subtle white flash on every landed projectile hit.
        const float f = m_hitFlashTimer / HIT_FLASH_DURATION;
        tint = { 255, 255, 255, static_cast<unsigned char>(200.0f * f) };
    }
    // Sprites are authored nose-up; -PI/2 yields rotationDeg 0 — upright.
    m_visual.Draw(m_position, -PI * 0.5f, BOSS_DRAW_SIZE, tint);
}

// ----------------------------------------------------------------------------
// DrawShield — animated shield strip while the bubble is up. Hidden
// entirely during the vulnerable window so protection state is always
// visually honest; a brief flicker marks absorbed hits.
// ----------------------------------------------------------------------------
void Boss::DrawShield() const
{
    if (!m_shieldActive || m_dying) return;
    if (m_shieldTexture.id == 0 || m_shieldFrames <= 0) return;

    const int frame = static_cast<int>(GetTime() * SHIELD_FPS) % m_shieldFrames;
    const float cell = static_cast<float>(m_shieldTexture.height);
    const Rectangle src{ frame * cell, 0.0f, cell, cell };

    // Shield bubble reads ~15% larger than the hull.
    const float size = BOSS_DRAW_SIZE * 1.15f;
    const Rectangle dst{ m_position.x - size * 0.5f, m_position.y - size * 0.5f,
                         size, size };

    unsigned char alpha = 210;
    if (m_shieldHitFlash > 0.0f)
    {
        alpha = static_cast<unsigned char>(
            210.0f + 45.0f * (m_shieldHitFlash / 0.12f));
    }
    DrawTexturePro(m_shieldTexture, src, dst, { 0.0f, 0.0f }, 0.0f,
                   Color{ 140, 200, 255, alpha });
}

// ----------------------------------------------------------------------------
// DrawDeath — destruction strip, frames 3..end, slow and dramatic.
// ----------------------------------------------------------------------------
void Boss::DrawDeath() const
{
    if (!m_dying || m_deathTexture.id == 0 || m_deathFrames <= 0) return;

    const int usable = m_deathFrames - DEATH_START_FRAME;
    if (usable <= 0) return;

    int frame = DEATH_START_FRAME +
        static_cast<int>(m_deathTimer * DEATH_FPS);
    if (frame >= m_deathFrames) frame = m_deathFrames - 1;

    const float cell = static_cast<float>(m_deathTexture.height);
    const Rectangle src{ static_cast<float>(frame) * cell, 0.0f, cell, cell };
    const float size = BOSS_DRAW_SIZE * 1.6f; // bigger than the hull — dramatic
    const Rectangle dst{ m_position.x - size * 0.5f, m_position.y - size * 0.5f,
                         size, size };

    // Fade only over the last stretch so the blast reads fully first.
    float fade = 1.0f;
    const float fadeStart = DEATH_DURATION * 0.75f;
    if (m_deathTimer > fadeStart)
    {
        fade = 1.0f - (m_deathTimer - fadeStart) /
                      (DEATH_DURATION - fadeStart);
    }
    DrawTexturePro(m_deathTexture, src, dst, { 0.0f, 0.0f }, 0.0f,
                   Color{ 255, 255, 255,
                          static_cast<unsigned char>(255.0f * fade) });
}

// ----------------------------------------------------------------------------
// DrawHealthBar — top-centre bar + numeric HP. Colour shifts with the
// remaining fraction: green -> amber -> red. Screen-space, like the HUD.
// ----------------------------------------------------------------------------
void Boss::DrawHealthBar(int screenWidth) const
{
    if (m_dying && m_deathTimer > DEATH_DURATION * 0.4f) return;

    constexpr int BAR_W = 520;
    constexpr int BAR_H = 16;
    const int x = (screenWidth - BAR_W) / 2;
    const int y = 26;

    DrawRectangle(x - 2, y - 2, BAR_W + 4, BAR_H + 4, Color{ 10, 12, 24, 220 });
    DrawRectangleLines(x - 2, y - 2, BAR_W + 4, BAR_H + 4, Color{ 90, 110, 160, 255 });

    const float frac = HealthFraction();
    const int fillW = static_cast<int>(BAR_W * frac);
    Color fill;
    if (frac > 0.5f)      fill = Color{ 80, 220, 110, 255 };  // healthy green
    else if (frac > 0.25f) fill = Color{ 240, 200, 60, 255 };  // amber
    else                  fill = Color{ 235, 70, 60, 255 };    // critical red

    if (fillW > 0)
    {
        DrawRectangle(x, y, fillW, BAR_H, fill);
        DrawRectangle(x, y, fillW, 4, Color{ 255, 255, 255, 60 }); // top sheen
    }

    const char* label = TextFormat("BOSS  %d / %d", static_cast<int>(m_health),
                                   static_cast<int>(m_maxHealth));
    const int labelW = MeasureText(label, 14);
    DrawText(label, x + (BAR_W - labelW) / 2, y + BAR_H + 6, 14, RAYWHITE);
}

// ----------------------------------------------------------------------------
// DrawHitCounter — side-screen "xN" combo-style feedback. Purely visual.
// ----------------------------------------------------------------------------
void Boss::DrawHitCounter(int screenWidth, int screenHeight) const
{
    if (m_dying || m_hitCounter <= 0) return;

    const char* text = TextFormat("x%d", m_hitCounter);
    const int size = 22;
    const int tx = screenWidth - MeasureText(text, size) - 40;
    const int ty = screenHeight / 2;
    // Dark backing so the counter reads over any background.
    DrawRectangle(tx - 8, ty - 8, MeasureText(text, size) + 16, size + 16,
                  Color{ 8, 12, 26, 200 });
    DrawText(text, tx, ty, size, Color{ 255, 210, 90, 255 });
}
