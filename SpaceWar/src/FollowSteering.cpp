// FollowSteering.cpp
// Purpose: Implements the shared follow-behind steering used by Enemy
// Type 1 and EnemyInterceptor. See FollowSteering.h for the algorithm.

#include "FollowSteering.h"
#include <algorithm>
#include <cmath>

FollowSteering::FollowSteering()
    : m_velocity{ 0.0f, 0.0f }
    , m_playerDir{ 0.0f, 0.0f }
    , m_hasPlayerDir(false)
    , m_playerMoving(false)
{
}

void FollowSteering::Reset()
{
    m_velocity = { 0.0f, 0.0f };
    m_playerDir = { 0.0f, 0.0f };
    m_hasPlayerDir = false;
    m_playerMoving = false;
}

Vector2 FollowSteering::Steer(float dt, Vector2 enemyPos, Vector2 playerPos,
                             Vector2 playerVel, Vector2 fallbackDir,
                             float lateralOffset, float maxSpeed,
                             float worldHalfW, float worldHalfH, float radius,
                             float speedCeiling)
{
    if (dt <= 0.0f) return m_velocity;

    // --- Track the player's travel direction with hysteresis + smoothing.
    // "Moving" latches on above ENTER speed and only unlatches below EXIT,
    // so speeds hovering near one threshold cannot flip the state every
    // frame. While latched, the measured direction is exponentially
    // smoothed toward — tiny velocity wobbles at low speed cannot swing
    // the follow anchor, and real turns still propagate quickly. ---
    const float playerSpeed = std::hypot(playerVel.x, playerVel.y);
    if (playerSpeed > FOLLOW_DIR_ENTER_SPEED)
    {
        m_playerMoving = true;
    }
    else if (playerSpeed < FOLLOW_DIR_EXIT_SPEED)
    {
        m_playerMoving = false;
    }

    if (m_playerMoving)
    {
        const Vector2 measured{ playerVel.x / playerSpeed, playerVel.y / playerSpeed };
        const float k = std::min(1.0f, dt * FOLLOW_DIR_SMOOTH);
        m_playerDir.x += (measured.x - m_playerDir.x) * k;
        m_playerDir.y += (measured.y - m_playerDir.y) * k;
        const float dirLen = std::hypot(m_playerDir.x, m_playerDir.y);
        if (dirLen > 0.0001f)
        {
            m_playerDir.x /= dirLen;
            m_playerDir.y /= dirLen;
        }
        else
        {
            m_playerDir = measured; // degenerate lerp result — snap to measured
        }
        m_hasPlayerDir = true;
    }

    // --- Resolve the follow direction (see header for the fallback chain) ---
    Vector2 dir;
    if (m_hasPlayerDir)
    {
        dir = m_playerDir;
    }
    else
    {
        const float fbLen = std::hypot(fallbackDir.x, fallbackDir.y);
        if (fbLen > 0.0001f)
        {
            dir = { fallbackDir.x / fbLen, fallbackDir.y / fbLen };
        }
        else
        {
            // No motion history at all: hold the enemy's current bearing
            // from the player — a stable anchor that never jitters.
            const float rx = enemyPos.x - playerPos.x;
            const float ry = enemyPos.y - playerPos.y;
            const float rLen = std::hypot(rx, ry);
            dir = (rLen > 0.0001f) ? Vector2{ rx / rLen, ry / rLen }
                                   : Vector2{ 1.0f, 0.0f };
        }
    }

    // --- Anchor point trailing the player, offset into this enemy's lane ---
    const Vector2 perp = { -dir.y, dir.x };
    Vector2 anchor = {
        playerPos.x - dir.x * FOLLOW_DISTANCE + perp.x * lateralOffset,
        playerPos.y - dir.y * FOLLOW_DISTANCE + perp.y * lateralOffset
    };

    // Keep the anchor reachable: clamp inside world bounds (radius inset).
    anchor.x = std::max(-worldHalfW + radius, std::min(anchor.x, worldHalfW - radius));
    anchor.y = std::max(-worldHalfH + radius, std::min(anchor.y, worldHalfH - radius));

    // --- Desired velocity: full speed far away, ramping to zero inside the
    // slowdown band, and exactly zero inside the arrive dead zone. This is
    // what lets the enemy settle instead of orbiting the anchor. ---
    const float toX = anchor.x - enemyPos.x;
    const float toY = anchor.y - enemyPos.y;
    const float dist = std::hypot(toX, toY);

    // The player cruises faster than the enemies' base speed, so the speed
    // cap is raised with a margin over the player's current speed — enough
    // to hold station and close gaps, but never faster than the ceiling.
    // speedCeiling bounds BOTH terms: wave enemies pass a lower cap so the
    // headroom cannot floor them at player pace.
    const float headroom = std::min(playerSpeed * FOLLOW_SPEED_HEADROOM, speedCeiling);
    const float effectiveMaxSpeed = std::min(std::max(maxSpeed, headroom), speedCeiling);

    float desiredSpeed = 0.0f;
    if (dist > FOLLOW_ARRIVE_DIST)
    {
        const float band = FOLLOW_SLOWDOWN_DIST - FOLLOW_ARRIVE_DIST;
        const float frac = std::min(1.0f, (dist - FOLLOW_ARRIVE_DIST) / band);
        desiredSpeed = effectiveMaxSpeed * frac;
    }

    Vector2 desiredVel{ 0.0f, 0.0f };
    if (dist > 0.0001f && desiredSpeed > 0.0f)
    {
        desiredVel = { toX / dist * desiredSpeed, toY / dist * desiredSpeed };
    }

    // --- Player separation boundary: non-damaging soft repulsion. Inside
    // FOLLOW_PLAYER_SEPARATION the desired velocity gains a direct push
    // away from the player plus a tangential slide (signed to keep the
    // enemy curving the same way it was already heading), so the ship
    // arcs smoothly around the player instead of passing through or
    // stopping dead. The weight fades to zero at the boundary, so there
    // is no switching and no oscillation. ---
    const float sdx = enemyPos.x - playerPos.x;
    const float sdy = enemyPos.y - playerPos.y;
    const float sdist = std::hypot(sdx, sdy);
    if (sdist < FOLLOW_PLAYER_SEPARATION)
    {
        Vector2 away = (sdist > 0.001f)
            ? Vector2{ sdx / sdist, sdy / sdist }
            : Vector2{ -dir.x, -dir.y }; // degenerate: push toward the anchor side

        const float w = 1.0f - sdist / FOLLOW_PLAYER_SEPARATION; // 0 edge -> 1 center
        desiredVel.x += away.x * effectiveMaxSpeed * FOLLOW_SEPARATION_PUSH * w;
        desiredVel.y += away.y * effectiveMaxSpeed * FOLLOW_SEPARATION_PUSH * w;

        Vector2 tangent = { -away.y, away.x };
        if (tangent.x * desiredVel.x + tangent.y * desiredVel.y < 0.0f)
        {
            tangent.x = -tangent.x;
            tangent.y = -tangent.y;
        }
        desiredVel.x += tangent.x * effectiveMaxSpeed * FOLLOW_SEPARATION_SLIDE * w;
        desiredVel.y += tangent.y * effectiveMaxSpeed * FOLLOW_SEPARATION_SLIDE * w;
    }

    // --- Acceleration-limited velocity change: the enemy speeds up and
    // brakes smoothly instead of snapping to a new velocity each frame.
    // Deceleration is stronger so stops feel planted, not floaty. ---
    const float currentSpeed = std::hypot(m_velocity.x, m_velocity.y);
    const float rate = (desiredSpeed < currentSpeed) ? FOLLOW_DECEL : FOLLOW_ACCEL;
    const float maxDelta = rate * dt;

    float dvx = desiredVel.x - m_velocity.x;
    float dvy = desiredVel.y - m_velocity.y;
    const float dvLen = std::hypot(dvx, dvy);
    if (dvLen > maxDelta && dvLen > 0.0001f)
    {
        const float s = maxDelta / dvLen;
        dvx *= s;
        dvy *= s;
    }
    m_velocity.x += dvx;
    m_velocity.y += dvy;

    // Soft speed cap: separation repulsion may briefly push past the follow
    // speed, but never beyond a sane ceiling.
    const float vCap = effectiveMaxSpeed * 1.5f;
    const float vLen = std::hypot(m_velocity.x, m_velocity.y);
    if (vLen > vCap && vLen > 0.0001f)
    {
        const float s = vCap / vLen;
        m_velocity.x *= s;
        m_velocity.y *= s;
    }

    return m_velocity;
}
