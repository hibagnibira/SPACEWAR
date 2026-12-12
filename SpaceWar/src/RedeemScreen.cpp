// ----------------------------------------------------------------------------
// RedeemScreen.cpp — SPACEWAR wave-reward redeem overlay (see RedeemScreen.h)
// ----------------------------------------------------------------------------
#include "RedeemScreen.h"

#include "AssetLoader.h"
#include "UiKit.h"

#include <cmath>
#include <string>
#include <vector>

namespace
{
    // Sprite regions inside "redeem system.png" (1152x864, real alpha).
    // The sheet is a 5-column x 2-row card grid plus Magnus alone on the
    // third row — regions measured from the sheet's alpha components:
    //   cols x = 37/257/478/698/919 (w 196-197), rows y = 37/312/587 (h 259)
    // Card order (row-major):
    //   0 Front Shield   1 Auto Cannon   2 Acceleration  3 Damage Booster
    //   4 Energy Wave    5 Time Slow     6 Orbit Splash  7 Rocket
    //   8 Teleport       9 Zapper        10 Magnus
    constexpr float CARD_X[5] = { 37.0f, 257.0f, 478.0f, 698.0f, 919.0f };
    constexpr float CARD_W[5] = { 196.0f, 197.0f, 196.0f, 196.0f, 196.0f };
    constexpr float CARD_Y[3] = { 37.0f, 312.0f, 587.0f };
    constexpr float CARD_H    = 259.0f;

    Rectangle CardSrc(int index)
    {
        const int col = index % 5;
        const int row = index / 5;
        return Rectangle{ CARD_X[col], CARD_Y[row], CARD_W[col], CARD_H };
    }

    // Rewards granted by each completed wave — the player's specified
    // progression, mapped onto sheet indices. Order inside a wave is the
    // display order left-to-right.
    //   Wave 1: Front Shield
    //   Wave 2: Rocket + Acceleration
    //   Wave 3: Damage Booster + Energy Wave
    //   Wave 4: Time Slow + Orbit Splash + Zapper
    //   Wave 5: Teleport + Auto Cannon + Magnus
    const int WAVE_CARDS[5][3] = {
        { 0, -1, -1 },   // Wave 1
        { 7, 2, -1 },    // Wave 2
        { 3, 4, -1 },    // Wave 3
        { 5, 6, 9 },     // Wave 4
        { 8, 1, 10 }     // Wave 5
    };
    const int WAVE_CARD_COUNT[5] = { 1, 2, 2, 3, 3 };

    constexpr float REOPEN_DELAY = 10.0f; // seconds before LEFT reopens

    // Reveal animation timing (seconds). Entrance: darken + pink glow
    // ramp, then cards stagger in; the glow keeps a soft ambient level
    // that decays gently while the cards stay fully interactive. Exit:
    // cards fade first, glow + overlay dissolve together, then Closed.
    constexpr float ENTER_TIME     = 0.9f;
    constexpr float EXIT_TIME      = 0.8f;
    constexpr float CARD_STAGGER   = 0.12f; // per-card reveal delay
    constexpr float CARD_REVEAL    = 0.55f; // per-card fade/scale duration
    constexpr float EXIT_CARD_FADE = 0.45f; // exit card fade duration
    constexpr float GLOW_HOLD_DECAY = 0.7f; // ambient glow fade rate (1/s)

    // Card display geometry (screen space): fixed card height, width from
    // the sheet's card aspect, equal gaps, the whole group centred.
    constexpr float CARD_H_FRAC = 0.44f;  // of screen height
    constexpr float CARD_GAP_FRAC = 0.30f; // of card width

    const Color REDEEM_DIM   = { 2, 4, 14, 190 };
    const Color REDEEM_DIM2  = { 0, 0, 0, 210 };   // info state backdrop
    const Color REDEEM_GOLD  = { 255, 215, 80, 255 };
    const Color REDEEM_HINT  = { 190, 196, 214, 255 };
    const Color REDEEM_BODY  = { 226, 230, 244, 255 }; // description text
    const Color REDEEM_STAT  = { 255, 236, 170, 255 }; // stat lines
    const Color REDEEM_NOTE  = { 140, 220, 255, 255 }; // availability notes

    // Pink neon glow palette — rose-magenta, never purple.
    const Color GLOW_OUTER = { 255,  80, 160, 255 };
    const Color GLOW_MID   = { 255, 120, 190, 255 };
    const Color GLOW_CORE  = { 255, 175, 215, 255 };

