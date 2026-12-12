// ----------------------------------------------------------------------------
// UiKit.h — Starship Hull UI pack adapter for SPACEWAR
//
// Loads the pack's sprites and BMFont once (RAII singleton) and exposes
// small draw helpers: nine-slice panel/inset, asset bar fills, and
// pixel-font text. Used by GameFX (cockpit HUD), Player (health /
// acceleration bars) and Boss (HP bar + hit counter) so every HUD
// element renders from the same real pack assets.
// ----------------------------------------------------------------------------
#pragma once

#include "raylib.h"
#include <unordered_map>

// RAII singleton of the UI pack: sprites, BMFont
// glyphs, and the click sound.
struct UiKit
{
    // Sprites (godot/ui_kit + png/ — same kit, 1x pixel size)
    Texture2D panel;        // 76x76 gunmetal plate, nine-slice 7/7/9/9
    Texture2D inset;        // 16x16 recessed well, nine-slice 2px
    Texture2D slot;         // 20x20 icon socket
    Texture2D focusFrame;   // 8x8 selection frame, nine-slice 3px
    Texture2D separatorH;   // 8x2 horizontal rule
    Texture2D barFill;      // 16x4 mint energy fill
    Texture2D barFillHp;    // 10x8 red health fill (padded)
    Texture2D barFillXp;    // 10x8 gold fill — ready/bonus state
    Texture2D shieldIcon;   // Neon-Energy ion-mint shield (64x64)
    Texture2D iconAlert;    // alert-64 — alarm + Orbit Splash status
    Texture2D iconVoltage;  // voltage-64 — Energy Wave active
    Texture2D iconChip;     // chip-128 — Damage Booster active
    Texture2D iconCell;     // cell-64 — Time Slow active
    Texture2D buttonNormal;   // 20x22 beveled button face (blank)
    Texture2D buttonHover;    // hover/selected variant
    Texture2D buttonPressed;  // pressed variant

    // UI click sound (UI_Menu_Free_SFX "click-soft.wav") — shared by the
    // pause/menu button and weapon selection so every HUD click sounds
    // identical. Played through PlayUiClick() which guards unload.
    Sound uiClick;

    // BMFont "Starship Hull" (font.fnt + font.png, 7px glyphs)
    Texture2D fontPage;
    struct Glyph
    {
        int x, y, w, h, xoff, yoff, xadv;
    };
    std::unordered_map<int, Glyph> glyphs;
    int lineHeight = 12;

    UiKit();
    ~UiKit();
};

const UiKit& GetUiKit();

// Nine-slice draw of the kit's panel plate at arbitrary size.
void DrawUiPanel(float x, float y, float w, float h);
// Nine-slice draw of the recessed well used behind bar fills.
void DrawUiInset(float x, float y, float w, float h);
// Well + stretched fill sprite. fillTex is one of the barFill* textures;
// frac clamps to [0,1]. tint multiplies the sprite (WHITE = original).
void DrawUiBar(float x, float y, float w, float h, float frac,
               const Texture2D& fillTex, Color tint);
// Kit selection frame (focus_frame.png, 3px nine-slice margins).
void DrawUiFocusFrame(float x, float y, float w, float h);
// Generic nine-slice draw for any kit texture (margins in source px).
void DrawUiNineSlice(const Texture2D& tex, float x, float y, float w,
                     float h, int mL, int mT, int mR, int mB);
// Plain stretched draw of any kit texture (slots, icons, separators).
void DrawUiSprite(const Texture2D& tex, float x, float y, float w, float h,
                  Color tint);
// Draw a sub-rectangle of a sprite sheet into dest preserving the
// source's aspect ratio, centred inside dest (used by the menu sheets
// whose inactive/activated tab sprites share layout slots).
void DrawUiSheetSprite(const Texture2D& tex, Rectangle src,
                       Rectangle dest, Color tint = WHITE);
// BMFont text. scale is an integer pixel multiplier (1 = native 7px).
int  PixelTextWidth(const char* text, int scale);
void DrawPixelText(const char* text, int x, int y, int scale, Color color);
// Short UI click ("click-soft"). Safe no-op if the asset failed to load.
void PlayUiClick();

// Pause-menu icon: compact square at the extreme top-right corner.
// The rect is shared by Game (draw + click hit-test) and Player
// (click suppression so the icon never toggles shooting).
constexpr int PAUSE_ICON_SIZE   = 40;
constexpr int PAUSE_ICON_MARGIN = 12;
inline bool PointInPauseIcon(Vector2 p)
{
    const float x0 = static_cast<float>(
        GetScreenWidth() - PAUSE_ICON_MARGIN - PAUSE_ICON_SIZE);
    return p.x >= x0 && p.x <= x0 + PAUSE_ICON_SIZE &&
           p.y >= PAUSE_ICON_MARGIN &&
           p.y <= PAUSE_ICON_MARGIN + PAUSE_ICON_SIZE;
}

// Weapon selector column: four slot.png sockets under the hearts on
// the left edge. Shared by GameFX (draw), Game (click hit-test) and
// Player (click suppression so slot clicks never toggle shooting).
constexpr int WEAPON_SLOT_SIZE  = 56;
constexpr int WEAPON_SLOT_GAP   = 8;
constexpr int WEAPON_SLOT_X     = 20;
constexpr int WEAPON_SLOT_Y0    = 104;
constexpr int WEAPON_SLOT_COUNT = 4;
inline bool PointInWeaponSlots(Vector2 p)
{
    if (p.x < WEAPON_SLOT_X ||
        p.x > WEAPON_SLOT_X + WEAPON_SLOT_SIZE)
    {
        return false;
    }
    const float pitch = WEAPON_SLOT_SIZE + WEAPON_SLOT_GAP;
    const float y1 = WEAPON_SLOT_Y0 +
        WEAPON_SLOT_COUNT * pitch - WEAPON_SLOT_GAP;
    return p.y >= WEAPON_SLOT_Y0 && p.y <= y1;
}
// Slot index under a point inside the column, or -1.
inline int WeaponSlotIndexAt(Vector2 p)
{
    if (!PointInWeaponSlots(p)) return -1;
    const int idx = static_cast<int>(
        (p.y - WEAPON_SLOT_Y0) / (WEAPON_SLOT_SIZE + WEAPON_SLOT_GAP));
    return (idx >= 0 && idx < WEAPON_SLOT_COUNT) ? idx : -1;
}
