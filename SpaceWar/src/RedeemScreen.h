// ----------------------------------------------------------------------------
// RedeemScreen.h — SPACEWAR wave-reward redeem overlay
//
// Owns the modal reward screen shown right after a wave is completed:
// the reward cards for THAT wave only, dealt from "redeem system.png"
// (Assets/Waves). Cards are clickable — a click opens that reward's
// information panel (name, description, statistics); LEFT ARROW returns
// to the card row.
// Clicking outside the cards dismisses the screen; afterwards LEFT ARROW
// can reopen the same card set once a 10-second cooldown has elapsed.
//
// Like PauseMenu it reports nothing — Game owns the freeze: while
// IsOpen() is true, Game::Update suspends every gameplay update, so the
// completed wave's state, score, and timers simply hold their values.
// ----------------------------------------------------------------------------
#pragma once

#include "raylib.h"

#include <vector>

// Wave-reward overlay: reward cards, info panels, and
// the post-dismiss LEFT-ARROW reopen cooldown.
class RedeemScreen
{
public:
    RedeemScreen();
    ~RedeemScreen();

    RedeemScreen(const RedeemScreen&) = delete;
    RedeemScreen& operator=(const RedeemScreen&) = delete;

    // Show the reward cards for a completed wave (1..5). Opens the modal
    // screen and records the set as the latest redeemable rewards.
    void Open(int completedWave);

    // Per-frame update — call every frame during gameplay. Ticks the
    // reopen cooldown, handles card/info/dismiss input while open, and
    // reopens the latest set on LEFT ARROW once the cooldown has elapsed.
    void Update(float dt);

    void Draw() const;

    // True while ANY part of the screen is visible — entrance, hold, or
    // exit animation. Game freezes gameplay and shows the OS cursor for
    // the whole span and only resumes once Anim reaches Closed.
    bool IsOpen() const { return m_anim != Anim::Closed; }

private:
    // Which sub-state is showing over the card row.
    enum class Panel { Cards, Info };

    // Reveal lifecycle: Closed (fully hidden, gameplay live) -> Enter
    // (darken + pink glow + cards fade/scale in) -> Hold (interactive)
    // -> Exit (cards fade, glow dissolves, overlay lifts) -> Closed.
    // IsOpen() covers Enter/Hold/Exit so Game freezes gameplay for the
    // whole animation, not just the interactive hold.
    enum class Anim { Closed, Enter, Hold, Exit };

    Texture2D m_sheet{};   // "redeem system.png" — reward card sprites
    bool      m_ready = false;

    Anim  m_anim = Anim::Closed;
    float m_animTimer = 0.0f;   // seconds inside the current Anim state
    Panel m_panel = Panel::Cards;

    std::vector<int> m_cards;      // sheet indices for the shown wave
    int              m_hoverCard = -1;
    int              m_infoCard  = -1;

    // Latest redeemable set — survives closing so LEFT ARROW can reopen
    // exactly the same cards without re-granting anything.
    std::vector<int> m_lastCards;
    float m_reopenCooldown = 0.0f; // seconds until LEFT may reopen

    void LoadAssets();

    // Information sub-state: name + wrapped description + stat lines +
    // optional note for the card under m_infoCard, drawn over the card
    // row inside the darker veil.
    void DrawInfoPanel(float sw, float sh) const;

    // Screen-space card layout shared by Update (hit tests) and Draw.
    struct Layout
    {
        Rectangle card[3]{};  // draw/hit bounds per shown card (aspect kept)
        int       count = 0;
    };
    Layout ComputeLayout() const;
};
