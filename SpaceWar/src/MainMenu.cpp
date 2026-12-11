// ----------------------------------------------------------------------------
// MainMenu.cpp — SPACEWAR title-screen state (see MainMenu.h)
// ----------------------------------------------------------------------------
#include "MainMenu.h"

#include "UiKit.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace
{
    // Design space matches the supplied artwork's aspect (1175x832 — the
    // same ratio as background menu.png). The background is cover-fit into
    // the window and every menu element is positioned in this space, so
    // the layout scales cleanly with the real resolution.
    constexpr float DESIGN_W = 1175.0f;
    constexpr float DESIGN_H = 832.0f;

    // Sprite regions inside "main menu sprite sheet.png" (1344x756).
    // Left column = normal buttons, right column = selected buttons, four
    // rows in START/OPTIONS/SCORE/QUIT order. Rects are the visible-alpha
    // bounds of each strip (they include the selected state's soft glow).
    const Rectangle NORMAL_BTN[4] =
    {
        { 198.0f, 127.0f, 350.0f,  89.0f }, // START
        { 129.0f, 253.0f, 489.0f,  89.0f }, // OPTIONS
        { 195.0f, 380.0f, 357.0f,  89.0f }, // SCORE
        { 233.0f, 506.0f, 279.0f,  90.0f }  // QUIT
    };
    const Rectangle SELECTED_BTN[4] =
    {
        { 787.0f, 120.0f, 365.0f, 103.0f }, // START
        { 718.0f, 245.0f, 505.0f, 106.0f }, // OPTIONS
        { 785.0f, 373.0f, 371.0f, 105.0f }, // SCORE
        { 822.0f, 500.0f, 292.0f, 104.0f }  // QUIT
    };
    // Spaceship selection marker (left of the highlighted option).
    const Rectangle SHIP_SPRITE = { 541.0f, 640.0f, 123.0f, 89.0f };

    // Vertical centres of the four rows in design space — the buttons
    // share one horizontal centre so labels of different widths line up.
    constexpr float MENU_CENTER_X = 587.0f;
    constexpr float ROW_Y[4] = { 495.0f, 565.0f, 636.0f, 705.0f };

    // Buttons render at ~55% of sheet size in design space (matches the
    // reference layout); the cover transform then maps design -> screen.
    constexpr float BUTTON_SCALE = 0.55f;
    constexpr float SHIP_GAP     = 10.0f;  // design px between ship and button

    constexpr float FADE_TIME = 0.6f;      // START fade-out duration (s)

    // Meteor-shower tuning: a calm, slow drift. Every meteor shares one
    // direction (upper-right -> lower-left at 45°), spawns from the top
    // edge or the upper side edges, and fades out over its last
    // STAR_FADE_DIST px before reaching its own independent endpoint —
    // endpoints are scattered across a broad band, never a shared point.
    constexpr int   STAR_MAX_COUNT  = 50;    // hard cap on live stars
    constexpr int   STAR_BATCH_MAX  = 2;     // meteors per spawn trigger
    constexpr float STAR_SPAWN_MIN  = 0.10f; // s between spawn triggers (randomized)
    constexpr float STAR_SPAWN_MAX  = 0.28f;
    constexpr float STAR_SPEED_MIN  = 180.0f;// px/s — slow, easy to follow
    constexpr float STAR_SPEED_MAX  = 420.0f;
    constexpr float STAR_MARGIN     = 160.0f;// px beyond screen for safety culling
    constexpr float STAR_DIR_X      = -0.70710678f; // cos(135°) — down-left
    constexpr float STAR_DIR_Y      =  0.70710678f; // sin(135°)
    // Spatial spacing: a candidate spawn is rejected if it lands within
    // this distance of a live meteor or the previous spawn point.
    constexpr float STAR_MIN_GAP    = 150.0f;
    // Fade-out distance: brightness/trail opacity ramp down over the last
    // this-many px of travel so every meteor dissolves before its endpoint.
    constexpr float STAR_FADE_DIST  = 160.0f;
    // Broad endpoint band (fraction of screen): x 2-98%, y 6-94% — wide
    // enough that endpoints never read as a single vanishing point.
    constexpr float STAR_END_X0 = 0.02f, STAR_END_X1 = 0.98f;
    constexpr float STAR_END_Y0 = 0.06f, STAR_END_Y1 = 0.94f;
    // Spawn zones (fractions of screen): the top edge spans the full width;
    // side spawns are confined to the upper ~34% of each side edge.
    constexpr float STAR_SIDE_Y_MAX = 0.34f;

    float Rand01()
    {
        return static_cast<float>(GetRandomValue(0, 1000000)) / 1000000.0f;
    }

    // Same asset-path fallback used across the project: "assets/..." first
    // (project root as CWD), then "../../assets/..." (VS debugger runs the
    // exe from x64/Debug).
    bool TryLoadTexture(const std::string& relPath, Texture2D& out)
    {
        const std::string local = "assets/" + relPath;
        if (FileExists(local.c_str()))
        {
            out = LoadTexture(local.c_str());
            return out.id != 0;
        }
        const std::string parent = "../../assets/" + relPath;
        if (FileExists(parent.c_str()))
        {
            out = LoadTexture(parent.c_str());
            return out.id != 0;
        }
        return false;
    }

    Rectangle ToScreenRect(float ox, float oy, float scale, const Rectangle& design)
    {
        return Rectangle{
            ox + design.x * scale,
            oy + design.y * scale,
            design.width * scale,
            design.height * scale
        };
    }

    // Draws one sprite-sheet region centred on a design-space point.
    void DrawSpriteCentered(const Texture2D& sheet, const Rectangle& src,
                            float designCX, float designCY,
                            float ox, float oy, float scale)
    {
        const float dw = src.width * BUTTON_SCALE * scale;
        const float dh = src.height * BUTTON_SCALE * scale;
        const float cx = ox + designCX * scale;
        const float cy = oy + designCY * scale;
        DrawTexturePro(sheet, src,
            Rectangle{ cx - dw * 0.5f, cy - dh * 0.5f, dw, dh },
            Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
    }
}

MainMenu::MainMenu()
{
    LoadAssets();
    // Fixed-capacity pool: reserve once so spawning never allocates.
    m_stars.reserve(STAR_MAX_COUNT);
}

MainMenu::~MainMenu()
{
    if (m_background.id != 0) UnloadTexture(m_background);
    if (m_sheet.id != 0) UnloadTexture(m_sheet);
}

void MainMenu::LoadAssets()
{
    const bool bgOk = TryLoadTexture(
        "ui/main menu/background menu.png", m_background);
    const bool sheetOk = TryLoadTexture(
        "ui/main menu/main menu sprite sheet.png", m_sheet);

    if (bgOk)
    {
        // High-resolution painted art — smooth filtering for the downscale.
        SetTextureFilter(m_background, TEXTURE_FILTER_BILINEAR);
    }
    if (sheetOk)
    {
        // Pixel-art buttons — keep hard edges, no blur.
        SetTextureFilter(m_sheet, TEXTURE_FILTER_POINT);
    }
    m_ready = bgOk && sheetOk;
}

MainMenu::Layout MainMenu::ComputeLayout() const
{
    Layout layout{};

    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());
    layout.scale = std::max(sw / DESIGN_W, sh / DESIGN_H);
    layout.ox = (sw - DESIGN_W * layout.scale) * 0.5f;
    layout.oy = (sh - DESIGN_H * layout.scale) * 0.5f;

    // Stable hit bounds: sized from the selected sprite so the rect does
    // not change shape as selection moves between normal/selected art.
    for (int i = 0; i < 4; ++i)
    {
        const Rectangle design = ButtonDesignRect(i);
        layout.button[i] = ToScreenRect(layout.ox, layout.oy,
                                        layout.scale, design);
    }

    const Rectangle shipDesign = ShipDesignRect();
    layout.ship = ToScreenRect(layout.ox, layout.oy,
                               layout.scale, shipDesign);
    layout.shipEmpty = (m_panel != Panel::None);
    return layout;
}

