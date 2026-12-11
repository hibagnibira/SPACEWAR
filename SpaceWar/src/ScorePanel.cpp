// ----------------------------------------------------------------------------
// ScorePanel.cpp — SPACEWAR SCORE panel (see ScorePanel.h)
//
// Leaderboard panel skinned with "score menu assets.png" from the new
// full-menus package: title banner, table header/row plates, trophy
// decoration and the BACK button all come from the sheet; values are
// overlaid with the shared pixel font. The persistent system stores a
// single best run (score + completion time), so the panel renders that
// one record as rank 1 — or a "no record" message when none exists.
// ----------------------------------------------------------------------------
#include "ScorePanel.h"

#include "UiKit.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace
{
    // Panel geometry.
    constexpr float PANEL_W = 560.0f;
    constexpr float PANEL_H = 400.0f;
    constexpr float PANEL_MARGIN = 80.0f;  // keep-out from screen edges

    // Close button — identical placement/sizing to the Options Panel's
    // X close (top-right corner of the panel border).
    constexpr float CLOSE_SIZE   = 36.0f;
    constexpr float CLOSE_MARGIN = 12.0f;

    // Sprite regions inside "score menu assets.png" (1344x756).
    const Rectangle TITLE_SRC = {  76.0f,  94.0f, 314.0f,  92.0f }; // "SCORE" banner
    const Rectangle HEAD_L_SRC = {  41.0f, 267.0f, 443.0f,  33.0f }; // header strip, left
    const Rectangle HEAD_R_SRC = { 518.0f, 277.0f, 432.0f,  36.0f }; // header strip, right
    const Rectangle ROW_L_SRC  = {  46.0f, 332.0f, 431.0f,  58.0f }; // record row, left
    const Rectangle ROW_R_SRC  = { 518.0f, 332.0f, 432.0f,  58.0f }; // record row, right
    const Rectangle TROPHY_SRC = { 316.0f, 642.0f, 275.0f,  95.0f }; // rank-1 trophy art
    const Rectangle BACK_SRC   = {  45.0f, 653.0f, 254.0f,  73.0f }; // BACK button

    // Same asset-path fallback used across the project: "assets/..."
    // first (project root as CWD), then "../../assets/..." (VS debugger
    // runs the exe from x64/Debug).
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

    // Close button rect — identical placement/sizing to the Options
    // Panel's X close (top-right corner of the panel border).
    Rectangle CloseRectFor(Rectangle panel)
    {
        return Rectangle{
            panel.x + panel.width - CLOSE_MARGIN - CLOSE_SIZE,
            panel.y + CLOSE_MARGIN,
            CLOSE_SIZE, CLOSE_SIZE
        };
    }

    // Draws the shared close button exactly as the Options Panel does:
    // UiKit inset face, focus frame while hovered, centred "X" glyph.
    void DrawCloseButton(Rectangle close, const Vector2& mouse)
    {
        DrawUiInset(close.x, close.y, close.width, close.height);
        if (CheckCollisionPointRec(mouse, close))
        {
            DrawUiFocusFrame(close.x, close.y, close.width, close.height);
        }
        DrawPixelText("X",
            static_cast<int>(close.x + (close.width - PixelTextWidth("X", 2)) * 0.5f),
            static_cast<int>(close.y + (close.height - 14.0f * 2) * 0.5f), 2,
            RAYWHITE);
    }

    void DrawFallback(Rectangle p)
    {
        // Sheet missing — keep the panel usable with UiKit chrome.
        DrawUiPanel(p.x, p.y, p.width, p.height);
        DrawCloseButton(CloseRectFor(p), GetMousePosition());
        const char* title = "SCORE";
        DrawPixelText(title,
            static_cast<int>(p.x + (p.width - PixelTextWidth(title, 3)) * 0.5f),
            static_cast<int>(p.y + 26.0f), 3, Color{ 255, 215, 80, 255 });
        const char* msg = "NO RECORD YET";
        DrawPixelText(msg,
            static_cast<int>(p.x + (p.width - PixelTextWidth(msg, 2)) * 0.5f),
            static_cast<int>(p.y + p.height * 0.5f - 12.0f), 2,
            Color{ 255, 215, 80, 255 });
    }
}

