// EnemyBomber.cpp
// Purpose: Implements the methods declared in EnemyBomber.h.
//
// Phase 1 scope: slow wandering inside a fixed region around the spawn
// point — fully independent of the player. No chasing, no keep-away,
// no camera dependence in normal mode, no contact attempts.
// Bomb attacks: one at a time on a cooldown while the player is in range.

#include "EnemyBomber.h"
#include <algorithm>
#include <cmath>
#include <string>

EnemyBomber::EnemyBomber(Vector2 spawnPos, float size)
    : position(spawnPos)
    , radius(size)
    , m_destination(spawnPos) // first Update() immediately picks a real one
    , m_health(ENEMY3_MAX_HEALTH)
    , m_destroyed(false)
    , m_attackTimer(ENEMY3_ATTACK_INTERVAL)
    , m_bombRequested(false)
    , m_facing{ 1.0f, 0.0f }
    , m_visualVariant(0)
    , m_waveMode(false)
    , m_avoidSmooth{ 0.0f, 0.0f }
    , m_heading{ 1.0f, 0.0f }
    , m_homePos(spawnPos)
    , m_hitFlashTimer(0.0f)
{
    LoadVisuals(0);
}

// ----------------------------------------------------------------------------
// Type 3 skin table: Pack 3 (Nautolan) hull + engine strips.
// Variants: 0 = Frigate, 1 = Bomber, 2 = Battlecruiser, 3 = Dreadnought.
// ----------------------------------------------------------------------------
namespace
{
    struct BomberSkin { const char* hull; const char* engine; };

    const BomberSkin ENEMY3_SKINS[] = {
        // Frigate
        { "enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Designs - Base/PNGs/Nautolan Ship - Frigate - Base.png",
          "enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Engine Effects/PNGs/Nautolan Ship - Frigate - Engine Effect.png" },
        // Bomber
        { "enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Designs - Base/PNGs/Nautolan Ship - Bomber - Base.png",
          "enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Engine Effects/PNGs/Nautolan Ship - Bomber - Engine Effect.png" },
        // Battlecruiser
        { "enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Designs - Base/PNGs/Nautolan Ship - Battlecruiser - Base.png",
          "enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Engine Effects/PNGs/Nautolan Ship - Battlecruiser - Engine Effect.png" },
        // Dreadnought — the designated Type 3 hull (Nautolan - Ships Preview)
        { "enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Designs - Base/PNGs/Nautolan Ship - Dreadnought - Base.png",
          "enemy 3/Foozle_2DS0014_Void_EnemyFleet_3/Nautolan/Engine Effects/PNGs/Nautolan Ship - Dreadnought - Engine Effect.png" },
    };
    constexpr int ENEMY3_SKIN_COUNT = static_cast<int>(sizeof(ENEMY3_SKINS) / sizeof(ENEMY3_SKINS[0]));
}

void EnemyBomber::LoadVisuals(int variant)
{
    if (variant < 0 || variant >= ENEMY3_SKIN_COUNT) variant = 0;
    const BomberSkin& skin = ENEMY3_SKINS[variant];
    m_visualVariant = variant;

    // TryLoadTexture resolves "assets/" then "../../assets/" prefixes.
    m_visual.Load(("enemies/" + std::string(skin.hull)).c_str(),
                  ("enemies/" + std::string(skin.engine)).c_str());
}

void EnemyBomber::SetVisualVariant(int variant)
{
    LoadVisuals(variant);
}

void EnemyBomber::SetWaveBehavior(bool wave)
{
    m_waveMode = wave;
}

