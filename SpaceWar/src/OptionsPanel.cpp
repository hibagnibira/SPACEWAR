// ----------------------------------------------------------------------------
// OptionsPanel.cpp — SPACEWAR AUDIO/CONTROLS options panel (see header)
// ----------------------------------------------------------------------------
#include "OptionsPanel.h"

#include "GameSettings.h"
#include "UiKit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
    // Panel geometry — identical to the Main Menu's OPTIONS box.
    constexpr float OPT_W = 720.0f;
    constexpr float OPT_H = 500.0f;
    constexpr float PANEL_MARGIN = 80.0f;  // keep-out from screen edges
    constexpr float CLOSE_SIZE = 36.0f;
    constexpr float CLOSE_MARGIN = 12.0f;

    const Color PANEL_GOLD = { 255, 215, 80, 255 };
}

void OptionsPanel::Open()
{
    InitPending();
}

void OptionsPanel::InitPending()
{
    const GameSettings& gs = GetGameSettings();
    m_optMusic = static_cast<int>(std::lround(gs.musicVolume * 100.0f));
    m_optSfx   = static_cast<int>(std::lround(gs.sfxVolume   * 100.0f));
    m_optMusic = std::clamp(m_optMusic, 0, 100);
    m_optSfx   = std::clamp(m_optSfx,   0, 100);
    m_optCategory = OptionsCategory::Audio;
    m_volDrag     = -1;
}

Rectangle OptionsPanel::PanelRect() const
{
    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());
    const float pw = std::min(OPT_W, sw - PANEL_MARGIN * 2.0f);
    const float ph = std::min(OPT_H, sh - PANEL_MARGIN * 2.0f);
    return Rectangle{ (sw - pw) * 0.5f, (sh - ph) * 0.5f, pw, ph };
}

OptionsPanel::OptionsLayout OptionsPanel::ComputeOptionsLayout(Rectangle p) const
{
    OptionsLayout ol{};
    const float pad = 20.0f, gap = 8.0f;
    const float tabW = (p.width - pad * 2.0f - gap) / 2.0f;
    const float tabY = p.y + 62.0f, tabH = 32.0f;
    for (int i = 0; i < 2; ++i)
    {
        ol.tab[i] = Rectangle{ p.x + pad + i * (tabW + gap), tabY, tabW, tabH };
    }

    const float contentTop = p.y + 108.0f;

    // AUDIO: two labelled sliders sharing one geometry.
    const float barX = p.x + pad + 140.0f;
    const float barW = p.width - pad * 2.0f - 140.0f - 52.0f;
    ol.volBar[0] = Rectangle{ barX, contentTop + 40.0f, barW, 18.0f };
    ol.volBar[1] = Rectangle{ barX, contentTop + 150.0f, barW, 18.0f };

    // Shared bottom row: APPLY left of centre, RESET to its right.
    ol.apply = Rectangle{ p.x + p.width * 0.5f - 184.0f,
                          p.y + p.height - 52.0f, 160.0f, 34.0f };
    ol.reset = Rectangle{ p.x + p.width * 0.5f + 4.0f,
                          p.y + p.height - 52.0f, 180.0f, 34.0f };
    return ol;
}

