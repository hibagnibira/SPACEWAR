// ----------------------------------------------------------------------------
// ScorePanel.h — SPACEWAR SCORE panel
//
// Self-contained modal panel extracted in the same style as OptionsPanel
// so the Main Menu opens it through the same Panel flow: Open() reloads
// the persistent record, Update() reports Closed on BACK, Draw() renders
// with the new full-menus "score menu assets.png" sheet (title banner,
// table header/row plates, BACK button). It only READS the existing
// HighScore record — no scoring or storage logic lives here.
// ----------------------------------------------------------------------------
#pragma once

#include "HighScore.h"
#include "raylib.h"

// SCORE panel: leaderboard view of the persistent
// HighScore record; read-only.
class ScorePanel
{
public:
    // Result of one Update() call. Closed means the panel dismissed
    // itself (BACK button) and the owner should return to whatever menu
    // hosted it.
    enum class Result { None, Closed };

private:
    // Snapshot of the persistent record, reloaded every time the panel
    // opens so a record set during the previous run is always current.
    HighScore m_record;

    // "score menu assets.png" — title banner, table plates, BACK button.
    Texture2D m_sheet{};

    void LoadAssets();

    Rectangle PanelRect() const;
    Rectangle BackRect(Rectangle panel) const;
    Rectangle CloseRect(Rectangle panel) const;

    Result UpdateContent(Rectangle panel, Rectangle back) const;
    void   DrawContent(Rectangle panel, Rectangle back) const;

public:
    ScorePanel();
    ~ScorePanel();

    // Reload the record from disk — call each time the panel is shown.
    void Open();

    // Mouse-only interaction; returns Closed when the panel dismisses.
    Result Update();
    void   Draw() const;
};
