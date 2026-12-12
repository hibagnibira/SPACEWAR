// ----------------------------------------------------------------------------
// UiKit.cpp — Starship Hull UI pack adapter (see UiKit.h)
// ----------------------------------------------------------------------------
#include "UiKit.h"
#include "GameSettings.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace
{
    const char* KIT_DIR =
        "assets/ui/starship-hull-ui/Starship-Hull-UI/godot/ui_kit/";
    // bar_fill.png ships only in the engine-neutral png/ folder (the
    // ui_kit variants are the hp/mp/xp/padded fills).
    const char* BAR_DIR =
        "assets/ui/starship-hull-ui/Starship-Hull-UI/png/";
    const char* NEON_DIR =
        "assets/ui/Neon-Energy-UI-Free-Sample/icons/ion-mint/";
    const char* UI_SFX_DIR =
        "assets/ui/UI_Menu_Free_SFX_v1.0/UI_Menu_Free_SFX/WAV/";

    // Asset path resolution mirrors GameFX.cpp's LoadFxTexture: the game
    // is normally launched with the project root as CWD, but the VS
    // debugger runs it from x64/Debug — where "assets/..." fails and the
    // "../../assets/..." fallback is required. Without this every kit
    // texture (and the font metrics file) silently fails to load.
    std::string ResolveAssetPath(const std::string& relPath)
    {
        if (FileExists(relPath.c_str())) return relPath;
        return std::string("../../") + relPath;
    }

    Texture2D LoadUiTexture(const std::string& relPath)
    {
        const std::string path = ResolveAssetPath(relPath);
        Texture2D tex = LoadTexture(path.c_str());
        if (tex.id != 0)
        {
            SetTextureFilter(tex, TEXTURE_FILTER_POINT);
        }
        return tex;
    }

    void UnloadIfLoaded(Texture2D& tex)
    {
        if (tex.id != 0) UnloadTexture(tex);
    }

    // Nine-slice: corners drawn unscaled, edges stretched along one axis,
    // centre stretched to fill (the kit centres are flat plate areas).
    void DrawNineSlice(const Texture2D& tex, float x, float y, float w,
                       float h, int mL, int mT, int mR, int mB)
    {
        const float sw = static_cast<float>(tex.width);
        const float sh = static_cast<float>(tex.height);
        const float sx = x, sy = y;

        auto patch = [&](float dx, float dy, float dw, float dh,
                         float su, float sv, float sw2, float sh2)
        {
            if (dw <= 0.0f || dh <= 0.0f) return;
            DrawTexturePro(tex,
                Rectangle{ su, sv, sw2, sh2 },
                Rectangle{ dx, dy, dw, dh },
                Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
        };

        const float fML = static_cast<float>(mL), fMT = static_cast<float>(mT);
        const float fMR = static_cast<float>(mR), fMB = static_cast<float>(mB);
        const float midL = x + fML, midT = y + fMT;
        const float midR = x + w - fMR, midB = y + h - fMB;
        const float srcMidL = fML, srcMidT = fMT;
        const float srcMidR = sw - fMR, srcMidB = sh - fMB;
        const float cL = fML, cT = fMT, cR = fMR, cB = fMB;

        // Corners (unscaled source margins, unscaled dest margins)
        patch(sx,   sy,   cL,        cT,        0.0f,   0.0f,    cL,        cT);
        patch(midR, sy,   fMR,       cT,        sw - cR, 0.0f,    cR,        cT);
        patch(sx,   midB, cL,        fMB,       0.0f,   sh - cB,  cL,        cB);
        patch(midR, midB, fMR,       fMB,       sw - cR, sh - cB,  cR,        cB);
        // Edges (stretched along their long axis)
        patch(midL, sy,   midR - midL, cT,      srcMidL, 0.0f,    srcMidR - srcMidL, cT);
        patch(midL, midB, midR - midL, fMB,     srcMidL, sh - cB, srcMidR - srcMidL, cB);
        patch(sx,   midT, cL,        midB - midT, 0.0f,  srcMidT, cL,        srcMidB - srcMidT);
        patch(midR, midT, fMR,       midB - midT, sw - cR, srcMidT, cR,       srcMidB - srcMidT);
        // Centre
        patch(midL, midT, midR - midL, midB - midT,
              srcMidL, srcMidT, srcMidR - srcMidL, srcMidB - srcMidT);
    }
}

UiKit::UiKit()
{
    panel        = LoadUiTexture(std::string(KIT_DIR) + "panel.png");
    inset        = LoadUiTexture(std::string(KIT_DIR) + "inset.png");
    slot         = LoadUiTexture(std::string(KIT_DIR) + "slot.png");
    focusFrame   = LoadUiTexture(std::string(KIT_DIR) + "focus_frame.png");
    separatorH   = LoadUiTexture(std::string(KIT_DIR) + "separator_h.png");
    barFill      = LoadUiTexture(std::string(BAR_DIR) + "bar_fill.png");
    barFillHp    = LoadUiTexture(std::string(KIT_DIR) + "bar_fill_hp.png");
    barFillXp    = LoadUiTexture(std::string(KIT_DIR) + "bar_fill_xp.png");
    shieldIcon   = LoadUiTexture(std::string(NEON_DIR) + "shield-64.png");
    iconAlert    = LoadUiTexture(std::string(NEON_DIR) + "alert-64.png");
    iconVoltage  = LoadUiTexture(std::string(NEON_DIR) + "voltage-64.png");
    iconChip     = LoadUiTexture(std::string(NEON_DIR) + "chip-128.png");
    iconCell     = LoadUiTexture(std::string(NEON_DIR) + "cell-64.png");
    buttonNormal   = LoadUiTexture(std::string(KIT_DIR) + "button_normal.png");
    buttonHover    = LoadUiTexture(std::string(KIT_DIR) + "button_hover.png");
    buttonPressed  = LoadUiTexture(std::string(KIT_DIR) + "button_pressed.png");
    fontPage     = LoadUiTexture(std::string(KIT_DIR) + "font.png");

    // Gentle 53ms tap for HUD button clicks; kept below weapon-fire
    // levels so it never masks gameplay audio.
    uiClick = LoadSound(ResolveAssetPath(
        std::string(UI_SFX_DIR) + "click-soft.wav").c_str());
    if (uiClick.frameCount > 0) SetSfxVolume(uiClick, 0.8f);

    // Parse the AngelCode BMFont metrics file (one "char id=..." line per
    // glyph). Only metrics are needed — glyphs are drawn straight from
    // fontPage with DrawTexturePro.
    const std::string fntPath = ResolveAssetPath(std::string(KIT_DIR) + "font.fnt");
    if (FILE* f = nullptr; fopen_s(&f, fntPath.c_str(), "r") == 0 && f)
    {
        char line[256];
        while (std::fgets(line, sizeof(line), f))
        {
            if (std::strncmp(line, "char id=", 8) != 0) continue;
            int id = 0;
            Glyph g{};
            // "char id=N x=.. y=.. width=.. height=.. xoffset=..
            //  yoffset=.. xadvance=.. page=.. chnl=.."
            if (sscanf_s(line,
                    "char id=%d x=%d y=%d width=%d height=%d "
                    "xoffset=%d yoffset=%d xadvance=%d",
                    &id, &g.x, &g.y, &g.w, &g.h,
                    &g.xoff, &g.yoff, &g.xadv) == 8)
            {
                glyphs[id] = g;
            }
        }
        std::fclose(f);
    }
}

UiKit::~UiKit()
{
    UnloadIfLoaded(panel);
    UnloadIfLoaded(inset);
    UnloadIfLoaded(slot);
    UnloadIfLoaded(focusFrame);
    UnloadIfLoaded(separatorH);
    UnloadIfLoaded(barFill);
    UnloadIfLoaded(barFillHp);
    UnloadIfLoaded(barFillXp);
    UnloadIfLoaded(shieldIcon);
    UnloadIfLoaded(iconAlert);
    UnloadIfLoaded(iconVoltage);
    UnloadIfLoaded(iconChip);
    UnloadIfLoaded(iconCell);
    UnloadIfLoaded(buttonNormal);
    UnloadIfLoaded(buttonHover);
    UnloadIfLoaded(buttonPressed);
    UnloadIfLoaded(fontPage);
    if (uiClick.frameCount > 0) UnloadSound(uiClick);
}

const UiKit& GetUiKit()
{
    static UiKit kit;
    return kit;
}

void DrawUiPanel(float x, float y, float w, float h)
{
    DrawNineSlice(GetUiKit().panel, x, y, w, h, 7, 7, 9, 9);
}

void DrawUiInset(float x, float y, float w, float h)
{
    DrawNineSlice(GetUiKit().inset, x, y, w, h, 2, 2, 2, 2);
}

void DrawUiBar(float x, float y, float w, float h, float frac,
               const Texture2D& fillTex, Color tint)
{
    const UiKit& kit = GetUiKit();
    DrawUiInset(x, y, w, h);

    const float f = frac < 0.0f ? 0.0f : (frac > 1.0f ? 1.0f : frac);
    if (f <= 0.0f) return;

    // Fill sits inside the well with a small even margin; the kit's
    // fill sprites are flat strips designed to stretch horizontally.
    const float innerX = x + 4.0f;
    const float fillW = (w - 8.0f) * f;
    if (fillW <= 0.0f) return;

    DrawTexturePro(fillTex,
        Rectangle{ 0.0f, 0.0f, static_cast<float>(fillTex.width),
                   static_cast<float>(fillTex.height) },
        Rectangle{ innerX, y + 3.0f, fillW, h - 6.0f },
        Vector2{ 0.0f, 0.0f }, 0.0f, tint);
}

void DrawUiFocusFrame(float x, float y, float w, float h)
{
    DrawNineSlice(GetUiKit().focusFrame, x, y, w, h, 3, 3, 3, 3);
}

void DrawUiNineSlice(const Texture2D& tex, float x, float y, float w,
                     float h, int mL, int mT, int mR, int mB)
{
    DrawNineSlice(tex, x, y, w, h, mL, mT, mR, mB);
}

void DrawUiSprite(const Texture2D& tex, float x, float y, float w, float h,
                  Color tint)
{
    DrawTexturePro(tex,
        Rectangle{ 0.0f, 0.0f, static_cast<float>(tex.width),
                   static_cast<float>(tex.height) },
        Rectangle{ x, y, w, h },
        Vector2{ 0.0f, 0.0f }, 0.0f, tint);
}

void DrawUiSheetSprite(const Texture2D& tex, Rectangle src,
                       Rectangle dest, Color tint)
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

void PlayUiClick()
{
    const Sound& s = GetUiKit().uiClick;
    if (s.frameCount > 0)
    {
        PlaySfx(s);
    }
}

int PixelTextWidth(const char* text, int scale)
{
    const UiKit& kit = GetUiKit();
    int w = 0;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text);
         *p; ++p)
    {
        auto it = kit.glyphs.find(*p);
        if (it != kit.glyphs.end()) w += it->second.xadv;
    }
    return w * scale;
}

void DrawPixelText(const char* text, int x, int y, int scale, Color color)
{
    const UiKit& kit = GetUiKit();
    if (kit.fontPage.id == 0 || scale <= 0) return;

    int penX = x;
    const int penY = y;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text);
         *p; ++p)
    {
        auto it = kit.glyphs.find(*p);
        if (it == kit.glyphs.end()) continue;
        const UiKit::Glyph& g = it->second;
        DrawTexturePro(kit.fontPage,
            Rectangle{ static_cast<float>(g.x), static_cast<float>(g.y),
                       static_cast<float>(g.w), static_cast<float>(g.h) },
            Rectangle{ static_cast<float>(penX + g.xoff * scale),
                       static_cast<float>(penY + g.yoff * scale),
                       static_cast<float>(g.w * scale),
                       static_cast<float>(g.h * scale) },
            Vector2{ 0.0f, 0.0f }, 0.0f, color);
        penX += g.xadv * scale;
    }
}