Rectangle MainMenu::ButtonDesignRect(int index) const
{
    // Selected strip is used for the bounds of every row: it is the
    // slightly larger variant, so hit areas stay put across states.
    const float w = SELECTED_BTN[index].width * BUTTON_SCALE;
    const float h = SELECTED_BTN[index].height * BUTTON_SCALE;
    return Rectangle{ MENU_CENTER_X - w * 0.5f, ROW_Y[index] - h * 0.5f, w, h };
}

Rectangle MainMenu::ShipDesignRect() const
{
    const float shipW = SHIP_SPRITE.width * BUTTON_SCALE;
    const float shipH = SHIP_SPRITE.height * BUTTON_SCALE;

    const Rectangle btn = ButtonDesignRect(m_selection);
    const float right = btn.x - SHIP_GAP;          // ship's right edge
    const float cx = right - shipW * 0.5f;         // ship centre x
    const float cy = ROW_Y[m_selection];           // ship centre y
    return Rectangle{ cx - shipW * 0.5f, cy - shipH * 0.5f, shipW, shipH };
}

MainMenu::Action MainMenu::Activate(int index)
{
    PlayUiClick();
    m_selection = index;

    switch (index)
    {
    case 0: // START — fade out, then Game begins a fresh run
        m_phase = Phase::FadeOut;
        m_fadeTimer = 0.0f;
        return Action::None;
    case 1:
        m_panel = Panel::Options;
        m_options.Open(); // pending = currently applied settings
        return Action::None;
    case 2:
        m_panel = Panel::Score;
        m_score.Open(); // reload the persistent record
        return Action::None;
    case 3: return Action::QuitGame;
    default: return Action::None;
    }
}

