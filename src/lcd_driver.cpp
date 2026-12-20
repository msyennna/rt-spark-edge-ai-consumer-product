// StudySense LCD driver: Phase 1 no-op backend + integer vector primitives.
#include "lcd_driver.h"
#include "board_ui_pins.h"

// ============================================================================
// Pixel backend
// ============================================================================
#if !UI_LCD_PRESENT
// Phase 1: no panel pins are verified. Every backend entry point is a clean
// no-op so the rest of the UI can run and be compiled/tested safely.
void lcdInit() {}
void lcdSetBacklight(bool on) { (void)on; }
void lcdFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
{
    (void)x; (void)y; (void)w; (void)h; (void)color;
}
void lcdBlitMono(int16_t x, int16_t y, int16_t w, int16_t h,
                 const uint8_t *bitmap, uint16_t fg, uint16_t bg)
{
    (void)x; (void)y; (void)w; (void)h; (void)bitmap; (void)fg; (void)bg;
}
void lcdFlush() {}
#else
#error "Phase 2: implement the verified LCD panel backend here (SPI/FSMC setup, window writes, DMA/blocking flush using SystemCoreClock-derived timing)"
#endif

// ============================================================================
// Integer helpers
// ============================================================================
namespace {

// Exact integer square root (floor). Avoids libm and floating point.
uint32_t isqrt32(uint32_t n)
{
    uint32_t res = 0;
    uint32_t bit = 1u << 30;
    while (bit > n) {
        bit >>= 2;
    }
    while (bit != 0) {
        if (n >= res + bit) {
            n -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

inline int16_t iabs16(int16_t v) { return v < 0 ? (int16_t)(-v) : v; }

// Map a 32-unit icon grid coordinate to pixels, rounding half away from zero.
struct IconMap {
    int16_t cx;
    int16_t cy;
    int16_t size;

    int16_t x(int16_t u) const
    {
        int16_t num = (int16_t)((u - 16) * size);
        int16_t d = num >= 0 ? (int16_t)((num + 16) / 32) : (int16_t)(-((-num + 16) / 32));
        return (int16_t)(cx + d);
    }
    int16_t y(int16_t v) const
    {
        int16_t num = (int16_t)((v - 16) * size);
        int16_t d = num >= 0 ? (int16_t)((num + 16) / 32) : (int16_t)(-((-num + 16) / 32));
        return (int16_t)(cy + d);
    }
    // Scale a radius/thickness expressed in 32-grid units to pixels (>= 1).
    int16_t s(int16_t v) const
    {
        int16_t r = (int16_t)((v * size + 16) / 32);
        return r < 1 ? 1 : r;
    }
};

void mapLine(const IconMap &m, int16_t u0, int16_t v0, int16_t u1, int16_t v1,
             int16_t gridThickness, uint16_t color)
{
    lcdDrawLine(m.x(u0), m.y(v0), m.x(u1), m.y(v1), m.s(gridThickness), color);
}

// Speaker body + cone; dx shifts the whole shape horizontally in pixels.
void drawSpeakerShape(const IconMap &m, int16_t dx, uint16_t color)
{
    int16_t bx0 = (int16_t)(m.x(4) + dx);
    int16_t bx1 = (int16_t)(m.x(12) + dx);
    int16_t by0 = m.y(12);
    int16_t by1 = m.y(20);
    lcdFillRect(bx0, by0, (int16_t)(bx1 - bx0), (int16_t)(by1 - by0), color);
    int16_t coneX = (int16_t)(m.x(12) + dx);
    int16_t tipX = (int16_t)(m.x(22) + dx);
    int16_t midY = m.y(16);
    lcdFillTriangle(coneX, by0, tipX, m.y(4), coneX, by1, color);
    lcdFillTriangle(tipX, m.y(4), tipX, m.y(28), coneX, by1, color);
    (void)midY;
}

}  // namespace

// ============================================================================
// Hardware-independent primitives
// ============================================================================
void lcdFillScreen(uint16_t color)
{
    lcdFillRect(0, 0, UI_LCD_WIDTH, UI_LCD_HEIGHT, color);
}

void lcdDrawPixel(int16_t x, int16_t y, uint16_t color)
{
    lcdFillRect(x, y, 1, 1, color);
}

void lcdFillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h,
                      int16_t r, uint16_t color)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    if (r <= 0) {
        lcdFillRect(x, y, w, h, color);
        return;
    }
    if (r > w / 2) {
        r = (int16_t)(w / 2);
    }
    if (r > h / 2) {
        r = (int16_t)(h / 2);
    }
    int32_t r2 = (int32_t)r * (int32_t)r;
    for (int16_t i = 0; i < h; ++i) {
        int16_t inset = 0;
        int32_t dy = 0;
        if (i < r) {
            dy = (int32_t)(r - 1 - i);
            inset = (int16_t)(r - (int16_t)isqrt32((uint32_t)(r2 - dy * dy)));
        } else if (i >= h - r) {
            dy = (int32_t)(i - (h - r));
            inset = (int16_t)(r - (int16_t)isqrt32((uint32_t)(r2 - dy * dy)));
        }
        lcdFillRect((int16_t)(x + inset), (int16_t)(y + i),
                    (int16_t)(w - 2 * inset), 1, color);
    }
}

void lcdDrawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h,
                      int16_t r, uint16_t border, uint16_t fill)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    lcdFillRoundRect(x, y, w, h, r, border);
    if (w > 2 && h > 2) {
        int16_t ir = r > 1 ? (int16_t)(r - 1) : 0;
        lcdFillRoundRect((int16_t)(x + 1), (int16_t)(y + 1),
                         (int16_t)(w - 2), (int16_t)(h - 2), ir, fill);
    }
}

