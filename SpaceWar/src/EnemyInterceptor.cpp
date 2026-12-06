// EnemyInterceptor.cpp
// Purpose: Implements the methods declared in EnemyInterceptor.h.

#include "EnemyInterceptor.h"
#include "Enemy.h" // shared wave-pacing constants (W4_ROSTER_SPEED_MULT)
#include <algorithm>
#include <cmath>
#include <string>

EnemyInterceptor::EnemyInterceptor(Vector2 spawnPos, float size, float followLane, int variant)
    : position(spawnPos)
    , radius(size)
    , m_destination(spawnPos)
    , m_isChasing(false)
    , m_health(ENEMY2_MAX_HEALTH)
    , m_destroyed(false)
    , m_fireTimer(ENEMY2_FIRE_INTERVAL)
    , m_shotRequested(false)
    , m_shotAimPoint{ 0.0f, 0.0f }
    , m_shotCount(0)
    , m_facing{ 1.0f, 0.0f }
    , m_followLane(followLane)
    , m_visualVariant(0)
    , m_waveLevel(0)
    , m_hitFlashTimer(0.0f)
    , m_hitFlashColor(ENEMY_HIT_FLASH_TINT)
{
    LoadVisuals(variant);
}

// ----------------------------------------------------------------------------
// Type 2 skin table: Pack 2 (Nairan) hull + engine strips.
// Variants: 0 = Torpedo Ship, 1 = Frigate, 2 = Fighter.
// ----------------------------------------------------------------------------
namespace
{
    struct InterceptorSkin { const char* hull; const char* engine; };

    const InterceptorSkin ENEMY2_SKINS[] = {
        // Torpedo Ship
        { "enemy 2/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Designs - Base/PNGs/Nairan - Torpedo Ship - Base.png",
          "enemy 2/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Engine Effects/PNGs/Nairan - Torpedo Ship - Engine.png" },
        // Frigate
        { "enemy 2/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Designs - Base/PNGs/Nairan - Frigate - Base.png",
          "enemy 2/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Engine Effects/PNGs/Nairan - Frigate - Engine.png" },
        // Fighter
        { "enemy 2/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Designs - Base/PNGs/Nairan - Fighter - Base.png",
          "enemy 2/Foozle_2DS0013_Void_EnemyFleet_2/Nairan/Engine Effects/PNGs/Nairan - Fighter - Engine.png" },
    };
    constexpr int ENEMY2_SKIN_COUNT = static_cast<int>(sizeof(ENEMY2_SKINS) / sizeof(ENEMY2_SKINS[0]));

    // ----------------------------------------------------------------------------
    // Type 2 form tuning, indexed by the same variant as ENEMY2_SKINS.
    //   moveMode: 0 = self-directed zigzag (Torpedo Ship),
    //             1 = flank passes (Frigate), 2 = strafe follow (Fighter).
    // ----------------------------------------------------------------------------
    struct InterceptorFormTuning
    {
        float fireInterval;
        int   moveMode;
    };

    const InterceptorFormTuning INTERCEPTOR_FORM_TUNING[] = {
        // Torpedo Ship — self-directed zigzag legs, rapid single shots
        { ENEMY2_FIRE_INTERVAL,       0 },
        // Frigate — flank passes; Game fires the burst once per pass
        { ENEMY2_FRIGATE_FIRE_INTERVAL, 1 },
        // Fighter — loose follow + strafe, quick single shots
        { ENEMY2_FIGHTER_FIRE_INTERVAL, 2 },
    };
    constexpr int INTERCEPTOR_FORM_COUNT =
        static_cast<int>(sizeof(INTERCEPTOR_FORM_TUNING) / sizeof(INTERCEPTOR_FORM_TUNING[0]));

    const InterceptorFormTuning& InterceptorFormTuningFor(int variant)
    {
        if (variant < 0 || variant >= INTERCEPTOR_FORM_COUNT) variant = 0;
        return INTERCEPTOR_FORM_TUNING[variant];
    }
}

