// ----------------------------------------------------------------------------
// GameOverMenu.h — SPACEWAR GAME OVER menu (third-life loss)
//
// Dedicated end-of-run menu built on "game over assets.png": the sheet
// supplies the GAME OVER title banner, three tabs (STATS / MAIN MENU /
// QUIT) in inactive and activated states, and a small footer emblem.
// Like PauseMenu it reports a single Action per Update() so Game
// performs the real state transition; the menu never touches gameplay
// objects.
//
// STATS opens an internal placeholder panel that keeps the finished
// run's score/playtime available for the future statistics screen —
// no invented statistics are shown.
// ----------------------------------------------------------------------------
#pragma once

#include "raylib.h"

// GAME OVER end screen: asset tab strip (STATS / MAIN MENU /
// QUIT) reporting one Action per Update.
class GameOverMenu
{
public:
    // Result of one Update() call. Game maps these onto real state
    // changes — the menu itself never touches gameplay objects.
    enum class Action
    {
        None,
        QuitToMenu,  // MAIN MENU tab: discard run -> Main Menu
        Quit         // QUIT tab: exit the application
    };

private:
    // Which sub-panel is open over the tab strip.
    enum class Panel { Tabs, Stats };

    // Screen-space geometry shared by Update (hit-test) and Draw.
    struct Layout
    {
        Rectangle title;
        Rectangle tab[3];
        Rectangle footer;
        Rectangle statsPanel;
        float     cx;
    };

    Texture2D m_sheet{};  // "game over assets.png"
    bool      m_ready = false;

    int      m_score = 0;        // finished run's final score
    int      m_timeSeconds = 0;  // finished run's playtime, whole seconds

    int      m_selection = 0;    // 0=STATS 1=MAIN MENU 2=QUIT
    Panel    m_panel = Panel::Tabs;
    Vector2  m_lastMousePos{ -1.0f, -1.0f };

    void LoadAssets();
    Layout ComputeLayout() const;

public:
    GameOverMenu();
    ~GameOverMenu();

    // Arm with the finished run's data — call once when the menu opens.
    void Open(int finalScore, int finalTimeSeconds);

    // Mouse + keyboard navigation; returns a one-shot Action.
    Action Update();
    void   Draw() const;
};
