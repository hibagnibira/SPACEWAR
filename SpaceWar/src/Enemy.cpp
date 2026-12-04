// Enemy.cpp
// Purpose: Implements the methods declared in Enemy.h.

#include "Enemy.h"
#include <algorithm>
#include <cmath>
#include <string>

Enemy::Enemy(Vector2 spawnPos, float size, float followLane, int variant)
    : position(spawnPos)
    , radius(size)
    , m_destination(spawnPos)   // first Update() immediately picks a real one
    , m_isChasing(false)
    , m_health(ENEMY_MAX_HEALTH)
    , m_destroyed(false)
    , m_fireTimer(ENEMY_FIRE_INTERVAL)
    , m_shotRequested(false)
    , m_shotAimPoint{ 0.0f, 0.0f }
    , m_shotCount(0)
    , m_facing{ 1.0f, 0.0f }
    , m_followLane(followLane)
    , m_visualVariant(0)
    , m_orbitDir(1.0f)
    , m_sweepTimer(ENEMY1_ORBIT_SWEEP_PERIOD)
    , m_easyMode(false)
    , m_hitFlashTimer(0.0f)
{
    LoadVisuals(variant);
}

// ----------------------------------------------------------------------------
// Type 1 skin table: Pack 1 (enemy 1) hull + engine strips.
// Variants: 0 = Fighter, 1 = Frigate, 2 = Torpedo Ship.
// ----------------------------------------------------------------------------
namespace
{
    struct EnemySkin { const char* hull; const char* engine; };

    const EnemySkin ENEMY_SKINS[] = {
        // Fighter
        { "enemy 1/Base/PNGs/Fighter  Base.png",
          "enemy 1/Engine/PNGs/Fighter Engine.png" },
        // Frigate
        { "enemy 1/Base/PNGs/Frigate  Base.png",
          "enemy 1/Engine/PNGs/Frigate Engine.png" },
        // Torpedo Ship
        { "enemy 1/Base/PNGs/Torpedo Ship Base.png",
          "enemy 1/Engine/PNGs/Torpedo Ship Engine.png" },
    };
    constexpr int ENEMY_SKIN_COUNT = static_cast<int>(sizeof(ENEMY_SKINS) / sizeof(ENEMY_SKINS[0]));

    // ----------------------------------------------------------------------------
    // Type 1 form tuning, indexed by the same variant as ENEMY_SKINS.
    //   moveMode: 0 = follow-behind (Fighter), 1 = orbit, 2 = wide sweep orbit
    //   orbitRadius / orbitSpeedRadS / maxSpeed apply to modes 1 and 2 only.
    // ----------------------------------------------------------------------------
    struct EnemyFormTuning
    {
        float fireInterval;
        int   moveMode;
        float orbitRadius;
        float orbitSpeedRadS;
        float maxSpeed;
    };

    const EnemyFormTuning ENEMY_FORM_TUNING[] = {
        // Fighter — unchanged follow-behind behaviour and fire cadence
        { ENEMY_FIRE_INTERVAL, 0, 0.0f,    0.0f,  0.0f  },
        // Frigate — tight orbit, controlled fire (speeds ~0.6x for easier combat)
        { 0.90f,               1, 330.0f,  0.55f, 200.0f },
        // Torpedo Ship — wide slow orbit that periodically sweeps back
        { 1.50f,               2, 560.0f,  0.30f, 170.0f },
    };
    constexpr int ENEMY_FORM_COUNT = static_cast<int>(sizeof(ENEMY_FORM_TUNING) / sizeof(ENEMY_FORM_TUNING[0]));

    const EnemyFormTuning& FormTuning(int variant)
    {
        if (variant < 0 || variant >= ENEMY_FORM_COUNT) variant = 0;
        return ENEMY_FORM_TUNING[variant];
    }

