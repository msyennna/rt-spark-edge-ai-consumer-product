#pragma once
// ============================================================================
// StudySense local UI design system: black canvas + adaptive layout.
//
// Colours are authored as RGB888 constants (same values documented in
// docs/LOCAL_UI.md) and converted to RGB565 at compile time. Accents are
// always paired with a distinct vector icon AND a text label so state is
// never conveyed by colour alone (colour-blind-safe presentation).
//
// All constants are constexpr: zero RAM cost.
// ============================================================================
#include <stdint.h>
#include "board_ui_pins.h"

// Compile-time RGB888 -> RGB565 conversion.
constexpr uint16_t uiRgb565(uint32_t rgb888)
{
    return (uint16_t)((((rgb888 >> 16) & 0xF8u) << 8) |
                      (((rgb888 >> 8) & 0xFCu) << 3) |
                      ((rgb888 & 0xF8u) >> 3));
}

namespace ui_theme {

// --- Surfaces ---------------------------------------------------------------
constexpr uint32_t kBg888 = 0x000000;      // #000000 canvas
constexpr uint32_t kCard888 = 0x16181D;    // #16181D hero and header surfaces
constexpr uint32_t kTile888 = 0x1D2027;    // #1D2027 tile and diagnostics surfaces
constexpr uint32_t kBorder888 = 0x383C45;  // #383C45 idle dot
constexpr uint32_t kTrack888 = 0x30343B;   // #30343B empty gauges and progress dots
constexpr uint32_t kRingTrack888 = 0x2A2D35;
constexpr uint32_t kText888 = 0xF5F5F7;    // #F5F5F7 primary text
constexpr uint32_t kTextDim888 = 0xC7CBD1; // #C7CBD1 diagnostics detail text
constexpr uint32_t kMuted888 = 0xA1A1AA;   // #A1A1AA secondary / label text
constexpr uint32_t kDim888 = 0x8E929B;     // #8E929B tertiary tag text

// --- Semantic accents -------------------------------------------------------
constexpr uint32_t kEmerald888 = 0x30D158; // #30D158 STUDY READY / OK
constexpr uint32_t kAmber888 = 0xF59E0B;   // #F59E0B IMPROVE LIGHTING / WAIT
constexpr uint32_t kCoral888 = 0xF55858;   // #F55858 DESK DISTURBANCE / ERR (5.25:1 on tint, 5.60:1 on card)
constexpr uint32_t kSky888 = 0x38BDF8;     // #38BDF8 SENSOR WAIT
constexpr uint32_t kOrange888 = 0xFF9F0A;  // #FF9F0A OCCLUDED
constexpr uint32_t kBlue888 = 0x60A5FA;    // #60A5FA CALIBRATING
constexpr uint32_t kSlate888 = 0x94A3B8;   // #94A3B8 UNTRAINED (neutral)

// --- Muted tints (emblem discs, pills, accent badges) -----------------------
constexpr uint32_t kTintEmerald888 = 0x102B1C;
constexpr uint32_t kTintAmber888 = 0x35270D;
constexpr uint32_t kTintCoral888 = 0x311719;
constexpr uint32_t kTintSky888 = 0x102A38;
constexpr uint32_t kTintOrange888 = 0x35220F;
constexpr uint32_t kTintBlue888 = 0x172943;
constexpr uint32_t kTintSlate888 = 0x202329;

// RGB565 values used by the renderer.
constexpr uint16_t kBg = uiRgb565(kBg888);
constexpr uint16_t kCard = uiRgb565(kCard888);
constexpr uint16_t kTile = uiRgb565(kTile888);
constexpr uint16_t kBorder = uiRgb565(kBorder888);
constexpr uint16_t kTrack = uiRgb565(kTrack888);
constexpr uint16_t kRingTrack = uiRgb565(kRingTrack888);
constexpr uint16_t kText = uiRgb565(kText888);
constexpr uint16_t kTextDim = uiRgb565(kTextDim888);
constexpr uint16_t kMuted = uiRgb565(kMuted888);
constexpr uint16_t kDim = uiRgb565(kDim888);

constexpr uint16_t kEmerald = uiRgb565(kEmerald888);
constexpr uint16_t kAmber = uiRgb565(kAmber888);
constexpr uint16_t kCoral = uiRgb565(kCoral888);
constexpr uint16_t kSky = uiRgb565(kSky888);
constexpr uint16_t kOrange = uiRgb565(kOrange888);
constexpr uint16_t kBlue = uiRgb565(kBlue888);
constexpr uint16_t kSlate = uiRgb565(kSlate888);

constexpr uint16_t kTintEmerald = uiRgb565(kTintEmerald888);
constexpr uint16_t kTintAmber = uiRgb565(kTintAmber888);
constexpr uint16_t kTintCoral = uiRgb565(kTintCoral888);
constexpr uint16_t kTintSky = uiRgb565(kTintSky888);
constexpr uint16_t kTintOrange = uiRgb565(kTintOrange888);
constexpr uint16_t kTintBlue = uiRgb565(kTintBlue888);
constexpr uint16_t kTintSlate = uiRgb565(kTintSlate888);

}  // namespace ui_theme