    float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
    float Smooth(float t)  { t = Clamp01(t); return t * t * (3.0f - 2.0f * t); }

    // ---- Item information content ---------------------------------------
    // Indexed by SHEET card index (0-10), not by display order — the same
    // table serves every wave's card set. Copy is the approved game-facing
    // text; stats mirror the live constants in Game.cpp/Player.cpp.
    struct ItemInfo
    {
        const char* name;
        const char* desc;
        const char* stat[5];
        int         statCount;
        const char* note; // optional availability/mechanic clarification
    };

    const ItemInfo ITEM_INFO[11] = {
        // 0 Front Shield — E-key directional shield (Wave-1 reward)
        { "FRONT SHIELD",
          "Deploys a directional energy shield that blocks incoming attacks "
          "from the front and sides.",
          { "DURATION: 4 SECONDS", "COOLDOWN: 8 SECONDS", "ACTIVATION: E" },
          3, nullptr },
        // 1 Auto Cannon — baseline weapon, available from game start
        { "AUTO CANNON",
          "Fires continuous single-projectile shots at enemy targets with a "
          "consistent firing rate.",
          { "DAMAGE: 1 PER PROJECTILE",
            "PROJECTILE SPEED: 900 PX/S",
            "FIRE RATE: 4 SHOTS/S" },
          3, nullptr },
        // 2 Acceleration — Shift energy boost (Wave-2 reward)
        { "ACCELERATION",
          "Temporarily doubles the player's maximum movement speed while "
          "activating a protective shield at the front of the ship.",
          { "NORMAL MAX SPEED: 420 PX/S",
            "BOOSTED MAX SPEED: 840 PX/S",
            "DURATION: APPROXIMATELY 4 SECONDS",
            "RECHARGE TIME: APPROXIMATELY 8 SECONDS" },
          4, nullptr },
        // 3 Damage Booster — x2 damage pickup buff
        { "DAMAGE BOOSTER",
          "Doubles the damage dealt by all player weapons for a limited "
          "time. Collect additional Damage Booster stones to extend its "
          "duration.",
          { "DAMAGE MULTIPLIER: X2",
            "DURATION: 10 SECONDS PER COLLECTED STONE" },
          2, nullptr },
        // 4 Energy Wave — hold-Q screen clear
        { "ENERGY WAVE",
          "Unleashes a powerful energy burst around the player, destroying "
          "nearby enemies and clearing incoming projectiles, bombs and "
          "asteroids.",
          { "EFFECT RADIUS: 400 PX",
            "CHARGE REQUIREMENT: 10 ENERGY STONES",
            "ACTIVATION: HOLD Q" },
          3, "NOTE: DOES NOT AFFECT THE FINAL BOSS." },
        // 5 Time Slow — T-key slow motion (Wave-5+)
        { "TIME SLOW",
          "Temporarily freezes enemy movement and slows incoming enemy "
          "projectiles, giving the player more time to react.",
          { "DURATION: 5 SECONDS",
            "COOLDOWN: 20 SECONDS",
            "ENEMY PROJECTILE SPEED: 35% OF NORMAL",
            "ACTIVATION: T" },
          4, nullptr },
        // 6 Orbit Splash — Space-key defensive spin
        { "ORBIT SPLASH",
          "Spins the player's ship while providing complete damage immunity, "
          "generating a continuous spiral of projectiles for visual "
          "defense.",
          { "DURATION: 10 SECONDS",
            "COOLDOWN: 20 SECONDS",
            "PROJECTILE SPEED: 2250 PX/S",
            "ACTIVATION: SPACE" },
          4, "NOTE: PROJECTILES DO NOT DAMAGE ENEMIES DURING THIS ABILITY." },
        // 7 Rocket — Weapon 3 paired bursts (Wave-2 reward)
        { "ROCKET",
          "Fires paired rockets from six rotating launch ports, delivering "
          "continuous projectile damage to enemy targets.",
          { "DAMAGE: 1 PER ROCKET",
            "PROJECTILE SPEED: 900 PX/S",
            "FIRE RATE: APPROXIMATELY 10 ROCKETS/S" },
          3, nullptr },
        // 8 Teleport — boss-fight reposition pickup (Wave-5 reward)
        { "TELEPORT",
          "Instantly transports the player to the opposite side of the boss, "
          "providing a strategic repositioning opportunity during the final "
          "battle.",
          { "TYPE: ONE-TIME PICKUP",
            "SPAWN CONDITION: BOSS HEALTH AT OR BELOW 25%",
            "USES: ONCE PER BOSS FIGHT" },
          3, nullptr },
        // 9 Zapper — Weapon 4 twin prongs, Final Round only
        { "ZAPPER",
          "Fires two simultaneous electrical projectiles, delivering rapid "
          "attacks against enemy targets.",
          { "DAMAGE: 1 PER PROJECTILE",
            "PROJECTILES PER SHOT: 2",
            "FIRE RATE: 4 VOLLEYS/S",
            "PROJECTILE SPEED: 900 PX/S",
            "WEAPON KEY: 4" },
          5, "NOTE: AVAILABLE DURING THE FINAL ROUND ONLY." },
        // 10 Magnet — Magnus card, Final Round stone attraction
        { "MAGNET",
          "Activates a magnetic field that attracts all collectible stones "
          "across the battlefield, including healing, energy and damage "
          "stones.",
          { "DURATION: 10 SECONDS",
            "ATTRACTION SPEED: UP TO 2400 PX/S",
            "ATTRACTION RANGE: ARENA-WIDE" },
          3, nullptr }
    };