    // Torpedo Ship tube-opening: pods begin sliding toward the nose this
    // many seconds before each shot leaves — the visible "opening"
    // sequence that precedes firing.
    constexpr float TORPEDO_POD_WARMUP = 0.45f;

    // Torpedo pod centers in hull-source pixels, relative to the 64x64
    // hull center — extracted from "Torpedo Ship Base.aseprite" layers
    // Torpedo 1-6 (identical 5x15 sprites at y=25).
    const Vector2 TORPEDO_POD_OFFSETS[] = {
        { -20.5f, 0.5f }, { -14.5f, 0.5f }, { -8.5f, 0.5f },
        {  8.5f, 0.5f }, { 14.5f, 0.5f }, { 20.5f, 0.5f }
    };
    constexpr int TORPEDO_POD_COUNT = 6;
}

void Enemy::LoadVisuals(int variant)
{
    if (variant < 0 || variant >= ENEMY_SKIN_COUNT) variant = 0;
    const EnemySkin& skin = ENEMY_SKINS[variant];
    m_visualVariant = variant;
    m_fireTimer = FormTuning(variant).fireInterval; // per-form cadence

    // TryLoadTexture resolves "assets/" then "../../assets/" prefixes.
    m_visual.Load(("enemies/" + std::string(skin.hull)).c_str(),
                  ("enemies/" + std::string(skin.engine)).c_str());

    // Torpedo Ship only: the six embedded torpedo sprites become animated
    // pods that slide out of their tubes before each shot.
    if (variant == 2)
    {
        m_visual.LoadPods("enemies/enemy 1/Base/PNGs/Torpedo Pod.png",
                          TORPEDO_POD_OFFSETS, TORPEDO_POD_COUNT);
    }
}

void Enemy::SetVisualVariant(int variant)
{
    LoadVisuals(variant);
}

void Enemy::SetWaveBehavior(bool easy)
{
    m_easyMode = easy;
}