void EnemyInterceptor::LoadVisuals(int variant)
{
    if (variant < 0 || variant >= ENEMY2_SKIN_COUNT) variant = 0;
    const InterceptorSkin& skin = ENEMY2_SKINS[variant];
    m_visualVariant = variant;
    m_fireTimer = InterceptorFormTuningFor(variant).fireInterval; // per-form cadence

    // TryLoadTexture resolves "assets/" then "../../assets/" prefixes.
    m_visual.Load(("enemies/" + std::string(skin.hull)).c_str(),
                  ("enemies/" + std::string(skin.engine)).c_str());
}

void EnemyInterceptor::SetVisualVariant(int variant)
{
    LoadVisuals(variant);
}

void EnemyInterceptor::SetWaveBehavior(int waveLevel)
{
    m_waveLevel = waveLevel;
    // Final Round mini-waves (levels 8-13): hull scales gently per
    // mini-wave — same rule as Type 1, fresh spawns only.
    if (waveLevel >= 8)
    {
        m_health = ENEMY2_MAX_HEALTH *
            (BOSS_T_HEALTH_BASE + BOSS_T_HEALTH_STEP * (waveLevel - 8));
    }
}

// ----------------------------------------------------------------------------
// PickNewDestination
// Random point inside the given bounds (world area or camera view).
// ----------------------------------------------------------------------------
void EnemyInterceptor::PickNewDestination(float minX, float minY, float maxX, float maxY)
{
    const float rx = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
    const float ry = static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;

    m_destination = {
        minX + rx * (maxX - minX),
        minY + ry * (maxY - minY)
    };
}

