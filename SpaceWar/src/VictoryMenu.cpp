// ----------------------------------------------------------------------------
// VictoryMenu.cpp — SPACEWAR VICTORY menu (see VictoryMenu.h)
// ----------------------------------------------------------------------------
#include "VictoryMenu.h"

#include "AssetLoader.h"
#include "UiKit.h"

#include <algorithm>
#include <string>

namespace
{
    // Sprite regions inside "victory asset.png" (1152x864), measured
    // from the sheet's alpha components — same sheet convention as
    // "game over assets.png":
    //  - Title banner: the VICTORY artwork (top centre).
    //  - Tab row 1 (y~347): STATS / MAIN MENU / QUIT, inactive state.
    //  - Tab row 2 (y~503): the same three tabs, activated state.
    //  - Footer emblem: small centred ornament below the tabs.
    // The two tab rows share column centres; the activated row's slots
    // define the on-screen tab positions and each state sprite is
    // fitted inside them aspect-preserved.
    constexpr int SHEET_W = 1152;
    constexpr int SHEET_H = 864;

    const Rectangle TITLE_SRC = { 250.0f,  93.0f, 634.0f, 210.0f };
    const Rectangle TAB_N_SRC[3] = {
        {  69.0f, 347.0f, 292.0f, 120.0f }, // STATS inactive
        { 429.0f, 347.0f, 305.0f, 120.0f }, // MAIN MENU inactive
        { 807.0f, 347.0f, 292.0f, 120.0f }  // QUIT inactive
    };
    const Rectangle TAB_S_SRC[3] = {
        {  20.0f, 503.0f, 351.0f, 144.0f }, // STATS activated
        { 381.0f, 503.0f, 364.0f, 144.0f }, // MAIN MENU activated
        { 759.0f, 503.0f, 351.0f, 144.0f }  // QUIT activated
    };
    const Rectangle FOOTER_SRC = { 470.0f, 714.0f, 218.0f, 50.0f };

    using AssetLoader::TryLoadTexture;

    const Color V_GOLD = { 255, 215, 80, 255 };
    const Color V_DIM  = { 4, 12, 8, 175 };

    // STATS placeholder panel geometry (screen space, centred).
    constexpr float STATS_W = 620.0f;
    constexpr float STATS_H = 360.0f;
}

VictoryMenu::VictoryMenu()
{
    LoadAssets();
}

VictoryMenu::~VictoryMenu()
{
    if (m_sheet.id != 0) UnloadTexture(m_sheet);
}

void VictoryMenu::LoadAssets()
{
    m_ready = TryLoadTexture("waves/victory asset.png", m_sheet);
    if (m_ready)
    {
        // Painted UI art — smooth filtering for downscaling.
        SetTextureFilter(m_sheet, TEXTURE_FILTER_BILINEAR);
    }
}

void VictoryMenu::Open(int finalScore, int finalTimeSeconds)
{
    m_score = finalScore;
    m_timeSeconds = finalTimeSeconds;
    m_selection = 0;
    m_panel = Panel::Tabs;
    m_lastMousePos = { -1.0f, -1.0f };
}

VictoryMenu::Layout VictoryMenu::ComputeLayout() const
{
    Layout layout{};
    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());

    // Fit the whole 1152x864 sheet canvas onto the screen (contain),
    // centred — every sprite region then lands at its designed spot.
    const float s = std::min(sw / SHEET_W, sh / SHEET_H);
    const float ox = (sw - SHEET_W * s) * 0.5f;
    const float oy = (sh - SHEET_H * s) * 0.5f;
    auto map = [&](Rectangle src)
    {
        return Rectangle{ ox + src.x * s, oy + src.y * s,
                          src.width * s, src.height * s };
    };

    layout.title = map(TITLE_SRC);
    for (int i = 0; i < 3; ++i)
    {
        // The activated row's slots host the tab strip — selected tabs
        // draw at native size/position, inactive ones fit inside.
        layout.tab[i] = map(TAB_S_SRC[i]);
    }
    layout.footer = map(FOOTER_SRC);
    layout.cx = sw * 0.5f;
    layout.statsPanel = Rectangle{
        (sw - STATS_W) * 0.5f, (sh - STATS_H) * 0.5f, STATS_W, STATS_H };
    return layout;
}