// ----------------------------------------------------------------------------
// PickNewDestination
// Random point anywhere inside the world bounds (margin-inset).
// ----------------------------------------------------------------------------
void EnemyBomber::PickNewDestination(float minX, float minY, float maxX, float maxY)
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
// Wander a fixed region centered on m_homePos (the spawn point) at a slow
// pace — the player never influences direction, destination, or turning.
// World-boundary steering and a hard clamp keep it inside the arena.
// ----------------------------------------------------------------------------
void EnemyBomber::Update(float dt, Vector2 playerPos, const Camera2D& camera,
                         float worldWidth, float worldHeight, bool playerDead,
                         Vector2 avoidDir)
{
    if (dt <= 0.0f || IsDestroyed()) return;

    // Hit flash decay (visual only).
    if (m_hitFlashTimer > 0.0f)
    {
        m_hitFlashTimer -= dt;
        if (m_hitFlashTimer < 0.0f) m_hitFlashTimer = 0.0f;
    }

    // Wander bounds: wave mode keeps the Bomber inside the camera's visible
    // area plus a small margin (it may drift slightly off-screen but can
    // never be lost); normal mode uses a fixed window centered on its own
    // spawn point — never on the player. Infinite world: position clamps
    // still use the symmetric worldWidth/worldHeight half-extents as a
    // safety net.
    float minX, minY, maxX, maxY;
    if (m_waveMode)
    {
        const float halfViewW = camera.offset.x / camera.zoom;
        const float halfViewH = camera.offset.y / camera.zoom;
        const float m = ENEMY3_WAVE_VIEW_MARGIN;
        minX = camera.target.x - halfViewW - m;
        minY = camera.target.y - halfViewH - m;
        maxX = camera.target.x + halfViewW + m;
        maxY = camera.target.y + halfViewH + m;
    }
    else
    {
        const float wanderRange = 8000.0f;
        minX = m_homePos.x - wanderRange + ENEMY3_BOUNDARY_MARGIN + radius;
        minY = m_homePos.y - wanderRange + ENEMY3_BOUNDARY_MARGIN + radius;
        maxX = m_homePos.x + wanderRange - ENEMY3_BOUNDARY_MARGIN - radius;
        maxY = m_homePos.y + wanderRange - ENEMY3_BOUNDARY_MARGIN - radius;
    }

    // Repick destination on arrival or if it somehow left the bounds
    const float toDestX = m_destination.x - position.x;
    const float toDestY = m_destination.y - position.y;
    const bool arrived = std::hypot(toDestX, toDestY) <= ENEMY3_ARRIVE_DISTANCE;
    const bool destOutside = m_destination.x < minX || m_destination.x > maxX ||
                             m_destination.y < minY || m_destination.y > maxY;
    if (arrived || destOutside)
    {
        PickNewDestination(minX, minY, maxX, maxY);
    }

    // --- Direction toward destination (normalized) ---
    float dirX = m_destination.x - position.x;
    float dirY = m_destination.y - position.y;
    const float len = std::hypot(dirX, dirY);
    if (len > 0.0001f)
    {
        dirX /= len;
        dirY /= len;
    }

    // Player distance — used ONLY by the bomb attack range gate below.
    // Movement itself never references the player.
    const float pdx = position.x - playerPos.x;
    const float pdy = position.y - playerPos.y;
    const float pdist = std::hypot(pdx, pdy);

    // --- Hazard avoidance: Game's summed repulsion from asteroids and
    // other enemies. The raw hint is exponentially smoothed and magnitude-
    // clamped — dozens of hazards entering/leaving range would otherwise
    // flip the net direction every frame (visible jitter). The smoothed
    // vector biases the wander; genuine contacts still trigger mutual
    // destruction. ---
    {
        const float avoidLerp = 1.0f - std::exp(-8.0f * dt);
        m_avoidSmooth.x += (avoidDir.x - m_avoidSmooth.x) * avoidLerp;
        m_avoidSmooth.y += (avoidDir.y - m_avoidSmooth.y) * avoidLerp;
        const float smoothLen = std::hypot(m_avoidSmooth.x, m_avoidSmooth.y);
        if (smoothLen > ENEMY3_AVOID_MAX && smoothLen > 0.0001f)
        {
            const float s = ENEMY3_AVOID_MAX / smoothLen;
            m_avoidSmooth.x *= s;
            m_avoidSmooth.y *= s;
        }
        dirX += m_avoidSmooth.x;
        dirY += m_avoidSmooth.y;
    }

    // --- Bomb attack: one bomb at a time on a cooldown. Normal mode only
    // launches while the player is inside attack range; wave mode drops the
    // range gate entirely (the camera bounds already keep the Bomber near
    // the player) so the 6s cadence is exact. This is the ONLY place
    // playerPos influences Update — attack gating, never movement.
    // Game reads m_bombRequested (friendship) and spawns the actual Bomb. ---
    const bool canAttack = m_waveMode ? !playerDead
                                      : (!playerDead && pdist < ENEMY3_ATTACK_RANGE);
    if (canAttack)
    {
        m_attackTimer -= dt;
        if (m_attackTimer <= 0.0f)
        {
            m_bombRequested = true;
            m_attackTimer = m_waveMode ? ENEMY3_WAVE_ATTACK_INTERVAL
                                       : ENEMY3_ATTACK_INTERVAL;
        }
    }

    // --- Smooth boundary steering: bias direction inward near edges ---
    if (position.x < -worldWidth + ENEMY3_BOUNDARY_MARGIN)
    {
        dirX += ENEMY3_BOUNDARY_STEER * ((-worldWidth + ENEMY3_BOUNDARY_MARGIN) - position.x) / ENEMY3_BOUNDARY_MARGIN;
    }
    else if (position.x > worldWidth - ENEMY3_BOUNDARY_MARGIN)
    {
        dirX -= ENEMY3_BOUNDARY_STEER * (position.x - (worldWidth - ENEMY3_BOUNDARY_MARGIN)) / ENEMY3_BOUNDARY_MARGIN;
    }
    if (position.y < -worldHeight + ENEMY3_BOUNDARY_MARGIN)
    {
        dirY += ENEMY3_BOUNDARY_STEER * ((-worldHeight + ENEMY3_BOUNDARY_MARGIN) - position.y) / ENEMY3_BOUNDARY_MARGIN;
    }
    else if (position.y > worldHeight - ENEMY3_BOUNDARY_MARGIN)
    {
        dirY -= ENEMY3_BOUNDARY_STEER * (position.y - (worldHeight - ENEMY3_BOUNDARY_MARGIN)) / ENEMY3_BOUNDARY_MARGIN;
    }

    // Re-normalize after adding steering biases -> the DESIRED direction.
    const float steerLen = std::hypot(dirX, dirY);
    Vector2 desired = m_heading; // no steer input: hold current heading
    if (steerLen > 0.0001f)
    {
        desired = { dirX / steerLen, dirY / steerLen };
    }

    // --- Turn-rate limited heading: the ship's actual travel direction
    // eases toward the desired vector instead of snapping to it. This is
    // the core of smooth movement — destination repicks, avoidance swings,
    // boundary steering, and bound clamps can no longer change velocity
    // instantaneously; every turn is a gradual curve. ---
    {
        const float turnLerp = 1.0f - std::exp(-ENEMY3_TURN_RATE * dt);
        m_heading.x += (desired.x - m_heading.x) * turnLerp;
        m_heading.y += (desired.y - m_heading.y) * turnLerp;
        const float headLen = std::hypot(m_heading.x, m_heading.y);
        if (headLen > 0.0001f)
        {
            m_heading.x /= headLen;
            m_heading.y /= headLen;
        }
        else
        {
            m_heading = { 1.0f, 0.0f };
        }
    }

    // Render-only: the sprite faces the ACTUAL smoothed travel direction.
    m_facing = m_heading;

    // --- Move along the smoothed heading (frame-rate independent) ---
    position.x += m_heading.x * ENEMY3_SPEED * dt;
    position.y += m_heading.y * ENEMY3_SPEED * dt;

    // --- Hard safety clamp: world bounds normally; the wave wander bounds
    // (view + margin) in wave mode so the ship can never be lost. ---
    if (m_waveMode)
    {
        position.x = std::max(minX + radius, std::min(position.x, maxX - radius));
        position.y = std::max(minY + radius, std::min(position.y, maxY - radius));
    }
    else
    {
        position.x = std::max(-worldWidth + radius, std::min(position.x, worldWidth - radius));
        position.y = std::max(-worldHeight + radius, std::min(position.y, worldHeight - radius));
    }
}