    // Word-wrap for the kit's BMFont: splits on spaces so no word is
    // broken; a single over-long word is hard-split at the width limit.
    // Words are always re-joined with a real space — the previous version
    // measured "line word" but stored "lineword", which is what made the
    // text read as joined words.
    std::vector<std::string> WrapPixelText(const char* text, float maxWidth,
                                           int scale)
    {
        auto fits = [&](const std::string& s)
        {
            return PixelTextWidth(s.c_str(), scale) <= maxWidth;
        };

        std::vector<std::string> words;
        const char* p = text;
        while (*p != '\0')
        {
            while (*p == ' ') ++p;
            if (*p == '\0') break;
            const char* wordEnd = p;
            while (*wordEnd != '\0' && *wordEnd != ' ') ++wordEnd;
            words.emplace_back(p, wordEnd - p);
            p = wordEnd;
        }

        std::vector<std::string> lines;
        std::string cur;
        for (const std::string& word : words)
        {
            if (!cur.empty() && !fits(cur + " " + word))
            {
                lines.push_back(cur);
                cur.clear();
            }
            cur = cur.empty() ? word : cur + " " + word;

            // Last resort: a word wider than the whole column is split
            // at the widest fitting prefix until it fits.
            while (!cur.empty() && !fits(cur))
            {
                size_t cut = cur.size();
                while (cut > 1 && !fits(cur.substr(0, cut))) --cut;
                if (cut <= 1)
                {
                    lines.push_back(cur); // cannot fit even one char
                    cur.clear();
                    break;
                }
                lines.push_back(cur.substr(0, cut));
                cur.erase(0, cut);
            }
        }
        if (!cur.empty()) lines.push_back(cur);
        return lines;
    }

    using AssetLoader::TryLoadTexture;
}

RedeemScreen::RedeemScreen()
{
    LoadAssets();
}

RedeemScreen::~RedeemScreen()
{
    if (m_sheet.id != 0) UnloadTexture(m_sheet);
}

void RedeemScreen::LoadAssets()
{
    m_ready = TryLoadTexture("waves/redeem system.png", m_sheet);
    if (m_ready)
    {
        // Painted UI art — smooth filtering for downscaling.
        SetTextureFilter(m_sheet, TEXTURE_FILTER_BILINEAR);
    }
}

void RedeemScreen::Open(int completedWave)
{
    if (completedWave < 1 || completedWave > 5) return;

    m_cards.clear();
    for (int i = 0; i < WAVE_CARD_COUNT[completedWave - 1]; ++i)
    {
        m_cards.push_back(WAVE_CARDS[completedWave - 1][i]);
    }
    m_lastCards = m_cards; // reopen shows exactly this set again

    m_anim = Anim::Enter;
    m_animTimer = 0.0f;
    m_panel = Panel::Cards;
    m_hoverCard = -1;
    m_infoCard = -1;
}