ScorePanel::ScorePanel()
{
    LoadAssets();
}

ScorePanel::~ScorePanel()
{
    if (m_sheet.id != 0) UnloadTexture(m_sheet);
}

void ScorePanel::LoadAssets()
{
    if (TryLoadTexture(
            "ui/main menu/full menus/score menu assets.png", m_sheet))
    {
        // Painted UI art — smooth filtering for downscaling.
        SetTextureFilter(m_sheet, TEXTURE_FILTER_BILINEAR);
    }
}

void ScorePanel::Open()
{
    // Re-read highscore.txt so a record set since the last visit shows.
    m_record = HighScore();
}

Rectangle ScorePanel::PanelRect() const
{
    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());
    const float pw = std::min(PANEL_W, sw - PANEL_MARGIN * 2.0f);
    const float ph = std::min(PANEL_H, sh - PANEL_MARGIN * 2.0f);
    return Rectangle{ (sw - pw) * 0.5f, (sh - ph) * 0.5f, pw, ph };
}

Rectangle ScorePanel::BackRect(Rectangle panel) const
{
    // BACK button sprite (~3.5:1); centred at the panel bottom.
    const float w = 200.0f;
    const float h = w * (BACK_SRC.height / BACK_SRC.width);
    return Rectangle{
        panel.x + panel.width * 0.5f - w * 0.5f,
        panel.y + panel.height - 66.0f,
        w, h
    };
}

Rectangle ScorePanel::CloseRect(Rectangle panel) const
{
    return CloseRectFor(panel);
}