// ----------------------------------------------------------------------------
// Update
// Detection/wander/death rules mirror Enemy Type 1. While chasing, each
// form moves by its own pattern — the Torpedo Ship on self-directed
// zigzag legs; Frigate and Fighter still steer relative to the player.
// Projectile aiming is unaffected: shots still track the player.
// ----------------------------------------------------------------------------
void EnemyInterceptor::Update(float dt, Vector2 playerPos, Vector2 playerFacing,
                              Vector2 playerVelocity,
                              const Camera2D& camera, float worldWidth, float worldHeight,
                              bool playerAccelerating, bool playerDead,
                              Vector2 otherEnemyPos, bool otherEnemyActive)
{
    if (dt <= 0.0f || IsDestroyed()) return;

    // Hit flash decay (visual only).
    if (m_hitFlashTimer > 0.0f)
    {
        m_hitFlashTimer -= dt;
        if (m_hitFlashTimer < 0.0f) m_hitFlashTimer = 0.0f;
    }

    // --- Detection: same camera-visible-area latch as Enemy Type 1 ---
    if (playerDead)
    {
        m_isChasing = false;
    }
    else if (!m_isChasing)
    {
        const float halfViewW = camera.offset.x / camera.zoom;
        const float halfViewH = camera.offset.y / camera.zoom;

        const bool inView =
            position.x >= camera.target.x - halfViewW &&
            position.x <= camera.target.x + halfViewW &&
            position.y >= camera.target.y - halfViewH &&
            position.y <= camera.target.y + halfViewH;

        if (inView)
        {
            m_isChasing = true;
        }
    }

    // --- Firing cooldown: only while chasing a live player. Game reads
    // m_shotRequested (friendship) and spawns the actual projectile.
    // All forms fire on their own cadence — movement no longer gates fire.
    const InterceptorFormTuning& tune = InterceptorFormTuningFor(m_visualVariant);
    if (m_isChasing && !playerDead)
    {
        m_fireTimer -= dt;
        if (m_fireTimer <= 0.0f)
        {
            const float fdx = playerPos.x - position.x;
            const float fdy = playerPos.y - position.y;
            if (std::hypot(fdx, fdy) > 1.0f)
            {
                m_shotRequested = true;
                // Aim point: Wave-5 level 7 predicts the player's future
                // position (velocity * capped travel time, jittered lead
                // factor — strong but imperfect). Every other level keeps
                // the live player position; Game only reads the point for
                // level 7 anyway.
                m_shotAimPoint = playerPos;
                if (m_waveLevel >= 8)
                {
                    // Final Round: same lead math, stronger per-mini-wave
                    // factor (0.78 -> 0.97 + jitter) — near-perfect aim
                    // by the closing waves.
                    const float dist = std::hypot(fdx, fdy);
                    float travelTime = dist / ENEMY2_PROJ_SPEED;
                    if (travelTime > W5_T2_AIM_MAX_PREDICT_TIME)
                    {
                        travelTime = W5_T2_AIM_MAX_PREDICT_TIME;
                    }
                    Vector2 lead = { playerVelocity.x * travelTime,
                                     playerVelocity.y * travelTime };
                    const float leadLen = std::hypot(lead.x, lead.y);
                    if (leadLen > W5_T2_AIM_MAX_LEAD)
                    {
                        const float s = W5_T2_AIM_MAX_LEAD / leadLen;
                        lead.x *= s;
                        lead.y *= s;
                    }
                    const float base = std::min(0.97f, BOSS_T_AIM_BASE +
                        BOSS_T_AIM_STEP * (m_waveLevel - 8));
                    const float f = base + BOSS_T_AIM_JITTER *
                        static_cast<float>((m_shotCount * 41) % 21) / 20.0f;
                    m_shotAimPoint = { playerPos.x + lead.x * f,
                                       playerPos.y + lead.y * f };
                }
                else if (m_waveLevel == 7)
                {
                    const float dist = std::hypot(fdx, fdy);
                    float travelTime = dist / ENEMY2_PROJ_SPEED;
                    if (travelTime > W5_T2_AIM_MAX_PREDICT_TIME)
                    {
                        travelTime = W5_T2_AIM_MAX_PREDICT_TIME;
                    }
                    Vector2 lead = { playerVelocity.x * travelTime,
                                     playerVelocity.y * travelTime };
                    const float leadLen = std::hypot(lead.x, lead.y);
                    if (leadLen > W5_T2_AIM_MAX_LEAD)
                    {
                        const float s = W5_T2_AIM_MAX_LEAD / leadLen;
                        lead.x *= s;
                        lead.y *= s;
                    }
                    const float f = W5_T2_AIM_FACTOR_MIN +
                        W5_T2_AIM_FACTOR_SPAN *
                        static_cast<float>((m_shotCount * 41) % 21) / 20.0f;
                    m_shotAimPoint = { playerPos.x + lead.x * f,
                                       playerPos.y + lead.y * f };
                }
                ++m_shotCount;
            }
            m_fireTimer = tune.fireInterval *
                          (m_waveLevel == 1 ? WAVE2_EASY_FIRE_MULT
                           : m_waveLevel == 2 ? WAVE2_T2_FIRE_MULT
                           : m_waveLevel >= 8
                               ? std::max(0.55f, BOSS_T_FIRE_BASE -
                                          BOSS_T_FIRE_STEP * (m_waveLevel - 8))
                               : 1.0f);
        }
    }

    // --- Movement ---
    // While chasing, FollowSteering owns the smoothed velocity: it steers
    // toward an anchor trailing the player's motion, ramps speed down near
    // the anchor, and keeps the last meaningful player direction while the
    // player coasts — producing gradual corrections instead of jitter.
    // While wandering (not yet detected, or player dead), the classic
    // random-destination steering below is unchanged.
    Vector2 velocity{ 0.0f, 0.0f };
    // ALL Type 2 forms share ONE movement while chasing: FollowSteering
    // pursuit — a smooth follow-behind trail anchored to the player's
    // motion. Individual identity lives in each form's projectile, fire
    // cadence, burst count, and visuals — not in a separate movement
    // pattern (flank passes, strafing weaves, and patrols are gone).
    if (m_isChasing && !playerDead)
    {
        float maxSpeed = playerAccelerating
            ? ENEMY2_SPEED_PLAYER_ACCEL : ENEMY2_SPEED_NORMAL;
        if (m_waveLevel == 1) maxSpeed *= WAVE2_EASY_SPEED_MULT;
        velocity = m_follow.Steer(dt, position, playerPos, playerVelocity,
                                  playerFacing, m_followLane, maxSpeed,
                                  worldWidth, worldHeight, radius);
        const float spd = std::hypot(velocity.x, velocity.y);
        if (spd > 0.5f)
        {
            m_facing = { velocity.x / spd, velocity.y / spd };
        }
    }
    else
    {
        // Wander: whole world normally; camera view while player is dead
        const float boundMinX = -worldWidth;
        const float boundMaxX =  worldWidth;
        const float boundMinY = -worldHeight;
        const float boundMaxY =  worldHeight;
        float minX = boundMinX + ENEMY2_BOUNDARY_MARGIN + radius;
        float minY = boundMinY + ENEMY2_BOUNDARY_MARGIN + radius;
        float maxX = boundMaxX - ENEMY2_BOUNDARY_MARGIN - radius;
        float maxY = boundMaxY - ENEMY2_BOUNDARY_MARGIN - radius;

        // Torpedo Ship (moveMode 0) patrols the camera view even while the
        // player is alive — same view-bounded wander it uses while the
        // player is dead, so it stays in the fight area.
        if (playerDead || tune.moveMode == 0)
        {
            const float halfViewW = camera.offset.x / camera.zoom;
            const float halfViewH = camera.offset.y / camera.zoom;

            minX = std::max(minX, camera.target.x - halfViewW);
            maxX = std::min(maxX, camera.target.x + halfViewW);
            minY = std::max(minY, camera.target.y - halfViewH);
            maxY = std::min(maxY, camera.target.y + halfViewH);

            if (maxX <= minX) { minX = boundMinX + ENEMY2_BOUNDARY_MARGIN + radius; maxX = boundMaxX - ENEMY2_BOUNDARY_MARGIN - radius; }
            if (maxY <= minY) { minY = boundMinY + ENEMY2_BOUNDARY_MARGIN + radius; maxY = boundMaxY - ENEMY2_BOUNDARY_MARGIN - radius; }
        }

        const float toDestX = m_destination.x - position.x;
        const float toDestY = m_destination.y - position.y;
        const bool arrived = std::hypot(toDestX, toDestY) <= ENEMY2_WANDER_ARRIVE;
        const bool destOutside = m_destination.x < minX || m_destination.x > maxX ||
                                 m_destination.y < minY || m_destination.y > maxY;

        if (arrived || destOutside)
        {
            PickNewDestination(minX, minY, maxX, maxY);
        }
        Vector2 target = m_destination;

        // --- Keep the movement target reachable: clamp it inside world
        // bounds (radius inset). ---
        target.x = std::max(-worldWidth + radius, std::min(target.x, worldWidth - radius));
        target.y = std::max(-worldHeight + radius, std::min(target.y, worldHeight - radius));

        // --- Direction toward target (normalized) ---
        float dirX = target.x - position.x;
        float dirY = target.y - position.y;
        const float len = std::hypot(dirX, dirY);
        if (len > 0.0001f)
        {
            dirX /= len;
            dirY /= len;
        }

        // --- Smooth boundary steering: bias direction inward near edges ---
        if (position.x < -worldWidth + ENEMY2_BOUNDARY_MARGIN)
        {
            dirX += ENEMY2_BOUNDARY_STEER * ((-worldWidth + ENEMY2_BOUNDARY_MARGIN) - position.x) / ENEMY2_BOUNDARY_MARGIN;
        }
        else if (position.x > worldWidth - ENEMY2_BOUNDARY_MARGIN)
        {
            dirX -= ENEMY2_BOUNDARY_STEER * (position.x - (worldWidth - ENEMY2_BOUNDARY_MARGIN)) / ENEMY2_BOUNDARY_MARGIN;
        }
        if (position.y < -worldHeight + ENEMY2_BOUNDARY_MARGIN)
        {
            dirY += ENEMY2_BOUNDARY_STEER * ((-worldHeight + ENEMY2_BOUNDARY_MARGIN) - position.y) / ENEMY2_BOUNDARY_MARGIN;
        }
        else if (position.y > worldHeight - ENEMY2_BOUNDARY_MARGIN)
        {
            dirY -= ENEMY2_BOUNDARY_STEER * (position.y - (worldHeight - ENEMY2_BOUNDARY_MARGIN)) / ENEMY2_BOUNDARY_MARGIN;
        }

        // --- Enemy-to-enemy separation: soft repulsion bias inside the soft
        // zone, applied on top of whatever the AI chose this frame ---
        if (otherEnemyActive)
        {
            float sdx = position.x - otherEnemyPos.x;
            float sdy = position.y - otherEnemyPos.y;
            float sdist = std::hypot(sdx, sdy);
            if (sdist < 0.0001f) { sdx = 1.0f; sdy = 0.0f; sdist = 1.0f; }
            if (sdist < ENEMY2_SEPARATION_SOFT_DIST)
            {
                const float strength = (ENEMY2_SEPARATION_SOFT_DIST - sdist) / ENEMY2_SEPARATION_SOFT_DIST;
                dirX += (sdx / sdist) * ENEMY2_SEPARATION_STEER * strength;
                dirY += (sdy / sdist) * ENEMY2_SEPARATION_STEER * strength;
            }
        }

        const float steerLen = std::hypot(dirX, dirY);
        if (steerLen > 0.0001f)
        {
            dirX /= steerLen;
            dirY /= steerLen;
        }

        // Render-only: remember the final movement direction so the sprite
        // faces where the ship is actually going.
        if (steerLen > 0.0001f)
        {
            m_facing = { dirX, dirY };
        }

        // Boost only while player is alive+accelerating
        const float currentSpeed = (playerAccelerating && !playerDead)
            ? ENEMY2_SPEED_PLAYER_ACCEL : ENEMY2_SPEED_NORMAL;
        velocity = { dirX * currentSpeed, dirY * currentSpeed };
    }

    // --- Move (frame-rate independent) ---
    // Wave-2 pacing: scale the FINAL velocity so every movement mode
    // (follow, flank pass, strafe, wander) slows uniformly without
    // altering the individual patterns.
    if (m_waveLevel == 2)
    {
        velocity.x *= WAVE2_T2_SPEED_MULT;
        velocity.y *= WAVE2_T2_SPEED_MULT;
    }
    // Wave-4 pacing: same uniform final-velocity scale, slightly gentler.
    if (m_waveLevel == 6)
    {
        velocity.x *= W4_ROSTER_SPEED_MULT;
        velocity.y *= W4_ROSTER_SPEED_MULT;
    }
    // Wave-5 pacing: same uniform final-velocity scale, slightly faster.
    if (m_waveLevel == 7)
    {
        velocity.x *= W5_ROSTER_SPEED_MULT;
        velocity.y *= W5_ROSTER_SPEED_MULT;
    }
    // Final Round pacing: base speed (no Wave-5 dampener) scaling
    // +5% per mini-wave — level 8 already beats the Wave-5 profile.
    if (m_waveLevel >= 8)
    {
        const float m = 1.0f + BOSS_T_SPEED_STEP * (m_waveLevel - 8);
        velocity.x *= m;
        velocity.y *= m;
    }
    position.x += velocity.x * dt;
    position.y += velocity.y * dt;

    // --- Hard safety clamp inside world bounds ---
    position.x = std::max(-worldWidth + radius, std::min(position.x, worldWidth - radius));
    position.y = std::max(-worldHeight + radius, std::min(position.y, worldHeight - radius));

    // --- Smooth separation resolution: dt-capped positional trim instead
    // of an instant snap (which caused wall-side oscillation). ---
    if (otherEnemyActive)
    {
        float sdx = position.x - otherEnemyPos.x;
        float sdy = position.y - otherEnemyPos.y;
        float sdist = std::hypot(sdx, sdy);
        if (sdist < 0.0001f) { sdx = 1.0f; sdy = 0.0f; sdist = 1.0f; }
        if (sdist < ENEMY2_SEPARATION_MIN_DIST)
        {
            const float deficit = ENEMY2_SEPARATION_MIN_DIST - sdist;
            const float step = std::min(deficit, ENEMY2_SEPARATION_RESOLVE_SPEED * dt);
            position.x += (sdx / sdist) * step;
            position.y += (sdy / sdist) * step;
            position.x = std::max(-worldWidth + radius, std::min(position.x, worldWidth - radius));
            position.y = std::max(-worldHeight + radius, std::min(position.y, worldHeight - radius));
        }
    }
}