// ----------------------------------------------------------------------------
// PickNewDestination
// Random point inside the given bounds (world area or camera view).
// ----------------------------------------------------------------------------
void Enemy::PickNewDestination(float minX, float minY, float maxX, float maxY)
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
// Wander until the enemy enters the camera's visible world area, then
// chase the player permanently. All movement uses delta time.
// ----------------------------------------------------------------------------
void Enemy::Update(float dt, Vector2 playerPos, Vector2 playerFacing, Vector2 playerVelocity,
                   const Camera2D& camera,
                   float worldWidth, float worldHeight,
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

    // --- Player detection: latches permanently on first entry into view ---
    // While the player is dead, chasing is suspended entirely: the latch
    // resets so enemies wander and must re-detect after respawn.
    if (playerDead)
    {
        m_isChasing = false;
    }
    else if (!m_isChasing)
    {
        // camera.offset = screen size / 2, so offset/zoom = visible half extents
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
    // m_shotRequested (friendship) and spawns the actual projectile. ---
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
                // Enemy decides WHERE to aim (current vs predicted position);
                // Game only launches the projectile toward m_shotAimPoint.
                m_shotAimPoint = ComputeShotAimPoint(playerPos, playerVelocity);
                ++m_shotCount;
            }
            m_fireTimer = FormTuning(m_visualVariant).fireInterval *
                          (m_easyMode ? WAVE_EASY_FIRE_MULT : 1.0f);
        }
    }

    // --- Torpedo tube opening (variant 2 only): pods slide toward the
    // nose during the last TORPEDO_POD_WARMUP seconds of the fire cycle,
    // then snap shut as the shot spawns — tubes open, then fire. ---
    if (m_visualVariant == 2)
    {
        float ext = 0.0f;
        if (m_isChasing && !playerDead && m_fireTimer < TORPEDO_POD_WARMUP)
        {
            ext = 1.0f - m_fireTimer / TORPEDO_POD_WARMUP;
            if (ext > 1.0f) ext = 1.0f;
        }
        m_visual.SetPodExtension(ext);
    }

    // --- Movement ---
    // While chasing, FollowSteering owns the smoothed velocity: it steers
    // toward an anchor trailing the player's motion, ramps speed down near
    // the anchor, and keeps the last meaningful player direction while the
    // player coasts — producing gradual corrections instead of jitter.
    // While wandering (not yet detected, or player dead), the classic
    // random-destination steering below is unchanged.
    Vector2 velocity{ 0.0f, 0.0f };
    if (m_isChasing)
    {
        const EnemyFormTuning& tune = FormTuning(m_visualVariant);
        if (tune.moveMode == 0)
        {
            float maxSpeed = (playerAccelerating && !playerDead)
                ? ENEMY_SPEED_PLAYER_ACCEL : ENEMY_SPEED_NORMAL;
            if (m_easyMode) maxSpeed *= WAVE_EASY_SPEED_MULT;
            // Wave enemies also get a hard ceiling below player pace — the
            // follow headroom inside Steer would otherwise floor them near
            // 550+ px/s while the player moves.
            velocity = m_follow.Steer(dt, position, playerPos, playerVelocity,
                                      playerFacing, m_followLane, maxSpeed,
                                      worldWidth, worldHeight, radius,
                                      m_easyMode ? FOLLOW_WAVE_SPEED_CAP
                                                 : FOLLOW_SPEED_CEILING);
        }
        else
        {
            // Frigate / Torpedo Ship: ring orbit (mode 2 sweeps direction).
            velocity = OrbitVelocity(dt, playerPos, tune.orbitRadius,
                                     tune.orbitSpeedRadS, tune.maxSpeed,
                                     tune.moveMode == 2);
        }
        const float spd = std::hypot(velocity.x, velocity.y);
        if (spd > 0.5f)
        {
            m_facing = { velocity.x / spd, velocity.y / spd };
        }
    }
    else
    {
        // Destination bounds: whole world normally; camera-visible area
        // (clamped to the world) while the player is dead.
        const float boundMinX = -worldWidth;
        const float boundMaxX =  worldWidth;
        const float boundMinY = -worldHeight;
        const float boundMaxY =  worldHeight;
        float minX = boundMinX + ENEMY_BOUNDARY_MARGIN + radius;
        float minY = boundMinY + ENEMY_BOUNDARY_MARGIN + radius;
        float maxX = boundMaxX - ENEMY_BOUNDARY_MARGIN - radius;
        float maxY = boundMaxY - ENEMY_BOUNDARY_MARGIN - radius;

        if (playerDead)
        {
            const float halfViewW = camera.offset.x / camera.zoom;
            const float halfViewH = camera.offset.y / camera.zoom;

            minX = std::max(minX, camera.target.x - halfViewW);
            maxX = std::min(maxX, camera.target.x + halfViewW);
            minY = std::max(minY, camera.target.y - halfViewH);
            maxY = std::min(maxY, camera.target.y + halfViewH);

            // Degenerate case (view fully outside world): fall back to world
            if (maxX <= minX) { minX = boundMinX + ENEMY_BOUNDARY_MARGIN + radius; maxX = boundMaxX - ENEMY_BOUNDARY_MARGIN - radius; }
            if (maxY <= minY) { minY = boundMinY + ENEMY_BOUNDARY_MARGIN + radius; maxY = boundMaxY - ENEMY_BOUNDARY_MARGIN - radius; }
        }

        const float toDestX = m_destination.x - position.x;
        const float toDestY = m_destination.y - position.y;
        const bool arrived = std::hypot(toDestX, toDestY) <= ENEMY_ARRIVE_DISTANCE;
        const bool destOutside = m_destination.x < minX || m_destination.x > maxX ||
                                 m_destination.y < minY || m_destination.y > maxY;

        // Repick on arrival, or when dead-wandering leaves the view area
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
        if (position.x < -worldWidth + ENEMY_BOUNDARY_MARGIN)
        {
            dirX += ENEMY_BOUNDARY_STEER * ((-worldWidth + ENEMY_BOUNDARY_MARGIN) - position.x) / ENEMY_BOUNDARY_MARGIN;
        }
        else if (position.x > worldWidth - ENEMY_BOUNDARY_MARGIN)
        {
            dirX -= ENEMY_BOUNDARY_STEER * (position.x - (worldWidth - ENEMY_BOUNDARY_MARGIN)) / ENEMY_BOUNDARY_MARGIN;
        }
        if (position.y < -worldHeight + ENEMY_BOUNDARY_MARGIN)
        {
            dirY += ENEMY_BOUNDARY_STEER * ((-worldHeight + ENEMY_BOUNDARY_MARGIN) - position.y) / ENEMY_BOUNDARY_MARGIN;
        }
        else if (position.y > worldHeight - ENEMY_BOUNDARY_MARGIN)
        {
            dirY -= ENEMY_BOUNDARY_STEER * (position.y - (worldHeight - ENEMY_BOUNDARY_MARGIN)) / ENEMY_BOUNDARY_MARGIN;
        }

        // --- Enemy-to-enemy separation: soft repulsion bias inside the soft
        // zone, applied on top of whatever the AI chose this frame ---
        if (otherEnemyActive)
        {
            float sdx = position.x - otherEnemyPos.x;
            float sdy = position.y - otherEnemyPos.y;
            float sdist = std::hypot(sdx, sdy);
            if (sdist < 0.0001f) { sdx = 1.0f; sdy = 0.0f; sdist = 1.0f; } // degenerate overlap fallback
            if (sdist < ENEMY_SEPARATION_SOFT_DIST)
            {
                const float strength = (ENEMY_SEPARATION_SOFT_DIST - sdist) / ENEMY_SEPARATION_SOFT_DIST;
                dirX += (sdx / sdist) * ENEMY_SEPARATION_STEER * strength;
                dirY += (sdy / sdist) * ENEMY_SEPARATION_STEER * strength;
            }
        }

        // Re-normalize after adding the steering bias
        const float steerLen = std::hypot(dirX, dirY);
        if (steerLen > 0.0001f)
        {
            dirX /= steerLen;
            dirY /= steerLen;
        }

        // Render-only: remember the final movement direction so the sprite
        // faces where the ship is actually going (not the aim point).
        if (steerLen > 0.0001f)
        {
            m_facing = { dirX, dirY };
        }

        // Enemies speed up only while the player is alive AND accelerating
        const float currentSpeed = (playerAccelerating && !playerDead)
            ? ENEMY_SPEED_PLAYER_ACCEL : ENEMY_SPEED_NORMAL;
        velocity = { dirX * currentSpeed, dirY * currentSpeed };
    }

    // --- Move (frame-rate independent) ---
    position.x += velocity.x * dt;
    position.y += velocity.y * dt;

    // --- Hard safety clamp inside world bounds (radius margin) ---
    position.x = std::max(-worldWidth + radius, std::min(position.x, worldWidth - radius));
    position.y = std::max(-worldHeight + radius, std::min(position.y, worldHeight - radius));

    // --- Smooth separation resolution: if the gap is under the minimum,
    // close it at a capped px/s speed (dt-scaled) instead of teleporting.
    // An instant snap here caused a close->snap->clamp limit cycle that
    // looked like shaking near walls; a steady small push cannot oscillate.
    // The soft repulsion above prevents deep overlap proactively, so this
    // only ever trims a few px per frame. ---
    if (otherEnemyActive)
    {
        float sdx = position.x - otherEnemyPos.x;
        float sdy = position.y - otherEnemyPos.y;
        float sdist = std::hypot(sdx, sdy);
        if (sdist < 0.0001f) { sdx = 1.0f; sdy = 0.0f; sdist = 1.0f; }
        if (sdist < ENEMY_SEPARATION_MIN_DIST)
        {
            const float deficit = ENEMY_SEPARATION_MIN_DIST - sdist;
            const float step = std::min(deficit, ENEMY_SEPARATION_RESOLVE_SPEED * dt);
            position.x += (sdx / sdist) * step;
            position.y += (sdy / sdist) * step;
            position.x = std::max(-worldWidth + radius, std::min(position.x, worldWidth - radius));
            position.y = std::max(-worldHeight + radius, std::min(position.y, worldHeight - radius));
        }
    }
}