// --- Geometry ---------------------------------------------------------------
struct UiRect {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
};

struct UiLayout {
    int16_t width;
    int16_t height;

    // Header
    int16_t header_h;
    UiRect logo;
    int16_t wordmark_x;
    int16_t wordmark_baseline;
    UiRect live_pill;
    UiRect mute_pill;
    int16_t pill_text_baseline;

    // Main screen hero card
    UiRect hero;
    UiRect hero_stripe;
    int16_t emblem_cx;
    int16_t emblem_cy;
    int16_t emblem_r;
    int16_t emblem_icon;
    int16_t hero_text_x;
    int16_t hero_title_baseline;
    int16_t hero_sub_baseline;
    UiRect hero_divider;
    int16_t progress_label_x;
    int16_t progress_baseline;
    int16_t progress_value_right;
    int16_t seg_x;
    int16_t seg_y;
    int16_t seg_w;
    int16_t seg_h;
    int16_t seg_gap;

    // Main screen metric tiles: 0 LIGHT, 1 MOTION, 2 TEMP/RH, 3 PROX
    UiRect tiles[4];

    // Diagnostics screen cards: 0 AP3216C, 1 ICM20608, 2 AHT21,
    // 3 AI, 4 UART1, 5 RTOS. Plus the UI state row.
    UiRect diag_cards[6];
    UiRect ui_row;
    int16_t diag_pill_w;
    int16_t diag_pill_h;
    int16_t diag_pill_dy;

    // Footer hints
    int16_t footer_baseline;
};

// Shared tile geometry constants (used by renderer and layout).
constexpr int16_t kTilePad = 6;
constexpr int16_t kTileLabelBaselineDy = 14;
constexpr int16_t kTileValueBaselineDy = 28;
constexpr int16_t kTileBarY = 33;
constexpr int16_t kTileBarH = 3;

// Shared diagnostics card text metrics (kFontMono 9 px: 8 above / 2 below).
constexpr int16_t kDiagCardH = 51;
constexpr int16_t kDiagCardGap = 3;
constexpr int16_t kDiagNameBaselineDy = 15;
constexpr int16_t kDiagLine1Dy = 25;
constexpr int16_t kDiagLineStep = 11;
constexpr int16_t kDiagLineCount = 3;
constexpr int16_t kDiagPillW = 32;
constexpr int16_t kDiagPillH = 13;
constexpr int16_t kDiagPillDy = 4;
constexpr int16_t kDiagPillBaselineDy = 14;
constexpr int16_t kUiRowH = 20;
constexpr int16_t kUiRowBaselineDy = 14;

