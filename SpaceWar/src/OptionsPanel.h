// ----------------------------------------------------------------------------
// OptionsPanel.h — SPACEWAR AUDIO/CONTROLS options panel
//
// Self-contained modal panel extracted from MainMenu so BOTH the Main
// Menu and the Pause Menu open the exact same implementation: same
// artwork helpers (UiKit panel/inset/focus frame), same pending-vs-applied
// GameSettings flow, same X/APPLY/RESET behaviour. The owner only calls
// Open() when the panel is shown and Update()/Draw() while it is open;
// Update() reports Closed so the owner can drop back to its own menu.
// ----------------------------------------------------------------------------
#pragma once

#include "raylib.h"

// Shared AUDIO/CONTROLS options panel used by Main Menu
// and Pause Menu; pending-vs-applied GameSettings flow.
class OptionsPanel
{
public:
    // Result of one Update() call. Closed means the panel dismissed
    // itself (X close or APPLY commit) and the owner should return to
    // whatever menu hosted it.
    enum class Result { None, Closed };

private:
    // Options category tabs (mouse-only panel — no keyboard nav).
    enum class OptionsCategory { Audio, Controls };

    // PENDING values mirror the APPLIED GameSettings when the panel
    // opens; nothing commits until APPLY is clicked, and closing via X
    // discards them (reopening re-reads applied values).
    OptionsCategory m_optCategory = OptionsCategory::Audio;
    int             m_optMusic = 100, m_optSfx = 100; // pending, 0-100
    int             m_volDrag = -1; // 0 = music slider, 1 = sfx slider

    // Screen-space sub-layout of the panel, shared by Update (hit
    // tests) and Draw so clickable regions match the visuals.
    struct OptionsLayout
    {
        Rectangle tab[2]{};
        Rectangle volBar[2]{};
        Rectangle apply{}, reset{};
    };

    Rectangle PanelRect() const;
    OptionsLayout ComputeOptionsLayout(Rectangle panel) const;
    void InitPending();
    Result UpdateContent(Rectangle panel, Rectangle close);
    void DrawContent(Rectangle panel, Rectangle close) const;

public:
    OptionsPanel() = default;

    // Seed pending values from the applied GameSettings — call each
    // time the panel is about to be shown.
    void Open();

    // Mouse-only interaction; returns Closed when the panel dismisses.
    Result Update();
    void   Draw() const;
};