// ----------------------------------------------------------------------------
// OrbitVelocity
// Ring-orbit steering for the orbit forms: the ship holds orbitRadius around
// the player, advancing tangentially at orbitSpeedRadS * orbitRadius px/s.
// A proportional radial term pulls the ship onto the ring from any distance,
// so it settles into a stable circle instead of spiralling. Mode-2 ships
// (Torpedo) flip m_orbitDir every ENEMY1_ORBIT_SWEEP_PERIOD for sweeping
// passes; the result is capped at maxSpeed.
// ----------------------------------------------------------------------------
Vector2 Enemy::OrbitVelocity(float dt, Vector2 playerPos, float orbitRadius,
                             float orbitSpeedRadS, float maxSpeed, bool sweepFlip)
{
    if (sweepFlip)
    {
        m_sweepTimer -= dt;
        if (m_sweepTimer <= 0.0f)
        {
            m_orbitDir = -m_orbitDir;
            m_sweepTimer = ENEMY1_ORBIT_SWEEP_PERIOD;
        }
    }

    const float rx = position.x - playerPos.x;
    const float ry = position.y - playerPos.y;
    const float r = std::hypot(rx, ry);
    const float ux = (r > 1.0f) ? rx / r : 1.0f; // radial unit (fallback +X)
    const float uy = (r > 1.0f) ? ry / r : 0.0f;

    // Tangent = radial rotated 90°, sign follows the orbit direction.
    const float tx = -uy * m_orbitDir;
    const float ty =  ux * m_orbitDir;

    // Radial correction: outward when inside the ring, inward when outside.
    const float radialErr = orbitRadius - r;
    const float radialMax = maxSpeed * 0.7f;
    float radialSpeed = radialErr * 2.5f;
    radialSpeed = std::max(-radialMax, std::min(radialSpeed, radialMax));

    const float tangentialSpeed = orbitSpeedRadS * orbitRadius;
    Vector2 v{ ux * radialSpeed + tx * tangentialSpeed,
               uy * radialSpeed + ty * tangentialSpeed };

    const float spd = std::hypot(v.x, v.y);
    if (spd > maxSpeed)
    {
        v.x *= maxSpeed / spd;
        v.y *= maxSpeed / spd;
    }
    return v;
}