// ----------------------------------------------------------------------------
// Meteor shower — a fixed-capacity pool updated with delta time. Every frame
// a randomized burst of meteors spawns uniformly along the top edge and
// streaks down-left at a single shared angle. Each meteor carries a
// randomized travel distance chosen so it fades out over its last stretch
// inside a broad endpoint band — every endpoint is independent, never a
// shared vanishing point. The vector is reserved up front: no allocations.
// ----------------------------------------------------------------------------
void MainMenu::UpdateStars(float dt)
{
    // Paced spawning: a randomized timer fires small batches, so meteors
    // appear one or two at a time instead of in synchronized bursts.
    m_spawnTimer -= dt;
    if (m_spawnTimer <= 0.0f)
    {
        const int batch = 1 + GetRandomValue(0, STAR_BATCH_MAX - 1);
        for (int i = 0; i < batch; ++i) SpawnStar();
        m_spawnTimer = STAR_SPAWN_MIN +
            Rand01() * (STAR_SPAWN_MAX - STAR_SPAWN_MIN);
    }

    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());
    for (auto it = m_stars.begin(); it != m_stars.end();)
    {
        const float step = it->speed * dt;
        it->position.x += it->velocity.x * dt;
        it->position.y += it->velocity.y * dt;
        it->distance -= step;

        // Budget exhausted: the meteor has faded out at its own endpoint.
        if (it->distance <= 0.0f)
        {
            it = m_stars.erase(it);
            continue;
        }

        // Safety net only — normally 'distance' culls first.
        const bool gone =
            it->position.x < -STAR_MARGIN || it->position.x > sw + STAR_MARGIN ||
            it->position.y < -STAR_MARGIN || it->position.y > sh + STAR_MARGIN;
        if (gone) it = m_stars.erase(it);
        else       ++it;
    }
}