void lcdDrawCard(const UiRect &rect, int16_t radius, uint16_t fill, uint16_t border)
{
    (void)border;
    lcdFillRoundRect(rect.x, rect.y, rect.w, rect.h, radius, fill);
}

void lcdDrawCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color)
{
    if (r < 0) {
        return;
    }
    if (r == 0) {
        lcdFillRect(cx, cy, 1, 1, color);
        return;
    }
    int32_t r2 = (int32_t)r * (int32_t)r;
    for (int16_t dy = (int16_t)(-r); dy <= r; ++dy) {
        int16_t half = (int16_t)isqrt32((uint32_t)(r2 - (int32_t)dy * dy));
        lcdFillRect((int16_t)(cx - half), (int16_t)(cy + dy),
                    (int16_t)(2 * half + 1), 1, color);
    }
}

void lcdDrawCircleOutline(int16_t cx, int16_t cy, int16_t r, int16_t thickness,
                          uint16_t color)
{
    if (r <= 0 || thickness <= 0) {
        return;
    }
    if (thickness > r) {
        thickness = r;
    }
    int32_t r2 = (int32_t)r * (int32_t)r;
    int16_t ir = (int16_t)(r - thickness);
    int32_t ir2 = (int32_t)ir * (int32_t)ir;
    for (int16_t dy = (int16_t)(-r); dy <= r; ++dy) {
        int16_t outer = (int16_t)isqrt32((uint32_t)(r2 - (int32_t)dy * dy));
        if (ir > 0 && dy >= (int16_t)(-ir) && dy <= ir) {
            int16_t inner = (int16_t)isqrt32((uint32_t)(ir2 - (int32_t)dy * dy));
            int16_t band = (int16_t)(outer - inner);
            if (band > 0) {
                lcdFillRect((int16_t)(cx - outer), (int16_t)(cy + dy), band, 1, color);
                lcdFillRect((int16_t)(cx + inner + 1), (int16_t)(cy + dy), band, 1, color);
            }
        } else {
            lcdFillRect((int16_t)(cx - outer), (int16_t)(cy + dy),
                        (int16_t)(2 * outer + 1), 1, color);
        }
    }
}

void lcdDrawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                 int16_t thickness, uint16_t color)
{
    if (thickness < 1) {
        thickness = 1;
    }
    int16_t dx = iabs16((int16_t)(x1 - x0));
    int16_t sx = x0 < x1 ? 1 : -1;
    int16_t dy = (int16_t)(-iabs16((int16_t)(y1 - y0)));
    int16_t sy = y0 < y1 ? 1 : -1;
    int16_t err = (int16_t)(dx + dy);
    int16_t off = (int16_t)(-(thickness / 2));
    for (;;) {
        lcdFillRect((int16_t)(x0 + off), (int16_t)(y0 + off), thickness, thickness, color);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        int16_t e2 = (int16_t)(2 * err);
        if (e2 >= dy) {
            err = (int16_t)(err + dy);
            x0 = (int16_t)(x0 + sx);
        }
        if (e2 <= dx) {
            err = (int16_t)(err + dx);
            y0 = (int16_t)(y0 + sy);
        }
    }
}

void lcdFillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                     int16_t x2, int16_t y2, uint16_t color)
{
    int32_t area = (int32_t)(x1 - x0) * (int32_t)(y2 - y0) -
                   (int32_t)(y1 - y0) * (int32_t)(x2 - x0);
    if (area == 0) {
        return;
    }
    int16_t minX = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    int16_t maxX = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    int16_t minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int16_t maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    for (int16_t y = minY; y <= maxY; ++y) {
        int16_t spanStart = 0;
        int16_t spanEnd = -1;
        for (int16_t x = minX; x <= maxX; ++x) {
            int32_t w0 = (int32_t)(x1 - x0) * (int32_t)(y - y0) -
                         (int32_t)(y1 - y0) * (int32_t)(x - x0);
            int32_t w1 = (int32_t)(x2 - x1) * (int32_t)(y - y1) -
                         (int32_t)(y2 - y1) * (int32_t)(x - x1);
            int32_t w2 = (int32_t)(x0 - x2) * (int32_t)(y - y2) -
                         (int32_t)(y0 - y2) * (int32_t)(x - x2);
            bool inside = area > 0 ? (w0 >= 0 && w1 >= 0 && w2 >= 0)
                                   : (w0 <= 0 && w1 <= 0 && w2 <= 0);
            if (inside) {
                if (spanEnd < spanStart) {
                    spanStart = x;
                }
                spanEnd = x;
            }
        }
        if (spanEnd >= spanStart) {
            lcdFillRect(spanStart, y, (int16_t)(spanEnd - spanStart + 1), 1, color);
        }
    }
}

