#pragma once
// ============================================================================
// StudySense LCD driver abstraction.
//
// The top half of this file is the *pixel backend* (init, backlight, solid
// rect fill, opaque 1-bpp bitmap blit, flush). In Phase 1 (UI_PINS_VERIFIED=0)
// the backend compiles to clean no-op stubs: no GPIO, SPI or timer is touched.
// A Phase 2 panel driver only has to implement those five functions.
//
// The bottom half is hardware-independent vector drawing (rounded cards,
// circles, lines, triangles, vector state icons). It is integer-only: no
// floats, no libm, no dynamic memory, no full-screen framebuffer.
// ============================================================================
#include <stdint.h>
#include "ui_theme.h"

enum UiIcon : uint8_t {
    UiIconCheckCircle = 0,  // STUDY READY
    UiIconSun,              // IMPROVE LIGHTING
    UiIconPulse,            // DESK DISTURBANCE (vibration waveform)
    UiIconCaution,          // SENSOR WAIT
    UiIconEyeSlash,         // OCCLUDED
    UiIconLock,             // UNTRAINED
    UiIconTarget,           // CALIBRATING
    UiIconSpeaker,          // audio ON
    UiIconSpeakerMute       // MUTE
};

// --- Pixel backend (no-ops when UI_PINS_VERIFIED == 0) ----------------------
void lcdInit();
void lcdSetBacklight(bool on);
void lcdFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
// Opaque 1-bpp blit: MSB-first rows, stride = (w + 7) / 8; '1' bits -> fg,
// '0' bits -> bg.
void lcdBlitMono(int16_t x, int16_t y, int16_t w, int16_t h,
                 const uint8_t *bitmap, uint16_t fg, uint16_t bg);
void lcdFlush();

// --- Hardware-independent drawing primitives --------------------------------
void lcdFillScreen(uint16_t color);
void lcdDrawPixel(int16_t x, int16_t y, uint16_t color);
void lcdFillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h,
                      int16_t r, uint16_t color);
// Rounded rect with 1-px border colour and opaque inner fill colour.
void lcdDrawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h,
                      int16_t r, uint16_t border, uint16_t fill);
void lcdDrawCard(const UiRect &rect, int16_t radius, uint16_t fill, uint16_t border);
void lcdDrawCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color);
void lcdDrawCircleOutline(int16_t cx, int16_t cy, int16_t r, int16_t thickness,
                          uint16_t color);
void lcdDrawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                 int16_t thickness, uint16_t color);
void lcdFillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                     int16_t x2, int16_t y2, uint16_t color);
// Vector icon centred on (cx, cy) inside a size x size box. `bg` is used for
// cut-outs (eye-slash, lock keyhole, ...) and must match the local background.
void lcdDrawIcon(UiIcon icon, int16_t cx, int16_t cy, int16_t size,
                 uint16_t fg, uint16_t bg);