ScorePanel::Result ScorePanel::UpdateContent(Rectangle panel,
                                             Rectangle back) const
{
    const Vector2 mouse = GetMousePosition();

    if (!IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return Result::None;

    if (CheckCollisionPointRec(mouse, CloseRect(panel)) ||
        CheckCollisionPointRec(mouse, back))
    {
        PlayUiClick();
        return Result::Closed;
    }
    return Result::None;
}

ScorePanel::Result ScorePanel::Update()
{
    const Rectangle panel = PanelRect();
    return UpdateContent(panel, BackRect(panel));
}

void ScorePanel::DrawContent(Rectangle panel, Rectangle back) const
{
    const Rectangle& p = panel;

    if (m_sheet.id == 0)
    {
        DrawFallback(p);
        return;
    }

    DrawUiPanel(p.x, p.y, p.width, p.height);

    // Title banner ("SCORE" is baked into the art).
    const float titleW = 310.0f;
    const float titleH = titleW * (TITLE_SRC.height / TITLE_SRC.width);
    DrawTexturePro(m_sheet, TITLE_SRC,
                   Rectangle{ p.x + (p.width - titleW) * 0.5f,
                              p.y + 26.0f, titleW, titleH },
                   Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);

    // Close button — same X control the Options Panel uses.
    DrawCloseButton(CloseRect(p), GetMousePosition());

    // Table: the sheet's header strips and row plates are drawn as two
    // halves (left/right) across the panel width; labels and values are
    // overlaid with the shared pixel font.
    const float tableX = p.x + 30.0f;
    const float tableW = p.width - 60.0f;
    const float halfW = (tableW - 10.0f) * 0.5f;

    const float headY = p.y + 128.0f;
    const float headH = 30.0f;
    DrawTexturePro(m_sheet, HEAD_L_SRC,
                   Rectangle{ tableX, headY, halfW, headH },
                   Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
    DrawTexturePro(m_sheet, HEAD_R_SRC,
                   Rectangle{ tableX + halfW + 10.0f, headY, halfW, headH },
                   Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);

    constexpr int ts = 1;
    const Color gold = { 255, 215, 80, 255 };
    const Color ink  = { 235, 238, 250, 255 };
    DrawPixelText("RANK",
        static_cast<int>(tableX + 14.0f), static_cast<int>(headY + 9.0f),
        ts, gold);
    const char* hScore = "SCORE";
    DrawPixelText(hScore,
        static_cast<int>(tableX + halfW * 0.5f - PixelTextWidth(hScore, ts) * 0.5f),
        static_cast<int>(headY + 9.0f), ts, gold);
    const char* hTime = "TIME";
    DrawPixelText(hTime,
        static_cast<int>(tableX + tableW - PixelTextWidth(hTime, ts) - 14.0f),
        static_cast<int>(headY + 9.0f), ts, gold);

    const float rowY = headY + headH + 10.0f;
    const float rowH = 38.0f;
    DrawTexturePro(m_sheet, ROW_L_SRC,
                   Rectangle{ tableX, rowY, halfW, rowH },
                   Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
    DrawTexturePro(m_sheet, ROW_R_SRC,
                   Rectangle{ tableX + halfW + 10.0f, rowY, halfW, rowH },
                   Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);

    const float rowMidY = rowY + rowH * 0.5f;
    if (m_record.m_hasRecord)
    {
        // Single best-run record (the persistent system stores one
        // entry) — shown as rank 1. Completion time uses the same
        // MM:SS format the in-game HUD uses.
        const int totalSec = static_cast<int>(m_record.m_bestTime);
        char scoreBuf[32];
        char timeBuf[16];
        std::snprintf(scoreBuf, sizeof(scoreBuf), "%d", m_record.m_bestScore);
        std::snprintf(timeBuf,  sizeof(timeBuf),  "%02d:%02d",
                      totalSec / 60, totalSec % 60);

        const char* rank = "1";
        DrawPixelText(rank,
            static_cast<int>(tableX + 14.0f),
            static_cast<int>(rowMidY - 6.0f), ts, ink);
        DrawPixelText(scoreBuf,
            static_cast<int>(tableX + halfW * 0.5f - PixelTextWidth(scoreBuf, ts) * 0.5f),
            static_cast<int>(rowMidY - 6.0f), ts, ink);
        DrawPixelText(timeBuf,
            static_cast<int>(tableX + tableW - PixelTextWidth(timeBuf, ts) - 14.0f),
            static_cast<int>(rowMidY - 6.0f), ts, ink);
    }
    else
    {
        const char* msg = "NO RECORD YET";
        const char* hint = "FINISH A RUN TO SET ONE";
        const float msgY = rowY + rowH + 26.0f;
        DrawPixelText(msg,
            static_cast<int>(p.x + (p.width - PixelTextWidth(msg, 2)) * 0.5f),
            static_cast<int>(msgY), 2, gold);
        DrawPixelText(hint,
            static_cast<int>(p.x + (p.width - PixelTextWidth(hint, ts)) * 0.5f),
            static_cast<int>(msgY + 30.0f), ts,
            Color{ 150, 150, 175, 255 });
    }

    // Bottom row: trophy decoration + BACK button (art supplies both).
    const float backW = back.width;
    const float backH = back.height;
    const float trophyW = backW * (TROPHY_SRC.width / BACK_SRC.width);
    const float trophyH = trophyW * (TROPHY_SRC.height / TROPHY_SRC.width);
    const float groupW = trophyW + 18.0f + backW;
    const float groupX = p.x + (p.width - groupW) * 0.5f;
    const float bottomY = back.y + (backH - trophyH) * 0.5f;
    DrawTexturePro(m_sheet, TROPHY_SRC,
                   Rectangle{ groupX, bottomY, trophyW, trophyH },
                   Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
    DrawTexturePro(m_sheet, BACK_SRC, back,
                   Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
}

void ScorePanel::Draw() const
{
    const Rectangle panel = PanelRect();
    DrawContent(panel, BackRect(panel));
}
