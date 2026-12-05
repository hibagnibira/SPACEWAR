// UnlockProgress.cpp
// Purpose: Session-scoped unlock registry. Pure in-memory bitmask —
// deliberately NO file/profile persistence: every reward resets when a
// new game session begins.

#include "UnlockProgress.h"

UnlockProgress::UnlockProgress()
    : m_unlockedMask(0)
{
}

void UnlockProgress::Unlock(SessionReward reward)
{
    const int bit = static_cast<int>(reward);
    if (bit < 0 || bit >= static_cast<int>(SessionReward::COUNT))
    {
        return;
    }
    m_unlockedMask |= (uint32_t{ 1 } << bit);
}

bool UnlockProgress::IsUnlocked(SessionReward reward) const
{
    const int bit = static_cast<int>(reward);
    if (bit < 0 || bit >= static_cast<int>(SessionReward::COUNT))
    {
        return false;
    }
    return (m_unlockedMask & (uint32_t{ 1 } << bit)) != 0;
}

void UnlockProgress::ResetSession()
{
    m_unlockedMask = 0;
}
