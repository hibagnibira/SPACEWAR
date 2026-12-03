// EnemyInterceptor.cpp
// Purpose: Implements the methods declared in EnemyInterceptor.h.

#include "EnemyInterceptor.h"
#include <algorithm>
#include <cmath>
#include <string>

EnemyInterceptor::EnemyInterceptor(Vector2 spawnPos, float size, float followLane, int variant)
    : position(spawnPos)
    , radius(size)
    , m_destination(spawnPos)
    , m_isChasing(false)
    , m_health(ENEMY2_MAX_HEALTH)
    , m_fireTimer(ENEMY2_FIRE_INTERVAL)
    , m_shotRequested(false)
    , m_facing{ 1.0f, 0.0f }
    , m_followLane(followLane)
    , m_visualVariant(0)
    , m_passTarget(spawnPos)
    , m_passValid(false)
    , m_passDone(false)
    , m_passTimer(0.0f)
    , m_passSide(1.0f)
    , m_strafeTimer(ENEMY2_STRAFE_PERIOD)
    , m_strafeSign(1.0f)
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
    //   moveMode: 0 = follow-behind (Torpedo Ship — unchanged),
    //             1 = flank passes (Frigate), 2 = strafe follow (Fighter).
    // ----------------------------------------------------------------------------
    struct InterceptorFormTuning
    {
        float fireInterval;
        int   moveMode;
    };

    const InterceptorFormTuning INTERCEPTOR_FORM_TUNING[] = {
        // Torpedo Ship — existing behaviour: follow-behind, rapid single shots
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
// PickFlankPass (Frigate form)
// Flank waypoint beyond the player on the far side, offset laterally to the
// alternating flank — the ship approaches from an angle, passes across the
// battlefield, then repositions on the opposite side for the next pass.
// ----------------------------------------------------------------------------
void EnemyInterceptor::PickFlankPass(Vector2 playerPos)
{
    float ex = position.x - playerPos.x;
    float ey = position.y - playerPos.y;
    const float el = std::hypot(ex, ey);
    if (el > 1.0f) { ex /= el; ey /= el; }
    else { ex = 1.0f; ey = 0.0f; }

    // Perpendicular to the enemy->player axis, on the current flank side.
    const float px = -ey * m_passSide;
    const float py =  ex * m_passSide;

    m_passTarget = {
        playerPos.x - ex * ENEMY2_PASS_BEYOND + px * ENEMY2_FLANK_OFFSET,
        playerPos.y - ey * ENEMY2_PASS_BEYOND + py * ENEMY2_FLANK_OFFSET
    };
    m_passSide = -m_passSide; // next pass uses the opposite flank
    m_passValid = true;
    m_passTimer = ENEMY2_PASS_TIMEOUT;
}

// ----------------------------------------------------------------------------
// Update
// Detection/wander/death rules mirror Enemy Type 1. While chasing, the
// target is an intercept point ahead of the player's facing direction.
// ----------------------------------------------------------------------------
void EnemyInterceptor::Update(float dt, Vector2 playerPos, Vector2 playerFacing,
                              Vector2 playerVelocity,
                              const Camera2D& camera, float worldWidth, float worldHeight,
                              bool playerAccelerating, bool playerDead,
                              Vector2 otherEnemyPos, bool otherEnemyActive)
{
    if (dt <= 0.0f || IsDestroyed()) return;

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
    // The Frigate (moveMode 1) only fires its burst after a flank pass
    // completes — m_passDone gates the trigger until then. ---
    const InterceptorFormTuning& tune = InterceptorFormTuningFor(m_visualVariant);
    const bool mayFire = (tune.moveMode != 1) || m_passDone;
    if (m_isChasing && !playerDead && mayFire)
    {
        m_fireTimer -= dt;
        if (m_fireTimer <= 0.0f)
        {
            const float fdx = playerPos.x - position.x;
            const float fdy = playerPos.y - position.y;
            if (std::hypot(fdx, fdy) > 1.0f)
            {
                m_shotRequested = true;
                m_passDone = false; // burst consumed — wait for the next pass
            }
            m_fireTimer = tune.fireInterval;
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
    if (m_isChasing && !playerDead)
    {
        if (tune.moveMode == 0)
        {
            // Torpedo Ship: unchanged follow-behind steering.
            const float maxSpeed = playerAccelerating
                ? ENEMY2_SPEED_PLAYER_ACCEL : ENEMY2_SPEED_NORMAL;
            velocity = m_follow.Steer(dt, position, playerPos, playerVelocity,
                                      playerFacing, m_followLane, maxSpeed,
                                      worldWidth, worldHeight, radius);
        }
        else if (tune.moveMode == 1)
        {
            // Frigate (flanker): fly through waypoint passes on alternating
            // flanks; each completed pass arms the burst shot.
            if (!m_passValid)
            {
                PickFlankPass(playerPos);
            }
            m_passTimer -= dt;
            const float passDist = std::hypot(m_passTarget.x - position.x,
                                              m_passTarget.y - position.y);
            if (passDist <= ENEMY2_PASS_ARRIVE || m_passTimer <= 0.0f)
            {
                m_passValid = false;
                m_passDone = true;
                // Burst should leave soon after the reposition — prime the
                // cooldown so it doesn't sit at a full interval.
                if (m_fireTimer > 0.3f) m_fireTimer = 0.3f;
            }
            else
            {
                float dirX = m_passTarget.x - position.x;
                float dirY = m_passTarget.y - position.y;
                const float len = std::hypot(dirX, dirY);
                if (len > 0.0001f) { dirX /= len; dirY /= len; }
                const float spd = playerAccelerating
                    ? ENEMY2_SPEED_PLAYER_ACCEL : ENEMY2_FLANK_SPEED;
                velocity = { dirX * spd, dirY * spd };
            }
        }
        else
        {
            // Fighter (evasive pursuer): follow-behind like the Torpedo Ship
            // but looser, plus a perpendicular strafe that flips direction
            // on a fixed period — the ship weaves instead of trailing dead
            // astern. Aim stays at the player's current position, so shots
            // remain imperfect leads for future difficulty tuning.
            const float maxSpeed = playerAccelerating
                ? ENEMY2_SPEED_PLAYER_ACCEL : ENEMY2_SPEED_NORMAL;
            velocity = m_follow.Steer(dt, position, playerPos, playerVelocity,
                                      playerFacing, m_followLane, maxSpeed,
                                      worldWidth, worldHeight, radius);

            m_strafeTimer -= dt;
            if (m_strafeTimer <= 0.0f)
            {
                m_strafeSign = -m_strafeSign;
                m_strafeTimer = ENEMY2_STRAFE_PERIOD;
            }
            // Perpendicular to the enemy->player axis = sideways strafe.
            float rx = position.x - playerPos.x;
            float ry = position.y - playerPos.y;
            const float rl = std::hypot(rx, ry);
            if (rl > 1.0f)
            {
                rx /= rl; ry /= rl;
                velocity.x += -ry * m_strafeSign * ENEMY2_STRAFE_AMP;
                velocity.y +=  rx * m_strafeSign * ENEMY2_STRAFE_AMP;
                const float cap = maxSpeed * 0.95f;
                const float spd = std::hypot(velocity.x, velocity.y);
                if (spd > cap)
                {
                    velocity.x *= cap / spd;
                    velocity.y *= cap / spd;
                }
            }
        }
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

        if (playerDead)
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
    if (m_visual.IsReady())
    {
        const float angle = std::atan2(m_facing.y, m_facing.x);
        m_visual.Draw(position, angle, ENEMY2_DRAW_SIZE);
        return;
    }

    // Fallback: orange circle — distinct from red Type 1 and cyan player
    DrawCircleV(position, radius, Color{ 255, 150, 50, 255 });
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
    if (m_health < 0.0f)
    {
        m_health = 0.0f; // never negative — 0 HP means destroyed
    }
}

bool EnemyInterceptor::IsDestroyed() const
{
    return m_health <= 0.0f;
}

void EnemyInterceptor::ResetTo(Vector2 spawnPos)
{
    // Reposition for (re)spawning: new position and wander destination.
    // Health and chase state are preserved.
    position = spawnPos;
    m_destination = spawnPos;
    m_passValid = false;
    m_passDone = false;
    m_follow.Reset();
}

void EnemyInterceptor::RespawnAt(Vector2 spawnPos)
{
    // Full respawn after destruction: fresh position, restored health,
    // and a clean AI state (re-detects immediately inside the view).
    position = spawnPos;
    m_destination = spawnPos;
    m_isChasing = false;
    m_health = ENEMY2_MAX_HEALTH;
    m_passValid = false;
    m_passDone = false;
    m_passTimer = 0.0f;
    m_passSide = 1.0f;
    m_strafeTimer = ENEMY2_STRAFE_PERIOD;
    m_strafeSign = 1.0f;
    m_fireTimer = InterceptorFormTuningFor(m_visualVariant).fireInterval;
    m_follow.Reset();
}

float EnemyInterceptor::DistanceTo(Vector2 worldPos) const
{
    return std::hypot(position.x - worldPos.x, position.y - worldPos.y);
}