// ----------------------------------------------------------------------------
// ComputeShotAimPoint
// Alternating targeting: most shots aim at the player's CURRENT position;
// every ENEMY1_PREDICT_IN_CYCLE-th slot of the cycle aims predictively.
// Prediction = playerPos + velocity * travelTime, where travelTime is the
// projectile's estimated flight time (distance / ENEMY_PROJ_SPEED), capped
// by ENEMY1_AIM_MAX_PREDICT_TIME and the lead distance cap. A stationary
// or slow player yields ~zero lead, so those shots are near-current anyway.
// ----------------------------------------------------------------------------
Vector2 Enemy::ComputeShotAimPoint(Vector2 playerPos, Vector2 playerVelocity) const
{
    // Wave-1 easy mode: no predictive lead — always aim at the player's
    // current position so the introductory wave stays gentle.
    if (m_easyMode)
    {
        return playerPos;
    }

    const int slot = m_shotCount % ENEMY1_PREDICT_CYCLE;
    const bool predictive =
        slot >= (ENEMY1_PREDICT_CYCLE - ENEMY1_PREDICT_IN_CYCLE);
    if (!predictive)
    {
        return playerPos;
    }

    const float dist = std::hypot(playerPos.x - position.x,
                                  playerPos.y - position.y);
    float travelTime = dist / ENEMY_PROJ_SPEED;
    if (travelTime > ENEMY1_AIM_MAX_PREDICT_TIME)
    {
        travelTime = ENEMY1_AIM_MAX_PREDICT_TIME;
    }

    Vector2 lead = { playerVelocity.x * travelTime,
                     playerVelocity.y * travelTime };
    const float leadLen = std::hypot(lead.x, lead.y);
    if (leadLen > ENEMY1_AIM_MAX_LEAD)
    {
        const float s = ENEMY1_AIM_MAX_LEAD / leadLen;
        lead.x *= s;
        lead.y *= s;
    }

    return { playerPos.x + lead.x, playerPos.y + lead.y };
}