RedeemScreen::Layout RedeemScreen::ComputeLayout() const
{
    Layout layout{};
    layout.count = static_cast<int>(m_cards.size());
    if (layout.count <= 0) return layout;

    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());

    const float cardH = sh * CARD_H_FRAC;
    const float cardW = cardH * (196.0f / CARD_H); // sheet card aspect
    const float gap   = cardW * CARD_GAP_FRAC;
    const float groupW = layout.count * cardW + (layout.count - 1) * gap;
    const float x0 = (sw - groupW) * 0.5f;
    const float y  = (sh - cardH) * 0.5f;

    for (int i = 0; i < layout.count; ++i)
    {
        layout.card[i] = Rectangle{ x0 + i * (cardW + gap), y, cardW, cardH };
    }
    return layout;
}

void RedeemScreen::Update(float dt)
{
    // Reopen cooldown always ticks — Game only calls this during normal
    // gameplay, so pause/dev-menu/main-menu freezes hold it in place.
    if (m_reopenCooldown > 0.0f)
    {
        m_reopenCooldown -= dt;
        if (m_reopenCooldown < 0.0f) m_reopenCooldown = 0.0f;
    }

    switch (m_anim)
    {
    case Anim::Closed:
        // LEFT ARROW reopens the latest reward set (entrance animation
        // included) once the cooldown has fully elapsed — edge-triggered,
        // so a held key cannot retrigger.
        if (m_reopenCooldown <= 0.0f && !m_lastCards.empty() &&
            IsKeyPressed(KEY_LEFT))
        {
            m_cards = m_lastCards;
            m_panel = Panel::Cards;
            m_hoverCard = -1;
            m_infoCard = -1;
            m_anim = Anim::Enter;
            m_animTimer = 0.0f;
        }
        return;

    case Anim::Enter:
        // No input until the reveal finishes — clicks can't land on
        // cards that are still fading in.
        m_animTimer += dt;
        if (m_animTimer >= ENTER_TIME)
        {
            m_anim = Anim::Hold;
            m_animTimer = 0.0f;
        }
        return;

    case Anim::Hold:
        m_animTimer += dt; // drives the ambient glow decay in Draw
        break;

    case Anim::Exit:
        // Gameplay stays frozen until the dissolve completes — the
        // cooldown starts only once the screen is fully gone.
        m_animTimer += dt;
        if (m_animTimer >= EXIT_TIME)
        {
            m_anim = Anim::Closed;
            m_animTimer = 0.0f;
            m_panel = Panel::Cards;
            m_hoverCard = -1;
            m_infoCard = -1;
            m_reopenCooldown = REOPEN_DELAY;
        }
        return;
    }

    const Layout layout = ComputeLayout();
    const Vector2 mouse = GetMousePosition();

    // Information state: modal placeholder — LEFT ARROW is the only way
    // back to the card row (its own asset arrives later).
    if (m_panel == Panel::Info)
    {
        if (IsKeyPressed(KEY_LEFT))
        {
            m_panel = Panel::Cards;
            m_hoverCard = -1;
        }
        return;
    }

    // Card row: hover highlights, click opens the info state, click
    // anywhere else starts the exit animation — card hits are tested
    // FIRST so selecting a card can never fall through to dismiss.
    int hovered = -1;
    for (int i = 0; i < layout.count; ++i)
    {
        if (CheckCollisionPointRec(mouse, layout.card[i]))
        {
            hovered = i;
            break;
        }
    }

    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        PlayUiClick();
        if (hovered >= 0)
        {
            m_panel = Panel::Info;
            m_infoCard = hovered;
            m_hoverCard = -1;
        }
        else
        {
            m_anim = Anim::Exit;
            m_animTimer = 0.0f;
        }
        return;
    }

    m_hoverCard = hovered;
}

