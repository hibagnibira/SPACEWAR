// FollowSteering.h
// Purpose: Shared follow-behind movement logic for Enemy Type 1 and
// EnemyInterceptor (Type 2). Both enemies steer toward an anchor point
// trailing the player's motion instead of chasing the player's position.
//
// The class owns the smoothed velocity state so acceleration, deceleration,
// and the last meaningful player travel direction persist across frames —
// this is what prevents jitter when the player slows, stops, or turns.
//
// Anchor = playerPos - playerDir * FOLLOW_DISTANCE + perpendicular * lane.
// The lane offset gives each enemy type its own slot so they do not stack
// on the same point; enemy-to-enemy separation still applies on top.
//
// Player direction resolution order:
//   1. Current velocity, while |playerVel| exceeds FOLLOW_DIR_MIN_SPEED.
//   2. The last direction captured while the player was moving (kept while
//      the player coasts or stops — no recalculation from tiny fluctuations).
//   3. fallbackDir supplied by the caller (player facing direction).
//   4. The enemy's current bearing from the player (stable hold position).

#pragma once

#include "raylib.h"

// ----------------------------------------------------------------------------
// Follow-Behind Tuning
// ----------------------------------------------------------------------------
constexpr float FOLLOW_DIR_ENTER_SPEED   = 75.0f;  // px/s — hysteresis: "moving" above this
constexpr float FOLLOW_DIR_EXIT_SPEED    = 30.0f;  // px/s — stays "moving" until below this
constexpr float FOLLOW_DIR_SMOOTH        = 8.0f;   // 1/s — exponential smoothing of travel dir
constexpr float FOLLOW_DISTANCE        = 150.0f; // px — anchor distance behind the player
constexpr float FOLLOW_LANE_SEPARATION = 60.0f;  // px — lateral slot spacing between chasers
constexpr float FOLLOW_ARRIVE_DIST     = 20.0f;  // px — dead zone: full stop inside this
constexpr float FOLLOW_SLOWDOWN_DIST   = 140.0f; // px — speed ramps to 0 across [ARRIVE, SLOWDOWN]
constexpr float FOLLOW_ACCEL           = 700.0f; // px/s^2 — velocity approach rate
constexpr float FOLLOW_DECEL           = 900.0f; // px/s^2 — braking rate (stops faster than it speeds up)
constexpr float FOLLOW_SPEED_HEADROOM   = 1.3f;  // enemy may exceed base speed to hold the anchor
constexpr float FOLLOW_SPEED_CEILING    = 650.0f;// px/s — absolute cap on follow speed
constexpr float FOLLOW_WAVE_SPEED_CAP   = 260.0f;// px/s — hard cap for introductory-wave followers
                                                  // (lower than player cruise speed on purpose:
                                                  //  wave enemies must be visibly slower, and the
                                                  //  player-speed headroom above would otherwise
                                                  //  floor them near 550+ px/s)
constexpr float FOLLOW_PLAYER_SEPARATION = 60.0f; // px — enemy keeps this far from player center
constexpr float FOLLOW_SEPARATION_PUSH   = 1.2f;  // direct repulsion strength (x max speed)
constexpr float FOLLOW_SEPARATION_SLIDE  = 0.7f;  // tangential slide strength (x max speed)

// Shared follow-behind steering: smoothed velocity + anchor
// trailing the player for enemy Types 1 and 2.
class FollowSteering
{
private:
    Vector2 m_velocity;     // smoothed enemy velocity (px/s)
    Vector2 m_playerDir;    // last meaningful player travel direction (unit)
    bool    m_hasPlayerDir; // true once a real player direction was captured
    bool    m_playerMoving; // hysteresis latch: player above the move threshold

public:
    FollowSteering();

    // Advances the follow steering by dt and returns this frame's desired
    // velocity (px/s) for the enemy. The caller applies position += vel*dt
    // and its own boundary/separation handling.
    //
    //   enemyPos / playerPos : world positions
    //   playerVel            : player velocity this frame (px/s)
    //   fallbackDir          : stable direction used only if no player
    //                          direction was ever captured ({0,0} = use
    //                          the enemy's current bearing from the player)
    //   lateralOffset        : perpendicular slot offset from the anchor
    //   maxSpeed             : speed cap for this frame (px/s)
    //   worldHalfW/H, radius : anchor is clamped inside world bounds
    //   speedCeiling         : absolute cap on the effective follow speed —
    //                          also bounds the player-speed headroom term, so
    //                          introductory-wave enemies can be held slower
    //                          than a moving player (defaults to the normal
    //                          FOLLOW_SPEED_CEILING for non-wave callers)
    Vector2 Steer(float dt, Vector2 enemyPos, Vector2 playerPos,
                  Vector2 playerVel, Vector2 fallbackDir,
                  float lateralOffset, float maxSpeed,
                  float worldHalfW, float worldHalfH, float radius,
                  float speedCeiling = FOLLOW_SPEED_CEILING);

    // Clears velocity and direction history (respawn/reset).
    void Reset();
};
