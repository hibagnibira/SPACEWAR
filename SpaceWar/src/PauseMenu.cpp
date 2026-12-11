// ----------------------------------------------------------------------------
// PauseMenu.cpp — SPACEWAR in-game pause overlay (see PauseMenu.h)
// ----------------------------------------------------------------------------
#include "PauseMenu.h"

#include "UiKit.h"

#include <string>

namespace
{
    // Sprite regions inside "pause menu.png" (1152x864), measured from
    // the sheet's alpha components + letterform reading:
    //  - Top row: the three title banners — PAUSE / VICTORY / GAME OVER.
    //  - Middle row: RESUME / OPTIONS / MENU buttons, normal state.
    //  - Bottom row: the same three buttons, selected/hover state.
    const Rectangle MSG_SRC[3] = {
        {  47.0f, 115.0f, 311.0f,  98.0f }, // PAUSE
        { 402.0f, 115.0f, 347.0f, 100.0f }, // VICTORY
        { 769.0f, 114.0f, 356.0f, 102.0f }  // GAME OVER
    };
    const Rectangle BTN_N_SRC[3] = {
        {  35.0f, 272.0f, 339.0f, 125.0f }, // RESUME
        { 407.0f, 273.0f, 338.0f, 124.0f }, // OPTIONS
        { 778.0f, 272.0f, 339.0f, 125.0f }  // MENU
    };
    const Rectangle BTN_S_SRC[3] = {
        {  27.0f, 466.0f, 355.0f, 144.0f }, // RESUME selected
        { 397.0f, 466.0f, 357.0f, 144.0f }, // OPTIONS selected
        { 769.0f, 466.0f, 357.0f, 144.0f }  // MENU selected
    };

    // Draw a sheet sprite into dest preserving its aspect ratio,
    // centred inside the destination box (same rule the Options Panel
    // uses — state sprites keep their own art proportions).
    void DrawSheetSprite(const Texture2D& tex, Rectangle src,
                         Rectangle dest, Color tint = WHITE)
    {
        if (tex.id == 0) return;
        const float sa = src.width / src.height;
        const float da = dest.width / dest.height;
        Rectangle d = dest;
        if (sa > da)
        {
            d.height = dest.width / sa;
            d.y = dest.y + (dest.height - d.height) * 0.5f;
        }
        else
        {
            d.width = dest.height * sa;
            d.x = dest.x + (dest.width - d.width) * 0.5f;
        }
        DrawTexturePro(tex, src, d, { 0.0f, 0.0f }, 0.0f, tint);
    }

    // Button geometry: drawn at the normal strip's aspect (~339x125),
    // centred column under the title banner. Both states draw into the
    // same rect — only the sprite changes with the selection.
    constexpr float BTN_W    = 320.0f;
    constexpr float BTN_H    = BTN_W * (125.0f / 339.0f);
    constexpr float BTN_GAP  = 16.0f;
    constexpr float BTN_PITCH = BTN_H + BTN_GAP;
    constexpr float TITLE_W   = 360.0f;
    constexpr float TITLE_H   = TITLE_W * (98.0f / 311.0f);
    constexpr float TITLE_GAP = 36.0f;
    // Column block: 3 buttons + 2 gaps; first button top rel. to centre.
    constexpr float COL_H     = 3.0f * BTN_H + 2.0f * BTN_GAP;
    constexpr float COL_Y_OFF = -0.5f * (COL_H + TITLE_H + TITLE_GAP);

    // Kit button nine-slice margins (confirm dialog only — the package
    // provides no YES/NO art).
    constexpr int BTN_ML = 4, BTN_MT = 5, BTN_MR = 4, BTN_MB = 5;

    // Confirm dialog geometry (screen space, centred).
    constexpr float CONFIRM_W = 600.0f;
    constexpr float CONFIRM_H = 240.0f;
    constexpr float CONFIRM_BTN_W = 160.0f;
    constexpr float CONFIRM_BTN_H = 40.0f;
    constexpr float CONFIRM_BTN_GAP = 24.0f;

    const Color PAUSE_GOLD = { 255, 215, 80, 255 };
    const Color PAUSE_DIM  = { 4, 6, 18, 175 };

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
}

PauseMenu::PauseMenu()
{
    LoadAssets();
}

PauseMenu::~PauseMenu()
{
    if (m_sheet.id != 0) UnloadTexture(m_sheet);
}