void RedeemScreen::Draw() const
{
    if (m_anim == Anim::Closed) return;

    const float sw = static_cast<float>(GetScreenWidth());
    const float sh = static_cast<float>(GetScreenHeight());
    const Layout layout = ComputeLayout();

    // ---- Envelopes -------------------------------------------------------
    // dimA: overlay darkness 0..190. glowK: neon intensity 0..1.
    // cardK[i]-style reveal is computed per card below.
    float dimA = REDEEM_DIM.a;
    float glowK = 0.0f;
    float cardFade = 1.0f;   // uniform multiplier (exit path)

    if (m_anim == Anim::Enter)
    {
        const float t = Smooth(m_animTimer / ENTER_TIME);
        dimA = REDEEM_DIM.a * t;
        glowK = Smooth(m_animTimer / 0.55f); // glow leads the cards
    }
    else if (m_anim == Anim::Hold)
    {
        dimA = REDEEM_DIM.a;
        // Neon peaks on entry then settles to a soft ambient level —
        // the cards stay fully bright while the glow breathes down.
        glowK = 0.45f + 0.55f *
            std::exp(-m_animTimer * GLOW_HOLD_DECAY);
    }
    else // Anim::Exit
    {
        const float t = Smooth(m_animTimer / EXIT_TIME);
        dimA = REDEEM_DIM.a * (1.0f - t);
        glowK = (0.45f + 0.55f *
            std::exp(-2.0f)) * (1.0f - t); // dissolve from ambient level
        cardFade = 1.0f - Smooth(m_animTimer / EXIT_CARD_FADE);
    }

    // ---- Darkened gameplay behind everything -----------------------------
    DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                  Color{ REDEEM_DIM.r, REDEEM_DIM.g, REDEEM_DIM.b,
                         static_cast<unsigned char>(dimA) });

    // ---- Pink neon glow, centred behind the card row ---------------------
    // Layered radial gradients: wide faint rose, mid shell, hot core.
    // DrawCircleGradient fades the colour to transparent at the rim.
    if (glowK > 0.01f)
    {
        const float cx = sw * 0.5f;
        const float cy = sh * 0.5f;
        const float R = (sw > sh ? sw : sh) * 0.42f;
        const Color outerTransparent = { 0, 0, 0, 0 };
        DrawCircleGradient({ cx, cy }, R,
                           Fade(GLOW_OUTER, 0.16f * glowK), outerTransparent);
        DrawCircleGradient({ cx, cy }, R * 0.60f,
                           Fade(GLOW_MID, 0.26f * glowK), outerTransparent);
        DrawCircleGradient({ cx, cy }, R * 0.30f,
                           Fade(GLOW_CORE, 0.34f * glowK), outerTransparent);
    }

    // ---- Reward cards ------------------------------------------------------
    const bool interactive = (m_anim == Anim::Hold);
    for (int i = 0; i < layout.count; ++i)
    {
        const Rectangle& slot = layout.card[i];

        // Per-card reveal: staggered fade + slight scale-up on entry,
        // uniform fade-out on exit. Positions never move — only the
        // drawn rectangle breathes around its own centre.
        float k = 1.0f;
        if (m_anim == Anim::Enter)
        {
            k = Smooth((m_animTimer - i * CARD_STAGGER) / CARD_REVEAL);
        }
        else if (m_anim == Anim::Exit)
        {
            k = cardFade;
        }
        if (k <= 0.001f) continue;

        const float s = 0.90f + 0.10f * k;
        const float cw = slot.width * s;
        const float ch = slot.height * s;
        const Rectangle dest = {
            slot.x + (slot.width - cw) * 0.5f,
            slot.y + (slot.height - ch) * 0.5f, cw, ch
        };
        const unsigned char alpha =
            static_cast<unsigned char>(255.0f * k);

        if (m_sheet.id != 0)
        {
            const bool hov = interactive && (i == m_hoverCard);
            const Color tint = hov
                ? Color{ 255, 236, 170, alpha }
                : Color{ 255, 255, 255, alpha };
            DrawTexturePro(m_sheet, CardSrc(m_cards[i]), dest,
                           Vector2{ 0.0f, 0.0f }, 0.0f, tint);
        }
        else
        {
            // Fallback if the sheet failed to load: kit panel + pixel
            // label so the screen still communicates the reward set.
            DrawUiPanel(dest.x, dest.y, dest.width, dest.height);
            const char* label = TextFormat("REWARD %d", m_cards[i] + 1);
            const int scale = 2;
            const int tw = PixelTextWidth(label, scale);
            DrawPixelText(label,
                static_cast<int>(dest.x + (dest.width - tw) * 0.5f),
                static_cast<int>(dest.y + (dest.height - 16.0f * scale) * 0.5f),
                scale, Fade(REDEEM_GOLD, k));
        }
    }

    // ---- Info placeholder / hints (interactive hold only) -----------------
    if (!interactive) return;

    if (m_panel == Panel::Info)
    {
        // Darker veil over the frozen card row, then the item's real
        // information panel (name / description / statistics / note).
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), REDEEM_DIM2);
        DrawInfoPanel(sw, sh);
    }
    else
    {
        // Dismiss hint while browsing the card row.
        constexpr const char* HINT = "CLICK A CARD FOR DETAILS - CLICK OUTSIDE TO CONTINUE";
        const int hw = PixelTextWidth(HINT, 1);
        DrawPixelText(HINT,
            static_cast<int>(sw * 0.5f - hw * 0.5f),
            static_cast<int>(sh - 34.0f), 1, REDEEM_HINT);
    }
}