void EnemyBomber::Draw() const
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
        m_visual.Draw(position, angle, ENEMY3_DRAW_SIZE, tint);
        if (flashing)
        {
            // DrawTexturePro tint only multiplies (darkens) — add a second
            // additive pass so the sprite genuinely brightens purple.
            BeginBlendMode(BLEND_ADDITIVE);
            m_visual.Draw(position, angle, ENEMY3_DRAW_SIZE, tint);
            EndBlendMode();
        }
        return;
    }

    // Fallback: purple triangle — distinct from red/orange Type 1/2 circles —
    // flashes bright purple on hit like the sprite path.
    const Vector2 p1 = { position.x, position.y - radius * 1.3f };
    const Vector2 p2 = { position.x - radius, position.y + radius };
    const Vector2 p3 = { position.x + radius, position.y + radius };
    DrawTriangle(p1, p2, p3,
                 flashing ? ENEMY_HIT_FLASH_TINT : Color{ 170, 80, 220, 255 });
    DrawTriangleLines(p1, p2, p3, Color{ 90, 30, 130, 255 });
}

bool EnemyBomber::Touches(Vector2 otherPos, float otherRadius) const
{
    const float dx = position.x - otherPos.x;
    const float dy = position.y - otherPos.y;
    const float reach = radius + otherRadius;
    return (dx * dx + dy * dy) <= (reach * reach);
}