void MainMenu::SpawnStar()
{
    if (static_cast<int>(m_stars.size()) >= STAR_MAX_COUNT) return;

    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());

    // Spawn zone: top edge 50%, upper-left 25%, upper-right 25% — a
    // balanced mix that still favours the long top edge. Side spawns are
    // confined to the upper STAR_SIDE_Y_MAX of the screen height; nothing
    // ever spawns from the bottom or lower side edges.
    Vector2 pos{ 0.0f, 0.0f };
    const float zone = Rand01();
    if (zone < 0.50f)
    {
        // Entire top edge, far left to far right, just above the edge.
        pos.x = Rand01() * sw;
        pos.y = -30.0f - Rand01() * 50.0f;
    }
    else if (zone < 0.75f)
    {
        // Upper-left: just inside the left edge (down-left motion exits the
        // left edge quickly, so the spawn strip sits a little inside it).
        pos.x = sw * (0.04f + Rand01() * 0.12f);
        pos.y = sh * Rand01() * STAR_SIDE_Y_MAX;
    }
    else
    {
        // Upper-right: off the right edge so meteors enter the screen.
        pos.x = sw + 30.0f + Rand01() * 100.0f;
        pos.y = sh * Rand01() * STAR_SIDE_Y_MAX;
    }

    // Spatial spacing: reject the spawn if it lands too close to a live
    // meteor or to the previously accepted spawn point — keeps the shower
    // evenly distributed instead of clumped.
    const float gap2 = STAR_MIN_GAP * STAR_MIN_GAP;
    for (const ShootingStar& star : m_stars)
    {
        const float dx = star.position.x - pos.x;
        const float dy = star.position.y - pos.y;
        if (dx * dx + dy * dy < gap2) return;
    }
    if (m_lastSpawnPos.x >= 0.0f)
    {
        const float dx = m_lastSpawnPos.x - pos.x;
        const float dy = m_lastSpawnPos.y - pos.y;
        if (dx * dx + dy * dy < gap2) return;
    }

    // Broad endpoint band, as screen-space bounds — deliberately wide so
    // endpoints scatter across the screen instead of clustering mid-frame.
    const float x0 = sw * STAR_END_X0, x1 = sw * STAR_END_X1;
    const float y0 = sh * STAR_END_Y0, y1 = sh * STAR_END_Y1;
    const float c = -STAR_DIR_X; // |direction component| = cos(45°) ≈ 0.7071
    const float sx = pos.x, sy = pos.y;

    // Ray/rect intersection: the fixed down-left ray through the spawn
    // point crosses the endpoint band over a contiguous distance interval
    // [tEnter, tExit]. A random distance inside it gives every meteor its
    // own independent endpoint — always on the shared trajectory, never a
    // shared vanishing point.
    const float tEnter = std::max(
        std::max((sx - x1) / c, (y0 - sy) / c), 0.0f);
    const float tExit = std::min((sx - x0) / c, (y1 - sy) / c);
    if (tExit <= tEnter) return; // ray misses the band — skip this spawn

    const float distance = tEnter + Rand01() * (tExit - tEnter);
    if (distance < 120.0f) return; // guarantee a visible streak

    const float speed = STAR_SPEED_MIN + Rand01() * (STAR_SPEED_MAX - STAR_SPEED_MIN);

    ShootingStar star{};
    star.position  = pos;
    star.velocity  = { STAR_DIR_X * speed, STAR_DIR_Y * speed };
    star.speed     = speed;
    star.distance  = distance;
    star.trail     = 90.0f + Rand01() * 140.0f;  // thin, elegant tail
    star.headSize  = 1.0f + Rand01() * 1.2f;     // small bright heads

    // Mostly cool blue-white, occasionally a soft pink to match the nebula.
    star.tint = (Rand01() < 0.75f)
        ? Color{ 185, 205, 255, 255 }
        : Color{ 255, 190, 225, 255 };

    m_lastSpawnPos = pos;
    m_stars.push_back(star);
}

void MainMenu::DrawStars() const
{
    for (const ShootingStar& star : m_stars)
    {
        // Smooth fade-out over the last STAR_FADE_DIST px of travel: the
        // head and trail dissolve together before the endpoint is reached.
        const float alpha = std::min(1.0f, star.distance / STAR_FADE_DIST);
        if (alpha <= 0.0f) continue;

        const float invLen = 1.0f / std::sqrt(
            star.velocity.x * star.velocity.x +
            star.velocity.y * star.velocity.y);
        const Vector2 dir{ star.velocity.x * invLen, star.velocity.y * invLen };
        const Vector2 tail{
            star.position.x - dir.x * star.trail,
            star.position.y - dir.y * star.trail
        };

        // Long thin streak: a wide faint bloom under a brighter core.
        DrawLineEx(star.position, tail, star.headSize * 1.7f,
                   Fade(star.tint, 0.07f * alpha));
        DrawLineEx(star.position, tail, star.headSize * 0.8f,
                   Fade(star.tint, 0.34f * alpha));

        // Bright head with a subtle glow, hotter than the trail.
        DrawCircleV(star.position, star.headSize * 2.6f,
                    Fade(star.tint, 0.14f * alpha));
        DrawCircleV(star.position, star.headSize * 1.5f,
                    Fade(star.tint, 0.40f * alpha));
        DrawCircleV(star.position, star.headSize,
                    Fade(Color{ 235, 242, 255, 255 }, 0.95f * alpha));
    }
}