VictoryMenu::Action VictoryMenu::Update()
{
    const Layout layout = ComputeLayout();
    const Vector2 mouse = GetMousePosition();

    // STATS sub-panel is modal: any click returns to the tab strip.
    if (m_panel == Panel::Stats)
    {
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
        {
            PlayUiClick();
            m_panel = Panel::Tabs;
        }
        return Action::None;
    }

    // Keyboard navigation mirrors the Pause Menu contract: arrows move
    // the selection, ENTER activates.
    if (IsKeyPressed(KEY_UP))
    {
        m_selection = (m_selection + 2) % 3;
    }
    else if (IsKeyPressed(KEY_DOWN))
    {
        m_selection = (m_selection + 1) % 3;
    }
    else if (IsKeyPressed(KEY_ENTER))
    {
        PlayUiClick();
        if (m_selection == 1) return Action::QuitToMenu;
        if (m_selection == 2) return Action::Quit;
        m_panel = Panel::Stats;
        return Action::None;
    }

    auto tabAt = [&](Vector2 p) -> int
    {
        for (int i = 0; i < 3; ++i)
        {
            if (CheckCollisionPointRec(p, layout.tab[i])) return i;
        }
        return -1;
    };

    const int hovered = tabAt(mouse);
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && hovered >= 0)
    {
        PlayUiClick();
        m_selection = hovered;
        if (hovered == 1) return Action::QuitToMenu;
        if (hovered == 2) return Action::Quit;
        m_panel = Panel::Stats;
        return Action::None;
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

void VictoryMenu::Draw() const
{
    const Layout layout = ComputeLayout();
    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());

    // Dim the frozen scene so the menu reads as an overlay, not a state.
    DrawRectangle(0, 0, static_cast<int>(sw), static_cast<int>(sh), V_DIM);

    if (m_sheet.id != 0)
    {
        // Title banner + footer emblem at their designed sheet spots;
        // each tab swaps between its inactive and activated sprite —
        // same rect, aspect preserved.
        DrawUiSheetSprite(m_sheet, TITLE_SRC, layout.title);
        for (int i = 0; i < 3; ++i)
        {
            DrawUiSheetSprite(m_sheet,
                (i == m_selection) ? TAB_S_SRC[i] : TAB_N_SRC[i],
                layout.tab[i]);
        }
        DrawUiSheetSprite(m_sheet, FOOTER_SRC, layout.footer);
    }
    else
    {
        // Fallback if the sheet failed to load: kit panel + pixel-font
        // labels so the menu stays usable.
        DrawUiPanel(layout.title.x, layout.title.y,
                    layout.title.width, layout.title.height);
        static const char* LABELS[3] = { "STATS", "MAIN MENU", "QUIT" };
        for (int i = 0; i < 3; ++i)
        {
            const Rectangle& r = layout.tab[i];
            const bool sel = (i == m_selection);
            DrawUiNineSlice(sel ? GetUiKit().buttonHover
                                : GetUiKit().buttonNormal,
                            r.x, r.y, r.width, r.height, 4, 5, 4, 5);
            const int scale = 2;
            const int tw = PixelTextWidth(LABELS[i], scale);
            DrawPixelText(LABELS[i],
                static_cast<int>(r.x + (r.width - tw) * 0.5f),
                static_cast<int>(r.y + (r.height - 14.0f * scale) * 0.5f),
                scale, sel ? V_GOLD : Color{ 225, 228, 240, 255 });
        }
    }

    // STATS placeholder: panel shell + the finished run's real data.
    // The dedicated statistics content arrives in a later task.
    if (m_panel == Panel::Stats)
    {
        const Rectangle& p = layout.statsPanel;
        DrawUiPanel(p.x, p.y, p.width, p.height);

        const char* title = "STATS";
        DrawPixelText(title,
            static_cast<int>(p.x + (p.width - PixelTextWidth(title, 3)) * 0.5f),
            static_cast<int>(p.y + 48.0f), 3, V_GOLD);

        const char* score = TextFormat("SCORE: %06d", m_score);
        DrawPixelText(score,
            static_cast<int>(p.x + (p.width - PixelTextWidth(score, 2)) * 0.5f),
            static_cast<int>(p.y + 140.0f), 2, Color{ 230, 232, 245, 255 });

        const char* time = TextFormat("TIME: %02d:%02d",
                                      m_timeSeconds / 60,
                                      m_timeSeconds % 60);
        DrawPixelText(time,
            static_cast<int>(p.x + (p.width - PixelTextWidth(time, 2)) * 0.5f),
            static_cast<int>(p.y + 180.0f), 2, Color{ 200, 205, 225, 255 });

        const char* hint = "CLICK TO RETURN";
        DrawPixelText(hint,
            static_cast<int>(p.x + (p.width - PixelTextWidth(hint, 1)) * 0.5f),
            static_cast<int>(p.y + p.height - 48.0f), 1,
            Color{ 140, 255, 170, 200 });
    }
}