void EnemyBomber::TakeDamage(float damageAmount)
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

void EnemyBomber::Destroy()
{
    // Environmental kill (ram / mutual destruction): the hull is lost but
    // m_health keeps whatever player damage it had already taken, so the
    // respawn returns it wounded instead of at full HP.
    m_destroyed = true;
}

void EnemyBomber::NotifyHit()
{
    if (!IsDestroyed())
    {
        m_hitFlashTimer = ENEMY_HIT_FLASH_DURATION;
    }
}

bool EnemyBomber::IsDestroyed() const
{
    return m_destroyed || m_health <= 0.0f;
}

float EnemyBomber::DistanceTo(Vector2 worldPos) const
{
    return std::hypot(position.x - worldPos.x, position.y - worldPos.y);
}

void EnemyBomber::ResetTo(Vector2 spawnPos)
{
    // Reposition for spawning: new position, wander destination, and a new
    // home anchor — the wander region follows the spawn point, not the
    // player. Health is preserved (unlike a full respawn, which is a later
    // phase).
    position = spawnPos;
    m_destination = spawnPos;
    m_homePos = spawnPos;
}

void EnemyBomber::RespawnAt(Vector2 spawnPos)
{
    // Respawn after destruction: new world position and clean wander
    // state — behaves like a new Bomber, with m_waveMode preserved by the
    // caller. Health is preserved across ENVIRONMENTAL deaths (Destroy()
    // left it untouched) so accumulated player damage carries over; only
    // a genuine player kill — health at 0 — restores a fresh hull.
    // There is never more than one Bomber — Game reuses this same instance.
    position = spawnPos;
    m_destination = spawnPos;
    m_homePos = spawnPos;
    m_destroyed = false;
    if (m_health <= 0.0f)
    {
        m_health = ENEMY3_MAX_HEALTH;
    }
    m_hitFlashTimer = 0.0f;
    // Fresh bomber: first bomb after one full interval of the active mode.
    m_attackTimer = m_waveMode ? ENEMY3_WAVE_ATTACK_INTERVAL
                               : ENEMY3_ATTACK_INTERVAL;
    m_bombRequested = false;
    m_avoidSmooth = { 0.0f, 0.0f };
    m_heading = { 1.0f, 0.0f };
}