MainMenu::Action MainMenu::Update(float dt)
{
    // ESC exits the whole application while the Main Menu is active —
    // temporary stand-in until the Pause Menu exists. The Options panel
    // is modal and ESC deliberately does NOT reach this while it is open
    // (its X is the only way out); Score/closed menu keep the quit.
    if (IsKeyPressed(KEY_ESCAPE) && m_panel != Panel::Options)
    {
        return Action::QuitGame;
    }

    UpdateStars(dt);

    // Fade-out owns the screen until it completes, then reports START once.
    if (m_phase == Phase::FadeOut)
    {
        m_fadeTimer += dt;
        if (m_fadeTimer >= FADE_TIME)
        {
            m_phase = Phase::Menu;
            m_selection = 0;
            m_panel = Panel::None;
            return Action::StartGame;
        }
        return Action::None;
    }

    const Layout layout = ComputeLayout();
    const Vector2 mouse = GetMousePosition();

    // Open panels are modal for input. Options and Score are the shared
    // self-contained panel implementations (OptionsPanel is also used
    // by the Pause Menu); both report Closed so the menu drops back to
    // its option list.
    if (m_panel == Panel::Options)
    {
        if (m_options.Update() == OptionsPanel::Result::Closed)
        {
            m_panel = Panel::None;
        }
        return Action::None;
    }
    if (m_panel == Panel::Score)
    {
        if (m_score.Update() == ScorePanel::Result::Closed)
        {
            m_panel = Panel::None;
        }
        return Action::None;
    }

    // Keyboard navigation with wrap-around.
    if (IsKeyPressed(KEY_UP))
    {
        m_selection = (m_selection + 3) % 4;
    }
    else if (IsKeyPressed(KEY_DOWN))
    {
        m_selection = (m_selection + 1) % 4;
    }
    else if (IsKeyPressed(KEY_ENTER))
    {
        return Activate(m_selection);
    }

    // Mouse: clicking a button activates it; moving the cursor re-asserts
    // hover selection. The move check keeps a stationary pointer from
    // overriding a fresh keyboard choice.
    auto buttonAt = [&](Vector2 p) -> int
    {
        for (int i = 0; i < 4; ++i)
        {
            if (CheckCollisionPointRec(p, layout.button[i])) return i;
        }
        return -1;
    };

    const int hovered = buttonAt(mouse);
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && hovered >= 0)
    {
        return Activate(hovered);
    }

    const bool mouseMoved =
        mouse.x != m_lastMousePos.x || mouse.y != m_lastMousePos.y;
    m_lastMousePos = mouse;
    if (mouseMoved && hovered >= 0)
    {
        m_selection = hovered;
    }

    return Action::None;
}

void MainMenu::Draw() const
{
    const Layout layout = ComputeLayout();

    if (m_background.id != 0)
    {
        // Cover-fit the artwork into the window (same transform the
        // button layout uses), preserving its painted aspect ratio.
        const Rectangle dst{
            layout.ox, layout.oy,
            DESIGN_W * layout.scale, DESIGN_H * layout.scale
        };
        DrawTexturePro(m_background,
            Rectangle{ 0.0f, 0.0f,
                       static_cast<float>(m_background.width),
                       static_cast<float>(m_background.height) },
            dst, Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
    }
    else
    {
        ClearBackground(Color{ 8, 10, 26, 255 });
    }

    // Shooting stars sit above the painted background but below every
    // menu element (buttons, ship marker, panels, fade overlay).
    DrawStars();

    if (m_sheet.id != 0)
    {
        for (int i = 0; i < 4; ++i)
        {
            const Rectangle& src = (i == m_selection) ? SELECTED_BTN[i]
                                                     : NORMAL_BTN[i];
            DrawSpriteCentered(m_sheet, src, MENU_CENTER_X, ROW_Y[i],
                               layout.ox, layout.oy, layout.scale);
        }

        // Spaceship selection marker beside the highlighted option.
        if (m_panel == Panel::None)
        {
            const Rectangle btn = ButtonDesignRect(m_selection);
            const float shipW = SHIP_SPRITE.width * BUTTON_SCALE;
            const float shipCX = btn.x - SHIP_GAP - shipW * 0.5f;
            DrawSpriteCentered(m_sheet, SHIP_SPRITE, shipCX,
                               ROW_Y[m_selection],
                               layout.ox, layout.oy, layout.scale);
        }
    }

    // OPTIONS and SCORE panels are fully interactive self-contained
    // implementations; both own their own panel geometry.
    if (m_panel == Panel::Options)
    {
        m_options.Draw();
    }
    else if (m_panel == Panel::Score)
    {
        m_score.Draw();
    }

    // START fade-out: black overlay growing to full opacity.
    if (m_phase == Phase::FadeOut)
    {
        const float t = std::min(m_fadeTimer / FADE_TIME, 1.0f);
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                      Color{ 0, 0, 0, static_cast<unsigned char>(t * 255.0f) });
    }
}
