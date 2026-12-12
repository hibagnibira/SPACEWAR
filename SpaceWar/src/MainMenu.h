// ----------------------------------------------------------------------------
// MainMenu.h — SPACEWAR title-screen state
//
// Owns the menu artwork (background + button sprite strip), the four
// START/OPTIONS/SCORE/QUIT options, keyboard + mouse navigation, the
// OPTIONS/SCORE panels, and the START fade-out. It reports a
// single Action per Update() so Game can perform the real transition
// (new run / quit) without the menu reaching into gameplay state.
// ----------------------------------------------------------------------------
#pragma once

#include "raylib.h"
#include "OptionsPanel.h"
#include "ScorePanel.h"

#include <vector>

// Title-screen state: artwork, START/OPTIONS/SCORE/QUIT
// navigation, panels, and START fade.
class MainMenu
{
public:
    // Result of one Update() call. Game maps these onto real state
    // changes — the menu itself never touches gameplay objects.
    enum class Action
    {
        None,
        StartGame,   // fade finished: begin a fresh Wave-1 run
        QuitGame     // QUIT chosen: exit the application
    };

private:
    // Which panel is open over the menu (None = closed). Both are the
    // shared self-contained panel implementations (OptionsPanel is also
    // used by the Pause Menu; ScorePanel reads the persistent record).
    enum class Panel { None, Options, Score };

    // Fade-out phase after START is confirmed.
    enum class Phase { Menu, FadeOut };

    Texture2D m_background{}; // static title art (logo baked in)
    Texture2D m_sheet{};      // button normal/selected strips + ship marker
    bool      m_ready = false;

    int   m_selection = 0;    // 0=START 1=OPTIONS 2=SCORE 3=QUIT
    Panel m_panel = Panel::None;
    Phase m_phase = Phase::Menu;
    float m_fadeTimer = 0.0f;

    // Last polled mouse position — hover only re-asserts selection when
    // the cursor actually moves, so keyboard navigation is never snapped
    // back by a stationary pointer.
    Vector2 m_lastMousePos{ -1.0f, -1.0f };

    // Meteor shower: a fixed-capacity pool updated with delta time and drawn
    // between the background and the menu UI. Every meteor shares one
    // direction (upper-right -> lower-left), spawns uniformly along the top
    // edge, fades out, and is culled at its own independent endpoint.
    struct ShootingStar
    {
        Vector2 position;
        Vector2 velocity;  // px/s — identical direction for every star
        float   speed;     // |velocity| — cached for travel integration
        float   distance;  // px remaining until the endpoint
        float   trail;     // trail length in px behind the head
        float   headSize;  // head radius in px
        Color   tint;      // pale blue or soft pink
    };
    std::vector<ShootingStar> m_stars;

    // Spawn pacing + spacing state: a randomized timer spaces spawn bursts
    // in time, and the last accepted spawn position enforces a minimum
    // spatial gap so meteors never bunch up.
    float   m_spawnTimer = 0.15f;
    Vector2 m_lastSpawnPos{ -1.0f, -1.0f };

    // OPTIONS panel: the shared OptionsPanel implementation (same one
    // the Pause Menu uses) — owns its pending settings and reports
    // Closed so the menu can drop back to its option list.
    OptionsPanel m_options;

    // SCORE panel: the shared ScorePanel implementation — reloads the
    // persistent high-score record on Open() and reports Closed on
    // BACK/X so the menu drops back to its option list.
    ScorePanel m_score;

    void LoadAssets();
    Action Activate(int index);

    void UpdateStars(float dt);
    void SpawnStar();
    void DrawStars() const;

    // Screen-space layout shared by Update (hit tests) and Draw.
    struct Layout
    {
        float scale = 1.0f;
        float ox = 0.0f;
        float oy = 0.0f;
        Rectangle button[4]{}; // hit/draw bounds per option
        Rectangle ship{};      // selection marker (valid when !shipEmpty)
        bool     shipEmpty = true;
    };
    Layout ComputeLayout() const;
    Rectangle ButtonDesignRect(int index) const;
    Rectangle ShipDesignRect() const;

public:
    MainMenu();
    ~MainMenu();

    MainMenu(const MainMenu&) = delete;
    MainMenu& operator=(const MainMenu&) = delete;

    Action Update(float dt);
    void   Draw() const;
};
