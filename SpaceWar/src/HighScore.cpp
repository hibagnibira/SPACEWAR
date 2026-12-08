// HighScore.cpp
// Purpose: Plain-text persistence for the best-run record. Uses only
// the C++ standard library so no extra dependencies are introduced;
// every read is validated so a missing, empty, or corrupt file simply
// means "no record" rather than garbage values.

#include "HighScore.h"

#include <fstream>

HighScore::HighScore()
    : m_bestScore(-1)
    , m_bestTime(0.0f)
    , m_hasRecord(false)
{
    Load();
}

bool HighScore::SubmitRun(int score, float timeSeconds)
{
    // Only a strictly better score replaces the record — an equal score
    // keeps the earlier achievement (and its earlier timestamp).
    if (m_hasRecord && score <= m_bestScore)
    {
        return false;
    }

    m_bestScore = score;
    m_bestTime = timeSeconds;
    m_hasRecord = true;
    Save();
    return true;
}

void HighScore::Load()
{
    std::ifstream file(SAVE_FILE);
    if (!file.is_open())
    {
        return; // no record yet — defaults already set
    }

    int   score = -1;
    float timeSeconds = 0.0f;
    file >> score >> timeSeconds;

    // A valid record needs both fields; a negative score or negative
    // time means the file was hand-edited or corrupted — ignore it.
    // A missing/empty file simply fails the extraction and leaves the
    // defaults in place.
    if (file && score >= 0 && timeSeconds >= 0.0f)
    {
        m_bestScore = score;
        m_bestTime = timeSeconds;
        m_hasRecord = true;
    }
}

void HighScore::Save() const
{
    std::ofstream file(SAVE_FILE, std::ios::trunc);
    if (!file.is_open())
    {
        return; // read-only location etc. — record stays in memory only
    }
    file << m_bestScore << ' ' << m_bestTime << '\n';
}
