// StudySense text rendering over the 1-bpp Flash fonts (src/ui_fonts.cpp).
#include "ui_fonts.h"
#include "lcd_driver.h"

namespace {

const UiGlyph &glyphFor(const UiFont &font, char ch)
{
    uint8_t code = (uint8_t)ch;
    if (code < 0x20u || code > 0x7Eu) {
        code = (uint8_t)'?';  // fallback for non-ASCII bytes (e.g. UTF-8 degree sign)
    }
    return font.glyphs[(uint8_t)(code - font.first_char)];
}

}  // namespace

uint16_t uiTextWidthN(const UiFont &font, const char *text, uint8_t count)
{
    if (text == nullptr) {
        return 0;
    }
    uint16_t w = 0;
    for (uint8_t i = 0; i < count && text[i] != '\0'; ++i) {
        w = (uint16_t)(w + glyphFor(font, text[i]).advance);
    }
    return w;
}

uint16_t uiTextWidth(const UiFont &font, const char *text)
{
    if (text == nullptr) {
        return 0;
    }
    uint16_t w = 0;
    while (*text != '\0') {
        w = (uint16_t)(w + glyphFor(font, *text++).advance);
    }
    return w;
}

void uiDrawText(const UiFont &font, int16_t x, int16_t baseline_y,
                const char *text, uint16_t fg, uint16_t bg)
{
    if (text == nullptr) {
        return;
    }
    int16_t pen = x;
    while (*text != '\0') {
        const UiGlyph &g = glyphFor(font, *text++);
        if (g.width != 0 && g.height != 0) {
            lcdBlitMono((int16_t)(pen + g.x_off), (int16_t)(baseline_y + g.y_off),
                        (int16_t)g.width, (int16_t)g.height,
                        font.bitmap + g.offset, fg, bg);
        }
        pen = (int16_t)(pen + g.advance);
    }
}

void uiDrawTextRight(const UiFont &font, int16_t x_right, int16_t baseline_y,
                     const char *text, uint16_t fg, uint16_t bg)
{
    uint16_t w = uiTextWidth(font, text);
    uiDrawText(font, (int16_t)(x_right - (int16_t)w), baseline_y, text, fg, bg);
}

void uiDrawTextCentered(const UiFont &font, int16_t cx, int16_t baseline_y,
                        const char *text, uint16_t fg, uint16_t bg)
{
    uint16_t w = uiTextWidth(font, text);
    uiDrawText(font, (int16_t)(cx - (int16_t)(w / 2)), baseline_y, text, fg, bg);
}