void EnemyInterceptor::Draw() const
{
    // White sprite flash on a non-lethal hit — fades back to the
    // normal WHITE tint as the timer decays. Applied to every sprite layer
    // (engine, hull, pods) through EnemyShipVisual's tint parameter.
    const bool flashing = m_hitFlashTimer > 0.0f;
    const float flashFrac = flashing
        ? m_hitFlashTimer / ENEMY_HIT_FLASH_DURATION : 0.0f;
    const Color tint = EnemyHitFlashTint(flashFrac, m_hitFlashColor);

    if (m_visual.IsReady())
    {
        const float angle = std::atan2(m_facing.y, m_facing.x);
        m_visual.Draw(position, angle, ENEMY2_DRAW_SIZE, tint);
        if (flashing)
        {
            // DrawTexturePro tint only multiplies (darkens) — add a second
            // additive pass so the sprite genuinely brightens. Alpha fades
            // with the flash fraction so the glow decays smoothly.
            Color addTint = tint;
            addTint.a = static_cast<unsigned char>(255.0f * flashFrac);
            BeginBlendMode(BLEND_ADDITIVE);
            m_visual.Draw(position, angle, ENEMY2_DRAW_SIZE, addTint);
            EndBlendMode();
        }
        return;
    }

    // Fallback: orange circle — distinct from red Type 1 and cyan player —
    // flashes the hit color like the sprite path.
    DrawCircleV(position, radius,
                flashing ? m_hitFlashColor : Color{ 255, 150, 50, 255 });
    DrawCircleLinesV(position, radius, Color{ 150, 70, 20, 255 });
}