void PauseMenu::LoadAssets()
{
    m_ready = TryLoadTexture(
        "ui/main menu/full menus/full menus/pause menu.png", m_sheet);
    if (m_ready)
    {
        // Painted UI art — smooth filtering for downscaling.
        SetTextureFilter(m_sheet, TEXTURE_FILTER_BILINEAR);
    }
}

void PauseMenu::Open(Message message)
{
    m_message = message;
    m_selection = 0;
    m_panel = Panel::None;
    m_confirmSelection = 1; // NO is the safe default
    m_lastMousePos = { -1.0f, -1.0f };
}

PauseMenu::Layout PauseMenu::ComputeLayout() const
{
    Layout layout{};
    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());
    layout.cx = sw * 0.5f;
    layout.title = Rectangle{
        layout.cx - TITLE_W * 0.5f,
        sh * 0.5f + COL_Y_OFF,
        TITLE_W, TITLE_H
    };

    for (int i = 0; i < 3; ++i)
    {
        layout.button[i] = Rectangle{
            layout.cx - BTN_W * 0.5f,
            layout.title.y + TITLE_H + TITLE_GAP + i * BTN_PITCH,
            BTN_W, BTN_H
        };
    }

    // Confirm dialog: centred UiKit panel + two buttons on its bottom row.
    layout.panel = Rectangle{
        (sw - CONFIRM_W) * 0.5f, (sh - CONFIRM_H) * 0.5f,
        CONFIRM_W, CONFIRM_H
    };
    const float btnTotal = CONFIRM_BTN_W * 2.0f + CONFIRM_BTN_GAP;
    const float btnX = layout.panel.x +
        (layout.panel.width - btnTotal) * 0.5f;
    const float btnY = layout.panel.y + layout.panel.height - 64.0f;
    layout.yes = Rectangle{ btnX, btnY, CONFIRM_BTN_W, CONFIRM_BTN_H };
    layout.no  = Rectangle{ btnX + CONFIRM_BTN_W + CONFIRM_BTN_GAP,
                            btnY, CONFIRM_BTN_W, CONFIRM_BTN_H };
    return layout;
}

PauseMenu::Action PauseMenu::Activate(int index)
{
    PlayUiClick();
    m_selection = index;

    switch (index)
    {
    case 0: return Action::Resume;
    case 1:
        m_panel = Panel::Options;
        m_options.Open(); // pending = currently applied settings
        return Action::None;
    case 2:
        m_panel = Panel::Confirm;
        m_confirmSelection = 1; // reopen always lands on the safe NO
        return Action::None;
    default: return Action::None;
    }
}

