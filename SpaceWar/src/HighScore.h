// HighScore.h
// Purpose: Persistent best-run record for SPACEWAR. Stores the highest
// score ever reached together with the overall gameplay time recorded
// at that run's end, in a small plain-text file next to the executable
// so records survive closing and reopening the game. The future
// intro/menu system reads the public fields directly — no accessors.
//
// File format (highscore.txt, one line):
//   <best score> <best time seconds>
// Missing, empty, or malformed files are treated as "no record".

#pragma once

// Persistent best-run record (score + time) in
// highscore.txt next to the executable.
class HighScore
{
public:
    // Loads any existing record from disk (safe on missing/bad files).
    HighScore();

    // Records a finished run. When the score beats the stored best the
    // record is updated and written to disk immediately. Returns true
    // only when a new record was set — ties keep the earlier record.
    bool SubmitRun(int score, float timeSeconds);

    int   m_bestScore;    // -1 when no valid record exists
    float m_bestTime;     // overall gameplay seconds of the record run
    bool  m_hasRecord;

private:
    static constexpr const char* SAVE_FILE = "highscore.txt";

    void Load();
    void Save() const;
};