bool EnemyInterceptor::Touches(Vector2 otherPos, float otherRadius) const
{
    const float dx = position.x - otherPos.x;
    const float dy = position.y - otherPos.y;
    const float reach = radius + otherRadius;
    return (dx * dx + dy * dy) <= (reach * reach);
}

void EnemyInterceptor::TakeDamage(float damageAmount)
{
    if (damageAmount <= 0.0f || IsDestroyed())
    {
        return;
    }
    m_health -= damageAmount;
    if (m_health <= 0.0f)
    {
        m_health = 0.0f;   // never negative — 0 HP means destroyed
        m_destroyed = true;
    }
}

void EnemyInterceptor::Destroy()
{
    // Environmental kill (ram / mutual destruction): the hull is lost but
    // m_health keeps whatever player damage it had already taken, so the
    // respawn returns it wounded instead of at full HP.
    m_destroyed = true;
}

void EnemyInterceptor::NotifyHit()
{
    if (!IsDestroyed())
    {
        m_hitFlashTimer = ENEMY_HIT_FLASH_DURATION;
    }
}

void EnemyInterceptor::UseWhiteHitFlash()
{
    m_hitFlashColor = WHITE;
}

bool EnemyInterceptor::IsDestroyed() const
{
    return m_destroyed || m_health <= 0.0f;
}

void EnemyInterceptor::ResetTo(Vector2 spawnPos)
{
    // Reposition for (re)spawning: new position and wander destination.
    // Health and chase state are preserved.
    position = spawnPos;
    m_destination = spawnPos;
    m_follow.Reset();
}

void EnemyInterceptor::RespawnAt(Vector2 spawnPos)
{
    // Respawn after destruction: fresh position and clean AI state
    // (re-detects immediately inside the view). Health is preserved across
    // ENVIRONMENTAL deaths (Destroy() left it untouched) so accumulated
    // player damage carries over; only a genuine player kill — health at
    // 0 — restores a fresh hull.
    position = spawnPos;
    m_destination = spawnPos;
    m_isChasing = false;
    m_destroyed = false;
    if (m_health <= 0.0f)
    {
        m_health = ENEMY2_MAX_HEALTH;
    }
    m_hitFlashTimer = 0.0f;
    m_fireTimer = InterceptorFormTuningFor(m_visualVariant).fireInterval;
    m_shotCount = 0;       // restart the W5 aim-jitter sequence cleanly
    m_follow.Reset();
}

float EnemyInterceptor::DistanceTo(Vector2 worldPos) const
{
    return std::hypot(position.x - worldPos.x, position.y - worldPos.y);
}