// ----------------------------------------------------------------------------
// DrawInfoPanel — item detail card for the clicked reward. Layout: kit
// panel plate; the reward's own sprite thumbnail on the left; name in
// large gold pixel type, wrapped description, one stat line each, and an
// optional availability/mechanic note. All text is kit BMFont — the same
// typography every other menu uses.
// ----------------------------------------------------------------------------
void RedeemScreen::DrawInfoPanel(float sw, float sh) const
{
    if (m_infoCard < 0 || m_infoCard >= static_cast<int>(m_cards.size()))
    {
        return;
    }
    const ItemInfo& info = ITEM_INFO[m_cards[m_infoCard]];

    // Panel geometry: wide enough for the longest stat line at scale 2.
    constexpr float PANEL_W = 800.0f;
    constexpr float PANEL_H = 520.0f;
    const float px = (sw - PANEL_W) * 0.5f;
    const float py = (sh - PANEL_H) * 0.5f;
    DrawUiPanel(px, py, PANEL_W, PANEL_H);

    // Reward card on the LEFT at full presence — same sprite, aspect
    // preserved, sized to the panel's inner height band.
    constexpr float THUMB_H = 220.0f;
    const float thumbW = THUMB_H * (196.0f / CARD_H);
    const Rectangle thumbDest = {
        px + 30.0f,
        py + (PANEL_H - THUMB_H) * 0.5f,
        thumbW, THUMB_H
    };
    if (m_sheet.id != 0)
    {
        DrawTexturePro(m_sheet, CardSrc(m_cards[m_infoCard]), thumbDest,
                       Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
    }

    // Text column right of the card — all content lives beside it,
    // never underneath.
    const float tx = thumbDest.x + thumbW + 34.0f;
    const float textW = px + PANEL_W - 30.0f - tx;
    float ty = py + 34.0f;

    // Vertical rhythm at scale 2 (~14px glyphs): 24px body lines.
    constexpr float BODY_LH = 24.0f;
    constexpr float STAT_LH = 26.0f;

    // Name — prominent, gold, scale 3 (~21px glyphs).
    constexpr int NAME_SCALE = 3;
    DrawPixelText(info.name, static_cast<int>(tx), static_cast<int>(ty),
                  NAME_SCALE, REDEEM_GOLD);
    ty += 12.0f * NAME_SCALE + 18.0f;

    // Description — wrapped to the column, body colour, scale 2.
    const std::vector<std::string> descLines =
        WrapPixelText(info.desc, textW, 2);
    for (const std::string& line : descLines)
    {
        DrawPixelText(line.c_str(), static_cast<int>(tx),
                      static_cast<int>(ty), 2, REDEEM_BODY);
        ty += BODY_LH;
    }
    ty += 14.0f;

    // Statistics — one "LABEL: VALUE" line each, warm stat colour,
    // scale 2 with extra leading so rows read as a list.
    for (int i = 0; i < info.statCount; ++i)
    {
        DrawPixelText(info.stat[i], static_cast<int>(tx),
                      static_cast<int>(ty), 2, REDEEM_STAT);
        ty += STAT_LH;
    }

    // Optional note — availability/mechanic clarification, muted blue.
    if (info.note != nullptr)
    {
        ty += 8.0f;
        const std::vector<std::string> noteLines =
            WrapPixelText(info.note, textW, 2);
        for (const std::string& line : noteLines)
        {
            DrawPixelText(line.c_str(), static_cast<int>(tx),
                          static_cast<int>(ty), 2, REDEEM_NOTE);
            ty += BODY_LH;
        }
    }

    // Back hint — bottom centre of the panel, scale 2 for readability.
    constexpr const char* HINT = "PRESS LEFT ARROW TO GO BACK";
    const int hw = PixelTextWidth(HINT, 2);
    DrawPixelText(HINT,
        static_cast<int>(px + (PANEL_W - hw) * 0.5f),
        static_cast<int>(py + PANEL_H - 34.0f), 2, REDEEM_HINT);
}
