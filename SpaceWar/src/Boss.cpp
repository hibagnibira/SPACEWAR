// Boss.cpp
// Purpose: Implements the methods declared in Boss.h.
//
// This file will contain the logic for boss movement, multi-phase attack
// patterns, health management, phase transitions, and boss health bar rendering.

#include "Boss.h"

Boss::Boss()
    : position{ 0.0f, 0.0f },
      health(500),
      maxHealth(500),
      speed(0.0f),
      texture{},
      currentPhase(1),
      active(false),
      attackCooldown(0.0f)
{
    // Prepare the Dreadnought visual only — boss gameplay remains a stub.
    // TryLoadTexture resolves "assets/" then "../../assets/" prefixes.
    m_visual.Load("enemies/enemy 1/Base/PNGs/Dreadnought Base.png",
                  "enemies/enemy 1/Engine/PNGs/Dreadnought Engine.png");
}

Boss::~Boss()
{
    // TODO: Clean up any boss-specific resources if needed.
}

void Boss::Init()
{
    // TODO: Initialize boss position, health, phase, and active state.
}

void Boss::Update(float deltaTime)
{
    // TODO: Update boss movement, attack cooldown, and check for phase transitions.
    (void)deltaTime;
}

void Boss::Draw() const
{
    // TODO: Render the boss sprite if active.
    if (active && m_visual.IsReady())
    {
        m_visual.Draw(position, 0.0f, BOSS_DRAW_SIZE);
    }
}

void Boss::Attack()
{
    // TODO: Execute attack patterns based on currentPhase.
}

void Boss::TakeDamage(int damage)
{
    // TODO: Subtract damage from health, call ChangePhase() at thresholds, and deactivate if defeated.
    (void)damage;
}

void Boss::ChangePhase()
{
    // TODO: Transition to the next combat phase and adjust attack speed/patterns.
}

bool Boss::IsAlive() const
{
    // TODO: Return true if health > 0 and boss is active.
    return health > 0;
}

void Boss::DrawHealthBar() const
{
    // TODO: Draw the boss health bar at the top or bottom of the screen.
}