// ============================================================================
// Vector icons (32-unit design grid, integer-only)
// ============================================================================
void lcdDrawIcon(UiIcon icon, int16_t cx, int16_t cy, int16_t size,
                 uint16_t fg, uint16_t bg)
{
    IconMap m = {cx, cy, size};
    switch (icon) {
    case UiIconCheckCircle: {
        lcdDrawCircleOutline(cx, cy, m.s(13), m.s(3), fg);
        mapLine(m, 10, 16, 14, 21, 3, fg);
        mapLine(m, 14, 21, 22, 12, 3, fg);
        break;
    }
    case UiIconSun: {
        lcdDrawCircle(cx, cy, m.s(5), fg);
        // 8 rays at 45-degree steps using a 1024-scaled unit circle.
        static const int16_t kDir[8][2] = {
            {1024, 0}, {724, 724}, {0, 1024}, {-724, 724},
            {-1024, 0}, {-724, -724}, {0, -1024}, {724, -724}
        };
        int16_t rIn = m.s(9);
        int16_t rOut = m.s(13);
        for (uint8_t i = 0; i < 8; ++i) {
            int16_t x0 = (int16_t)(cx + (kDir[i][0] * rIn) / 1024);
            int16_t y0 = (int16_t)(cy + (kDir[i][1] * rIn) / 1024);
            int16_t x1 = (int16_t)(cx + (kDir[i][0] * rOut) / 1024);
            int16_t y1 = (int16_t)(cy + (kDir[i][1] * rOut) / 1024);
            lcdDrawLine(x0, y0, x1, y1, m.s(3), fg);
        }
        break;
    }
    case UiIconPulse: {
        static const int8_t kPts[8][2] = {
            {4, 17}, {10, 17}, {13, 10}, {16, 23},
            {19, 8}, {22, 19}, {25, 15}, {27, 17}
        };
        for (uint8_t i = 0; i + 1 < 8; ++i) {
            mapLine(m, kPts[i][0], kPts[i][1], kPts[i + 1][0], kPts[i + 1][1], 3, fg);
        }
        break;
    }
    case UiIconCaution: {
        mapLine(m, 16, 5, 28, 27, 3, fg);
        mapLine(m, 28, 27, 4, 27, 3, fg);
        mapLine(m, 4, 27, 16, 5, 3, fg);
        // Short bar + dot: keeps the dot 1 px clear of the bar above and the
        // base stroke below at 21 px.
        mapLine(m, 16, 12, 16, 16, 3, fg);
        lcdDrawCircle(m.x(16), m.y(21), m.s(2), fg);
        break;
    }
    case UiIconEyeSlash: {
        int16_t x0 = m.x(4);
        int16_t x1 = m.x(28);
        int16_t y0 = m.y(9);
        int16_t y1 = m.y(23);
        int16_t w = (int16_t)(x1 - x0);
        int16_t h = (int16_t)(y1 - y0);
        int16_t rad = (int16_t)(h / 2);
        lcdFillRoundRect(x0, y0, w, h, rad, fg);
        int16_t ins = m.s(3);
        lcdFillRoundRect((int16_t)(x0 + ins), (int16_t)(y0 + ins),
                         (int16_t)(w - 2 * ins), (int16_t)(h - 2 * ins),
                         (int16_t)(rad - ins > 1 ? rad - ins : 1), bg);
        lcdDrawCircle(cx, cy, m.s(3), fg);
        mapLine(m, 6, 6, 26, 26, 6, bg);
        mapLine(m, 6, 6, 26, 26, 3, fg);
        break;
    }
    case UiIconLock: {
        lcdDrawCircleOutline(m.x(16), m.y(13), m.s(6), m.s(3), fg);
        int16_t bx0 = m.x(9);
        int16_t bx1 = m.x(23);
        int16_t by0 = m.y(15);
        int16_t by1 = m.y(27);
        // +1 includes the right edge column: 11-px body centred on the icon axis.
        lcdFillRoundRect(bx0, by0, (int16_t)(bx1 - bx0 + 1), (int16_t)(by1 - by0), m.s(3), fg);
        // Keyhole circle and 1-px stem share the same axis (x = m.x(16)).
        lcdDrawCircle(m.x(16), m.y(20), m.s(2), bg);
        lcdFillRect(m.x(16), m.y(21), 1, 3, bg);
        break;
    }
    case UiIconTarget: {
        lcdDrawCircleOutline(cx, cy, m.s(10), m.s(3), fg);
        lcdDrawCircle(cx, cy, m.s(3), fg);
        int16_t t = m.s(2);
        mapLine(m, 16, 1, 16, 4, 2, fg);
        mapLine(m, 16, 28, 16, 31, 2, fg);
        mapLine(m, 1, 16, 4, 16, 2, fg);
        mapLine(m, 28, 16, 31, 16, 2, fg);
        (void)t;
        break;
    }
    case UiIconSpeaker: {
        drawSpeakerShape(m, 0, fg);
        break;
    }
    case UiIconSpeakerMute: {
        drawSpeakerShape(m, -1, fg);
        mapLine(m, 22, 11, 30, 21, 3, fg);
        mapLine(m, 30, 11, 22, 21, 3, fg);
        break;
    }
    default:
        break;
    }
}