OptionsPanel::Result OptionsPanel::UpdateContent(Rectangle panel, Rectangle close)
{
    const OptionsLayout ol = ComputeOptionsLayout(panel);
    const Vector2 mouse = GetMousePosition();
    const bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    const bool held    = IsMouseButtonDown(MOUSE_BUTTON_LEFT);

    auto setVol = [&](int idx, float x)
    {
        const Rectangle& bar = ol.volBar[idx];
        const float f = std::clamp((x - bar.x) / bar.width, 0.0f, 1.0f);
        const int v = static_cast<int>(std::lround(f * 100.0f));
        if (idx == 0) m_optMusic = v; else m_optSfx = v;
    };

    // X close — the ONLY way out besides APPLY; pending values are
    // simply discarded.
    if (clicked && CheckCollisionPointRec(mouse, close))
    {
        PlayUiClick();
        return Result::Closed;
    }

    // Category tabs.
    if (clicked)
    {
        for (int i = 0; i < 2; ++i)
        {
            if (CheckCollisionPointRec(mouse, ol.tab[i]))
            {
                PlayUiClick();
                m_optCategory = static_cast<OptionsCategory>(i);
                return Result::None;
            }
        }
    }

    if (m_optCategory == OptionsCategory::Audio)
    {
        // Volume sliders: press sets the value and starts a drag; while
        // held the value tracks the cursor silently (click only on the
        // initial press, so dragging never machine-guns the sound).
        if (m_volDrag >= 0)
        {
            if (held) setVol(m_volDrag, mouse.x);
            else      m_volDrag = -1;
        }
        else if (clicked)
        {
            for (int i = 0; i < 2; ++i)
            {
                if (CheckCollisionPointRec(mouse, ol.volBar[i]))
                {
                    PlayUiClick();
                    setVol(i, mouse.x);
                    m_volDrag = i;
                    return Result::None;
                }
            }
        }
    }
    // CONTROLS is informational only — nothing to update.

    // APPLY: commit both pending volumes together. The audio system reads
    // GetGameSettings() at play time, so storing the values IS the apply.
    if (clicked && CheckCollisionPointRec(mouse, ol.apply))
    {
        PlayUiClick();
        GameSettings& gs = GetGameSettings();
        if (gs.musicVolume != m_optMusic / 100.0f ||
            gs.sfxVolume   != m_optSfx   / 100.0f)
        {
            gs.musicVolume = m_optMusic / 100.0f;
            gs.sfxVolume   = m_optSfx   / 100.0f;
        }
        // APPLY commits first, then closes the panel — the player lands
        // back on whichever menu hosted it without a second X click.
        return Result::Closed;
    }

    // RESET TO DEFAULTS: pending only — applied state is untouched.
    if (clicked && CheckCollisionPointRec(mouse, ol.reset))
    {
        PlayUiClick();
        m_optMusic = 100; m_optSfx = 100;
        m_volDrag = -1;
        return Result::None;
    }

    return Result::None;
}

OptionsPanel::Result OptionsPanel::Update()
{
    const Rectangle panel = PanelRect();
    const Rectangle close{
        panel.x + panel.width - CLOSE_MARGIN - CLOSE_SIZE,
        panel.y + CLOSE_MARGIN,
        CLOSE_SIZE, CLOSE_SIZE
    };
    return UpdateContent(panel, close);
}

