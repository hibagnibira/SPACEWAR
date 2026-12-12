// UnlockProgress.h
// Purpose: Session-based unlock registry for meta-progression rewards.
//          Tracks which rewards the player has earned during the CURRENT
//          game session only — nothing is written to disk, so every new
//          process/session starts fully locked.
//
// The registry is generic: rewards are identified by SessionReward, so
// future unlockables (E shield, new weapons, etc.) join the same
// mechanism with one enum entry — no per-reward save format or parallel
// unlock system required.
//
// Usage:
//   UnlockProgress unlocks;          // fresh session: all locked
//   unlocks.Unlock(SessionReward::Weapon5);   // on genuine completion
//   unlocks.IsUnlocked(SessionReward::Weapon5); // const query
//   unlocks.ResetSession();          // new session boundary (all locked)

#pragma once

#include <cstdint>

// Every session-scoped reward the game can grant. Add new rewards here —
// the bitmask storage and queries need no other changes.
enum class SessionReward
{
    Weapon5 = 0,          // Wave-2 reward
    AccelerationBar,      // Wave-2 reward
    DamageStones,         // Wave-4 unlock: Damage Booster pickups
    EnergyWave,           // Wave-4 unlock: Energy Stone charge + Q wave
    TimeSlow,             // Wave-4 genuine-completion unlock: A-ability
    OrbitSplash,          // Wave-4 genuine-completion unlock: O-ability
    TeleportGalaxy,       // Wave-5 completion unlock: boss-reward galaxy
    MagnetStone,          // Wave-5 completion unlock: pickup-radius stone
    // DirectionalShield, // (future) — migrate the E-shield unlock here
    COUNT
};

// Session unlock registry: which SessionRewards have been
// earned this run; nothing persists to disk.
class UnlockProgress
{
public:
    UnlockProgress();

    // Grants a reward for the rest of the session. Idempotent — granting
    // an already-unlocked reward is a no-op, so the completion event can
    // never double-fire its effects.
    void Unlock(SessionReward reward);

    // Const query — same style as IsDestroyed()/IsCriticalHealth().
    bool IsUnlocked(SessionReward reward) const;

    // New-session boundary: clears every session unlock/redemption state.
    // The constructor already starts empty; this exists for any future
    // in-process restart flow.
    void ResetSession();

private:
    uint32_t m_unlockedMask; // one bit per SessionReward
};