void Enemy::Draw() const
{
    // Bright purple sprite flash on a non-lethal hit — fades back to the
    // normal WHITE tint as the timer decays. Applied to every sprite layer
    // (engine, hull, pods) through EnemyShipVisual's tint parameter.
    const bool flashing = m_hitFlashTimer > 0.0f;
    const Color tint = flashing
        ? EnemyHitFlashTint(m_hitFlashTimer / ENEMY_HIT_FLASH_DURATION)
        : WHITE;

    if (m_visual.IsReady())
    {
        const float angle = std::atan2(m_facing.y, m_facing.x);
        m_visual.Draw(position, angle, ENEMY_DRAW_SIZE, tint);
        if (flashing)
        {
            // DrawTexturePro tint only multiplies (darkens) — add a second
            // additive pass so the sprite genuinely brightens purple.
            BeginBlendMode(BLEND_ADDITIVE);
            m_visual.Draw(position, angle, ENEMY_DRAW_SIZE, tint);
            EndBlendMode();
        }
        return;
    }

    // Fallback: red circle, clearly distinct from the cyan player ship —
    // flashes purple on hit like the sprite path.
    DrawCircleV(position, radius,
                flashing ? ENEMY_HIT_FLASH_TINT : Color{ 220, 60, 60, 255 });
    DrawCircleLinesV(position, radius, Color{ 120, 20, 20, 255 });
}

bool Enemy::Touches(Vector2 otherPos, float otherRadius) const
{
    const float dx = position.x - otherPos.x;
    const float dy = position.y - otherPos.y;
    const float reach = radius + otherRadius;
    return (dx * dx + dy * dy) <= (reach * reach);
}

void Enemy::TakeDamage(float damageAmount)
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

void Enemy::Destroy()
{
    // Environmental kill (ram / mutual destruction): the hull is lost but
    // m_health keeps whatever player damage it had already taken, so the
    // respawn returns it wounded instead of at full HP.
    m_destroyed = true;
}

void Enemy::NotifyHit()
{
    if (!IsDestroyed())
    {
        m_hitFlashTimer = ENEMY_HIT_FLASH_DURATION;
    }
}

bool Enemy::IsDestroyed() const
{
    return m_destroyed || m_health <= 0.0f;
}

void Enemy::ResetTo(Vector2 spawnPos)
{
    // Reposition for (re)spawning: new position and wander destination.
    // Health and chase state are preserved.
    position = spawnPos;
    m_destination = spawnPos;
    m_follow.Reset();
}

void Enemy::RespawnAt(Vector2 spawnPos)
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
        m_health = ENEMY_MAX_HEALTH;
    }
    m_hitFlashTimer = 0.0f;
    m_follow.Reset();
    m_shotCount = 0;       // restart the targeting-mode cycle cleanly
    m_sweepTimer = ENEMY1_ORBIT_SWEEP_PERIOD; // fresh sweep phase on respawn
}

float Enemy::DistanceTo(Vector2 worldPos) const
{
    return std::hypot(position.x - worldPos.x, position.y - worldPos.y);
}