PauseMenu::Action PauseMenu::Update(float dt)
{
    (void)dt; // the pause menu has no timed elements — input only

    const Layout layout = ComputeLayout();
    const Vector2 mouse = GetMousePosition();

    // Open panels are modal for input, exactly like the Main Menu.
    if (m_panel == Panel::Options)
    {
        if (m_options.Update() == OptionsPanel::Result::Closed)
        {
            m_panel = Panel::None; // back to the pause options
        }
        return Action::None;
    }

    if (m_panel == Panel::Confirm)
    {
        // Keyboard navigation: arrows move between YES/NO, ENTER confirms.
        if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_DOWN) ||
            IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_RIGHT))
        {
            m_confirmSelection = 1 - m_confirmSelection;
        }
        else if (IsKeyPressed(KEY_ENTER))
        {
            PlayUiClick();
            if (m_confirmSelection == 0)
            {
                return Action::QuitToMenu;
            }
            m_panel = Panel::None;
            return Action::None;
        }

        // Mouse: hovering a button selects it; clicking activates.
        auto confirmAt = [&](Vector2 p) -> int
        {
            if (CheckCollisionPointRec(p, layout.yes)) return 0;
            if (CheckCollisionPointRec(p, layout.no))  return 1;
            return -1;
        };
        const int hovered = confirmAt(mouse);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && hovered >= 0)
        {
            PlayUiClick();
            m_confirmSelection = hovered;
            if (hovered == 0)
            {
                return Action::QuitToMenu;
            }
            m_panel = Panel::None;
            return Action::None;
        }
        const bool mouseMoved =
            mouse.x != m_lastMousePos.x || mouse.y != m_lastMousePos.y;
        m_lastMousePos = mouse;
        if (mouseMoved && hovered >= 0)
        {
            m_confirmSelection = hovered;
        }
        return Action::None;
    }

    // Top-level options: keyboard navigation with wrap-around — the
    // same contract as the Main Menu (UP/DOWN, ENTER, mouse hover/click).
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
        return Activate(m_selection);
    }

    auto buttonAt = [&](Vector2 p) -> int
    {
        for (int i = 0; i < 3; ++i)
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

void PauseMenu::Draw() const
{
    const Layout layout = ComputeLayout();
    const UiKit& kit = GetUiKit();
    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());

    // Dim the frozen scene so the menu reads as an overlay, not a state.
    DrawRectangle(0, 0, static_cast<int>(sw), static_cast<int>(sh), PAUSE_DIM);

    // Title banner + option buttons: the pause sheet supplies both
    // with labels baked into the art. The banner follows m_message
    // (PAUSE today); each button swaps between its normal and
    // selected-row sprite as the selection changes — same rect.
    if (m_sheet.id != 0)
    {
        DrawSheetSprite(m_sheet, MSG_SRC[static_cast<int>(m_message)],
                        layout.title);
        for (int i = 0; i < 3; ++i)
        {
            const Rectangle& r = layout.button[i];
            DrawSheetSprite(m_sheet,
                (i == m_selection) ? BTN_S_SRC[i] : BTN_N_SRC[i], r);
        }
    }
    else
    {
        // Fallback if the sheet failed to load: pixel-font labels over
        // kit buttons so the menu stays usable.
        static const char* MSG_LABEL[3] = { "PAUSED", "VICTORY", "GAME OVER" };
        const char* title = MSG_LABEL[static_cast<int>(m_message)];
        DrawPixelText(title,
            static_cast<int>(layout.cx - PixelTextWidth(title, 3) * 0.5f),
            static_cast<int>(layout.title.y + layout.title.height * 0.5f),
            3, PAUSE_GOLD);
        static const char* LABELS[3] = { "RESUME", "OPTIONS", "MENU" };
        for (int i = 0; i < 3; ++i)
        {
            const Rectangle& r = layout.button[i];
            const bool sel = (i == m_selection);
            DrawUiNineSlice(sel ? kit.buttonHover : kit.buttonNormal,
                            r.x, r.y, r.width, r.height,
                            BTN_ML, BTN_MT, BTN_MR, BTN_MB);
            const int scale = 2;
            const int tw = PixelTextWidth(LABELS[i], scale);
            DrawPixelText(LABELS[i],
                static_cast<int>(r.x + (r.width - tw) * 0.5f),
                static_cast<int>(r.y + (r.height - 14.0f * scale) * 0.5f),
                scale, sel ? PAUSE_GOLD : Color{ 225, 228, 240, 255 });
        }
    }

    // Sub-panels draw above the option column.
    if (m_panel == Panel::Options)
    {
        m_options.Draw();
    }
    else if (m_panel == Panel::Confirm)
    {
        DrawUiPanel(layout.panel.x, layout.panel.y,
                    layout.panel.width, layout.panel.height);

        // Exact confirmation message, wrapped over two lines.
        const char* line1 = "Are you sure you want to return to the Main Menu?";
        const char* line2 = "Your current progress will be lost.";
        const int mx = static_cast<int>(layout.panel.x + 40.0f);
        DrawPixelText(line1, mx, static_cast<int>(layout.panel.y + 52.0f),
                      1, Color{ 230, 232, 245, 255 });
        DrawPixelText(line2, mx, static_cast<int>(layout.panel.y + 76.0f),
                      1, Color{ 230, 232, 245, 255 });

        // YES / NO — same kit button faces as the option column.
        const Rectangle* btns[2] = { &layout.yes, &layout.no };
        static const char* CONFIRM_LABELS[2] = { "YES", "NO" };
        for (int i = 0; i < 2; ++i)
        {
            const Rectangle& r = *btns[i];
            const bool sel = (i == m_confirmSelection);
            DrawUiNineSlice(sel ? kit.buttonHover : kit.buttonNormal,
                            r.x, r.y, r.width, r.height,
                            BTN_ML, BTN_MT, BTN_MR, BTN_MB);
            const int scale = 2;
            const int tw = PixelTextWidth(CONFIRM_LABELS[i], scale);
            DrawPixelText(CONFIRM_LABELS[i],
                static_cast<int>(r.x + (r.width - tw) * 0.5f),
                static_cast<int>(r.y + (r.height - 14.0f * scale) * 0.5f),
                scale, sel ? PAUSE_GOLD : Color{ 225, 228, 240, 255 });
        }
    }
}
