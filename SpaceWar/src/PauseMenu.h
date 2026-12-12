// ----------------------------------------------------------------------------
// PauseMenu.h — SPACEWAR in-game pause overlay
//
// Owns the centred pause menu shown while gameplay is frozen: three
// options (RESUME / OPTIONS / MENU), the shared OptionsPanel for
// the OPTIONS entry, and the return-to-main-menu confirmation dialog.
// Like MainMenu it reports a single Action per Update() so Game performs
// the real state transition; the menu never touches gameplay objects.
//
// Visual style: the new full-menus package — "pause menu.png"
// supplies the PAUSE/VICTORY/GAME OVER title banners and the
// RESUME/OPTIONS/MENU button strips with their labels baked into the
// art (rows = button states: normal then selected). The confirm dialog keeps the
// shared UiKit panel + kit buttons since the package provides no
// YES/NO art.
// ----------------------------------------------------------------------------
#pragma once

#include "raylib.h"
#include "OptionsPanel.h"

// In-game pause overlay: RESUME / OPTIONS / MENU plus
// the main-menu confirmation dialog.
class PauseMenu
{
public:
    // Result of one Update() call. Game maps these onto real state
    // changes — the menu itself never touches gameplay objects.
    enum class Action
    {
        None,
        Resume,       // RESUME chosen: close the menu, continue the run
        QuitToMenu    // YES on the confirm dialog: discard run -> Main Menu
    };

private:
    // Which title banner the sheet shows. Only Pause is wired today —
    // Victory/GameOver exist so the same panel can wear those titles
    // when those end states get their own menu flow.
    enum class Message { Pause, Victory, GameOver };

    // Which sub-panel is open over the option list (None = top level).
    enum class Panel { None, Options, Confirm };

    Texture2D m_sheet{};  // "pause menu.png" — banners + button strips
    bool      m_ready = false;

    int      m_selection = 0;      // 0=RESUME 1=OPTIONS 2=MAIN MENU
    Panel    m_panel = Panel::None;
    Message  m_message = Message::Pause;
    int      m_confirmSelection = 1; // 0=YES 1=NO — defaults to the safe NO

    // OPTIONS entry: the SAME OptionsPanel implementation the Main Menu
    // uses — identical appearance, pending/applied settings flow, and
    // X/APPLY close behaviour. Closing it returns here, not to gameplay.
    OptionsPanel m_options;

    // Last polled mouse position — hover only re-asserts selection when
    // the cursor actually moves, so keyboard navigation is never snapped
    // back by a stationary pointer (same rule as MainMenu).
    Vector2 m_lastMousePos{ -1.0f, -1.0f };

    void LoadAssets();
    Action Activate(int index);

    // Screen-space layout shared by Update (hit tests) and Draw.
    struct Layout
    {
        float cx = 0.0f;             // horizontal centre of the column
        float titleY = 0.0f;
        Rectangle button[3]{};       // hit/draw bounds per option (sprite aspect)
        Rectangle title{};           // title banner draw rect
        Rectangle panel{};           // confirm dialog bounds
        Rectangle yes{}, no{};       // confirm dialog buttons
    };
    Layout ComputeLayout() const;

public:
    PauseMenu();
    ~PauseMenu();

    PauseMenu(const PauseMenu&) = delete;
    PauseMenu& operator=(const PauseMenu&) = delete;

    // Reset to the top-level option list — call each time the menu opens.
    // message selects which title banner is shown (defaults to PAUSE).
    void Open(Message message = Message::Pause);

    // True while the modal OPTIONS panel owns ESC — Game must yield the
    // key so the panel can close itself and return here instead of
    // quitting the application.
    bool HandlesEscapeKey() const { return m_panel == Panel::Options; }

    Action Update(float dt);
    void   Draw() const;
};