void OptionsPanel::DrawContent(Rectangle panel, Rectangle close) const
{
    const OptionsLayout ol = ComputeOptionsLayout(panel);
    const Rectangle& p = panel;
    const Vector2 mouse = GetMousePosition();
    const UiKit& kit = GetUiKit();

    DrawUiPanel(p.x, p.y, p.width, p.height);

    // Title + X close.
    const char* title = "OPTIONS";
    const int titleScale = 3;
    DrawPixelText(title,
        static_cast<int>(p.x + (p.width - PixelTextWidth(title, titleScale)) * 0.5f),
        static_cast<int>(p.y + 26.0f), titleScale, PANEL_GOLD);
    DrawUiInset(close.x, close.y, close.width, close.height);
    if (CheckCollisionPointRec(mouse, close))
    {
        DrawUiFocusFrame(close.x, close.y, close.width, close.height);
    }
    DrawPixelText("X",
        static_cast<int>(close.x + (close.width - PixelTextWidth("X", 2)) * 0.5f),
        static_cast<int>(close.y + (close.height - 14.0f * 2) * 0.5f), 2, RAYWHITE);

    // Category tabs.
    static const char* TAB_LABEL[2] = { "AUDIO", "CONTROLS" };
    for (int i = 0; i < 2; ++i)
    {
        const bool sel = (static_cast<int>(m_optCategory) == i);
        DrawUiInset(ol.tab[i].x, ol.tab[i].y, ol.tab[i].width, ol.tab[i].height);
        if (sel || CheckCollisionPointRec(mouse, ol.tab[i]))
        {
            DrawUiFocusFrame(ol.tab[i].x, ol.tab[i].y,
                             ol.tab[i].width, ol.tab[i].height);
        }
        const int tw = PixelTextWidth(TAB_LABEL[i], 1);
        DrawPixelText(TAB_LABEL[i],
            static_cast<int>(ol.tab[i].x + (ol.tab[i].width - tw) * 0.5f),
            static_cast<int>(ol.tab[i].y + (ol.tab[i].height - 12.0f) * 0.5f),
            1, sel ? PANEL_GOLD : RAYWHITE);
    }

    const float contentTop = p.y + 108.0f;
    const int ts = 1; // body text scale

    if (m_optCategory == OptionsCategory::Audio)
    {
        struct { const char* label; int value; int idx; } sliders[2] = {
            { "MUSIC VOLUME",  m_optMusic, 0 },
            { "SOUND FX",      m_optSfx,   1 }
        };
        for (const auto& s : sliders)
        {
            const float ly = (s.idx == 0) ? contentTop + 18.0f
                                          : contentTop + 128.0f;
            const Rectangle& bar = ol.volBar[s.idx];
            DrawPixelText(s.label, static_cast<int>(p.x + 20),
                          static_cast<int>(ly), ts, RAYWHITE);
            DrawUiBar(bar.x, bar.y, bar.width, bar.height,
                      s.value / 100.0f, kit.barFill, RAYWHITE);
            char pct[8];
            std::snprintf(pct, sizeof(pct), "%d%%", s.value);
            DrawPixelText(pct,
                static_cast<int>(bar.x + bar.width + 8.0f),
                static_cast<int>(bar.y + 3.0f), ts, PANEL_GOLD);
        }
        DrawPixelText("Changes apply on APPLY - closing discards them.",
            static_cast<int>(p.x + 20), static_cast<int>(contentTop + 190),
            ts, Color{ 150, 150, 175, 255 });
    }
    else // OptionsCategory::Controls — informational table of REAL bindings
    {
        static const char* CONTROLS[][3] = {
            { "MOUSE",        "Steer ship",            "Ship follows the cursor" },
            { "LEFT CLICK",   "Toggle shooting",       "Single click toggles fire on/off" },
            { "1 / 2 / 3 / 4", "Select weapon",        "Or click the slots beside the hearts" },
            { "E",            "Directional shield",    "Front + side shield, 4s / 8s cooldown" },
            { "SHIFT",        "Acceleration boost",    "Full energy bar; drains while active" },
            { "Q (hold)",     "Energy Wave",           "Late-game reward ability" },
            { "T",            "Time Slow",             "Late-game reward ability" },
            { "SPACE",        "Orbit Splash",          "Late-game reward ability" },
            { "ESC",          "Quit game",              "Exits immediately, even mid-game" },
            { "F10",          "Dev menu",              "Developer testing menu" }
        };
        const float y0 = contentTop + 4.0f;
        const float rowH = 20.0f;
        DrawPixelText("INPUT",       static_cast<int>(p.x + 24),  static_cast<int>(y0 - 18), ts, PANEL_GOLD);
        DrawPixelText("ACTION",      static_cast<int>(p.x + 170), static_cast<int>(y0 - 18), ts, PANEL_GOLD);
        DrawPixelText("DESCRIPTION", static_cast<int>(p.x + 360), static_cast<int>(y0 - 18), ts, PANEL_GOLD);
        for (int i = 0; i < 10; ++i)
        {
            const float ry = y0 + i * rowH;
            DrawPixelText(CONTROLS[i][0], static_cast<int>(p.x + 24),  static_cast<int>(ry), ts, PANEL_GOLD);
            DrawPixelText(CONTROLS[i][1], static_cast<int>(p.x + 170), static_cast<int>(ry), ts, RAYWHITE);
            DrawPixelText(CONTROLS[i][2], static_cast<int>(p.x + 360), static_cast<int>(ry), ts,
                          Color{ 190, 190, 210, 255 });
        }
    }

    // Shared APPLY / RESET buttons — reachable from every category.
    auto drawBtn = [&](const Rectangle& r, const char* label, Color col)
    {
        DrawUiInset(r.x, r.y, r.width, r.height);
        if (CheckCollisionPointRec(mouse, r))
        {
            DrawUiFocusFrame(r.x, r.y, r.width, r.height);
        }
        const int tw = PixelTextWidth(label, 1);
        DrawPixelText(label,
            static_cast<int>(r.x + (r.width - tw) * 0.5f),
            static_cast<int>(r.y + (r.height - 12.0f) * 0.5f), 1, col);
    };
    drawBtn(ol.apply, "APPLY",            PANEL_GOLD);
    drawBtn(ol.reset, "RESET TO DEFAULTS", RAYWHITE);
}

void OptionsPanel::Draw() const
{
    const Rectangle panel = PanelRect();
    const Rectangle close{
        panel.x + panel.width - CLOSE_MARGIN - CLOSE_SIZE,
        panel.y + CLOSE_MARGIN,
        CLOSE_SIZE, CLOSE_SIZE
    };
    DrawContent(panel, close);
}