constexpr int16_t uiClampI16(int16_t v, int16_t lo, int16_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

constexpr UiLayout uiComputeLayout(int16_t w, int16_t h)
{
    UiLayout L = {};
    L.width = w;
    L.height = h;

    // Header row: 0..27
    L.header_h = 28;
    L.logo = {8, 6, 16, 16};
    L.wordmark_x = 29;
    L.wordmark_baseline = 19;
    L.pill_text_baseline = 17;
    L.mute_pill = {(int16_t)(w - 8 - 48), 5, 48, 18};
    L.live_pill = {114, 5, 38, 18};

    // Vertical slack for taller-than-240 panels is shared by hero and tiles.
    int16_t extra = (int16_t)(h - 240);
    if (extra < 0) {
        extra = 0;
    }
    int16_t hero_extra = (int16_t)(extra / 3);
    int16_t tile_extra = (int16_t)(extra - hero_extra);

    // Compact hero card; the progress row remains on the black canvas below.
    int16_t hx = 8;
    int16_t hy = 32;
    int16_t hw = (int16_t)(w - 16);
    int16_t hh = (int16_t)(78 + hero_extra);
    L.hero = {hx, hy, hw, hh};
    L.hero_stripe = {0, 0, 0, 0};
    L.emblem_cx = (int16_t)(hx + 30);
    L.emblem_cy = (int16_t)(hy + hh / 2);
    L.emblem_r = uiClampI16((int16_t)(w / 11), 22, 25);
    L.emblem_icon = 20;
    L.hero_text_x = (int16_t)(hx + 62);
    L.hero_title_baseline = (int16_t)(hy + hh / 2 - 7);
    L.hero_sub_baseline = (int16_t)(hy + hh / 2 + 13);
    L.hero_divider = {0, 0, 0, 0};
    L.progress_baseline = (int16_t)(hy + hh + 18);
    L.progress_label_x = 8;
    L.progress_value_right = (int16_t)(w - 8);
    L.seg_w = uiClampI16((int16_t)(7 + (w - 240) / 40), 7, 9);
    L.seg_h = L.seg_w;
    L.seg_gap = L.seg_w;
    L.seg_x = (int16_t)((w - (5 * L.seg_w + 4 * L.seg_gap)) / 2);
    L.seg_y = (int16_t)(L.progress_baseline - L.seg_h + 1);

    // 2x2 metric tiles
    int16_t gap = 5;
    int16_t tile_w = (int16_t)((w - 16 - gap) / 2);
    int16_t tile_h = (int16_t)(38 + tile_extra / 2);
    int16_t y1 = (int16_t)(L.progress_baseline + 13);
    int16_t y2 = (int16_t)(y1 + tile_h + gap);
    int16_t x1 = 8;
    int16_t x2 = (int16_t)(x1 + tile_w + gap);
    L.tiles[0] = {x1, y1, tile_w, tile_h};
    L.tiles[1] = {x2, y1, tile_w, tile_h};
    L.tiles[2] = {x1, y2, tile_w, tile_h};
    L.tiles[3] = {x2, y2, tile_w, tile_h};

    // Diagnostics: 2x3 cards + UI state row
    int16_t card_w = tile_w;
    int16_t card_h = kDiagCardH;
    int16_t cgap = kDiagCardGap;
    int16_t cy0 = 32;
    int16_t cy1 = (int16_t)(cy0 + card_h + cgap);
    int16_t cy2 = (int16_t)(cy1 + card_h + cgap);
    L.diag_cards[0] = {x1, cy0, card_w, card_h};
    L.diag_cards[1] = {x2, cy0, card_w, card_h};
    L.diag_cards[2] = {x1, cy1, card_w, card_h};
    L.diag_cards[3] = {x2, cy1, card_w, card_h};
    L.diag_cards[4] = {x1, cy2, card_w, card_h};
    L.diag_cards[5] = {x2, cy2, card_w, card_h};
    L.ui_row = {x1, (int16_t)(cy2 + card_h + 5), (int16_t)(w - 16), kUiRowH};
    L.diag_pill_w = kDiagPillW;
    L.diag_pill_h = kDiagPillH;
    L.diag_pill_dy = kDiagPillDy;

    // Footer hints
    L.footer_baseline = (int16_t)(h - 9);
    return L;
}

static constexpr UiLayout kLayout = uiComputeLayout(UI_LCD_WIDTH, UI_LCD_HEIGHT);
