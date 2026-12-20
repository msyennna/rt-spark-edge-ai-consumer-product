// ============================================================================
// StudySense local UI task (Phase 1).
//
// Hardware-independent: all pin access is isolated in the hal* helpers below,
// which are clean no-op stubs while UI_PINS_VERIFIED == 0. Shared firmware
// globals are read via one short taskENTER_CRITICAL() snapshot copy per frame
// (no LCD, GPIO waits or I2C inside the critical section).
//
// Rendering is dirty-region based: changed header pills, the hero card or
// just its progress row, and individual metric/diagnostic cards are redrawn
// opaquely. Fonts and icons are const data in Flash. Persistent UI state,
// the snapshot copy and the AHT21 cache live in static .bss; the 512-word
// task stack holds only short-lived locals (no heap allocation, no stdio).
// ============================================================================
#include "local_ui.h"

#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#include "board_ui_pins.h"
#include "ui_theme.h"
#include "ui_fonts.h"
#include "lcd_driver.h"
#include "sensor_probe.h"
#include "aht21_probe.h"
#include "motion_probe.h"
#include "studysense_logger.h"
#include "studysense_inference.h"

using namespace ui_theme;

// Stack high-water mark (words), refreshed by DiagnosticsTask (src/main.cpp).
volatile uint32_t g_ui_stack_free_words = 0;

// Diagnostics globals owned by src/main.cpp (no shared header for them).
extern volatile uint32_t g_boot_error;
extern volatile uint32_t g_free_heap_bytes;
extern volatile uint32_t g_min_ever_free_heap_bytes;
extern volatile uint32_t g_led_stack_free_words;
extern volatile uint32_t g_diag_count;

namespace {

// ============================================================================
// Low-level hardware helpers
// ----------------------------------------------------------------------------
// Phase 1 (UI_PINS_VERIFIED == 0): every helper is a clean no-op stub. No
// pin is claimed, configured or driven.
//
// Phase 2 (only after the schematic-verified Spark-1 HW1.1 pin table in
// include/board_ui_pins.h is filled in): implement these helpers together
// with the LCD pixel backend in src/lcd_driver.cpp. Until then the #error
// below deliberately stops any build with UI_PINS_VERIFIED == 1.
// ============================================================================
#if UI_PINS_VERIFIED
#error "Phase 2: implement verified button/buzzer/LED helpers and panel backend after schematic pins are supplied"
#endif

void halUiInit() {}
#if UI_BUTTON_COUNT >= 1
bool halButtonRawA() { return false; }
#endif
#if UI_BUTTON_COUNT >= 2
bool halButtonRawB() { return false; }
#endif
void halBuzzerWrite(bool on) { (void)on; }
void halLedWrite(bool on) { (void)on; }

// ============================================================================
// Small bounded string builder (no stdio, no heap, integer-only formatting)
// ============================================================================
struct Str {
    char *buf;
    uint8_t cap;
    uint8_t len;
};

void strInit(Str &s, char *buf, uint8_t cap)
{
    s.buf = buf;
    s.cap = cap;
    s.len = 0;
    if (cap > 0) {
        buf[0] = '\0';
    }
}

void strPut(Str &s, char c)
{
    if ((uint8_t)(s.len + 1u) < s.cap) {
        s.buf[s.len++] = c;
        s.buf[s.len] = '\0';
    }
}

void strAppend(Str &s, const char *t)
{
    while (*t != '\0') {
        strPut(s, *t++);
    }
}

void strAppendU32(Str &s, uint32_t v)
{
    char tmp[10];
    uint8_t n = 0;
    if (v == 0u) {
        strPut(s, '0');
        return;
    }
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (char)(v % 10u));
        v /= 10u;
    }
    while (n > 0u) {
        strPut(s, tmp[--n]);
    }
}

void strAppendHex2(Str &s, uint32_t v)
{
    static const char kHex[] = "0123456789ABCDEF";
    strPut(s, kHex[(v >> 4) & 0x0Fu]);
    strPut(s, kHex[v & 0x0Fu]);
}

// Fixed one-decimal unsigned value (centi-units -> "25.3").
void strAppendFixed1(Str &s, uint32_t centi)
{
    strAppendU32(s, centi / 100u);
    strPut(s, '.');
    strPut(s, (char)('0' + (char)((centi / 10u) % 10u)));
}

// Signed centi-degree Celsius -> "-5.3C" / "25.3C" (never "-0.0C").
void strAppendTempC(Str &s, int32_t centi)
{
    bool neg = centi < 0;
    uint32_t a = neg ? (uint32_t)(-(int64_t)centi) : (uint32_t)centi;
    // Suppress the sign when the truncated whole and tenths digits are both 0.
    if (neg && a >= 10u) {
        strPut(s, '-');
    }
    strAppendFixed1(s, a);
    strPut(s, 'C');
}

bool strEqual(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

void strCopy(char *dst, uint8_t cap, const char *src)
{
    if (cap == 0) {
        return;
    }
    uint8_t i = 0;
    while (src[i] != '\0' && (uint8_t)(i + 1u) < cap) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

// ============================================================================
// Shared-global snapshot (single short critical section, no hardware access)
// ============================================================================
struct UiSnapshot {
    uint32_t ai_trained, ai_status, ai_prediction, ai_samples, ai_windows, ai_cycles;

    uint32_t probe_count;
    uint32_t ap_detected, ap_configured, ap_sample_count;
    uint32_t ap_als_raw, ap_ps_raw, ap_near, ap_ps_valid;
    uint32_t ap_settings_valid, ap_thr_low, ap_thr_high, ap_thr_write_ok, ap_thr_match;

    uint32_t icm_detected, icm_whoami, icm_id_valid, imu_configured, imu_sample_count;
    uint32_t motion_valid, motion_samples, motion_mean, motion_peak, motion_max_gap;

    uint32_t aht_probe_count, aht_present, aht_calibrated;
    uint32_t aht_sample_valid, aht_sample_count, aht_crc_ok, aht_error_code, aht_hum;
    int32_t aht_temp;

    uint32_t uart_init, log_count, uart_errors;

    uint32_t boot_error, free_heap, min_heap, led_hwm, ui_hwm, diag_count;
};

void takeSnapshot(UiSnapshot &s)
{
    taskENTER_CRITICAL();
    s.ai_trained = g_ai_model_trained;
    s.ai_status = g_ai_status;
    s.ai_prediction = g_ai_prediction;
    s.ai_samples = g_ai_samples_collected;
    s.ai_windows = g_ai_window_count;
    s.ai_cycles = g_ai_inference_cycles;

    s.probe_count = g_sensor_probe_count;
    s.ap_detected = g_ap3216c_detected;
    s.ap_configured = g_ap3216c_configured;
    s.ap_sample_count = g_ap3216c_sample_count;
    s.ap_als_raw = g_ap3216c_als_raw;
    s.ap_ps_raw = g_ap3216c_ps_raw;
    s.ap_near = g_ap3216c_object_near;
    s.ap_ps_valid = g_ap3216c_ps_valid;
    s.ap_settings_valid = g_ap3216c_ps_settings_valid;
    s.ap_thr_low = g_ap3216c_ps_low_threshold;
    s.ap_thr_high = g_ap3216c_ps_high_threshold;
    s.ap_thr_write_ok = g_ap3216c_ps_threshold_write_ok;
    s.ap_thr_match = g_ap3216c_ps_thresholds_match;

    s.icm_detected = g_icm20608_detected;
    s.icm_whoami = g_icm20608_whoami;
    s.icm_id_valid = g_icm20608_id_valid;
    s.imu_configured = g_imu_configured;
    s.imu_sample_count = g_imu_sample_count;
    s.motion_valid = g_motion_valid;
    s.motion_samples = g_motion_samples;
    s.motion_mean = g_motion_mean_delta;
    s.motion_peak = g_motion_peak_delta;
    s.motion_max_gap = g_motion_max_gap_ms;

    s.aht_probe_count = g_aht_probe_count;
    s.aht_present = g_aht_present;
    s.aht_calibrated = g_aht_calibrated;
    s.aht_sample_valid = g_aht_sample_valid;
    s.aht_sample_count = g_aht_sample_count;
    s.aht_crc_ok = g_aht_crc_ok;
    s.aht_error_code = g_aht_error_code;
    s.aht_hum = g_aht_humidity_centi_pct;
    s.aht_temp = g_aht_temperature_centi_c;

    s.uart_init = g_studysense_uart_initialized;
    s.log_count = g_studysense_log_count;
    s.uart_errors = g_studysense_uart_errors;

    s.boot_error = g_boot_error;
    s.free_heap = g_free_heap_bytes;
    s.min_heap = g_min_ever_free_heap_bytes;
    s.led_hwm = g_led_stack_free_words;
    s.ui_hwm = g_ui_stack_free_words;
    s.diag_count = g_diag_count;
    taskEXIT_CRITICAL();
}

// ============================================================================
// AHT21 cache: keep the last validated reading across the ~100 ms glitch that
// precedes every 2 s measurement. Only advance on a valid + CRC-ok sample.
// ============================================================================
struct AhtCache {
    uint32_t last_count;
    bool valid;
    int32_t temp_centi;
    uint32_t hum_centi;
};

void updateAhtCache(AhtCache &c, const UiSnapshot &s)
{
    if (s.aht_sample_count != c.last_count) {
        c.last_count = s.aht_sample_count;
        if (s.aht_sample_valid != 0u && s.aht_crc_ok != 0u) {
            c.valid = true;
            c.temp_centi = s.aht_temp;
            c.hum_centi = s.aht_hum;
        }
    }
}

// ============================================================================
// UI model types
// ============================================================================
enum UiScreen : uint8_t { UI_SCREEN_SPLASH = 0, UI_SCREEN_MAIN, UI_SCREEN_DIAG };
enum UiLivePill : uint8_t { UI_LIVE_INIT = 0, UI_LIVE_OK, UI_LIVE_ERR };
enum UiPill : uint8_t { UI_PILL_OK = 0, UI_PILL_WAIT, UI_PILL_ERR };
enum UiEvent : uint8_t {
    UI_EVT_NONE = 0,
    UI_EVT_A_SHORT,
    UI_EVT_B_SHORT,
    UI_EVT_SINGLE_SHORT,
    UI_EVT_SINGLE_LONG
};

struct UiTileModel {
    char value[20];
    char tag[14];
    bool err_badge;
    uint8_t gauge;        // 0..100
    uint16_t gauge_color;
    uint16_t value_color;
};

struct DiagCardModel {
    UiPill pill;
    char line[3][20];
};

struct MainCache {
    UiLivePill live;
    bool muted;
    UiAiKind kind;
    uint8_t progress;
    uint8_t pulse_seg;   // 0..4 upcoming segment, 0xFF = none
    bool pulse_on;
    UiTileModel tiles[4];
};

struct DiagCache {
    DiagCardModel cards[6];
    char ui_row[42];
};

struct ButtonState {
    bool stable_down;
    bool last_raw;
    uint8_t same_count;
    uint32_t down_ms;
    bool long_fired;
};

struct BuzzerState {
    bool active;
    bool is_double;
    uint8_t step;
    uint32_t phase_end_ms;
    bool out_on;
    bool out_valid;
};

struct UiState {
    UiScreen screen;
    bool muted;
    uint32_t splash_start_ms;
    uint8_t splash_phase;
    bool need_full;

    MainCache main_cache;
    DiagCache diag_cache;
    bool diag_valid;
    bool diag_force;
    uint32_t diag_next_refresh_ms;

    bool pills_valid;
    UiLivePill pills_live;
    bool pills_muted;

    ButtonState btn_a;
    ButtonState btn_b;
    UiEvent last_event;

    bool ai_prev_valid;
    UiAiKind ai_prev_kind;
    uint32_t last_chime_ms;
    bool last_chime_valid;
    BuzzerState buzzer;

    bool led_valid;
    bool led_on;
};

// Persistent UI state lives in static .bss rather than on LocalUITask's
// 512-word (2,048 B) stack. The MCU has >110 KB of SRAM free while the
// FreeRTOS heap only has ~1.9 KB left, so moving ~850 B of long-lived state
// here leaves nearly the whole task stack for rendering call frames and
// future Phase 2 HAL/SPI calls. Zero-initialised by the C runtime at boot.
UiState g_ui_state;
UiSnapshot g_ui_snapshot;
AhtCache g_ui_aht;

uint32_t taskNowMs()
{
    return (uint32_t)(xTaskGetTickCount() * (TickType_t)portTICK_PERIOD_MS);
}

// ============================================================================
// Pure helpers: AI view, styles, health pills
// ============================================================================
struct AiStyle {
    uint16_t accent;
    uint16_t tint;
    UiIcon icon;
    const char *title;
    const char *subtitle;
};

AiStyle aiStyle(UiAiKind kind)
{
    switch (kind) {
    case UI_AI_STUDY_READY:
        return {kEmerald, kTintEmerald, UiIconCheckCircle, "STUDY READY", "Good light, desk still"};
    case UI_AI_IMPROVE_LIGHTING:
        return {kAmber, kTintAmber, UiIconSun, "IMPROVE LIGHTING", "Turn on desk lamp"};
    case UI_AI_DESK_DISTURBANCE:
        return {kCoral, kTintCoral, UiIconPulse, "DESK DISTURBANCE", "Reduce table vibration"};
    case UI_AI_SENSOR_WAIT:
        return {kSky, kTintSky, UiIconCaution, "SENSOR WAIT", "Waiting for valid sensors"};
    case UI_AI_OCCLUDED:
        return {kOrange, kTintOrange, UiIconEyeSlash, "OCCLUDED", "Clear proximity sensor"};
    case UI_AI_UNTRAINED:
        return {kSlate, kTintSlate, UiIconLock, "UNTRAINED", "No trained model loaded"};
    case UI_AI_CALIBRATING:
    default:
        return {kBlue, kTintBlue, UiIconTarget, "CALIBRATING", "Measuring environment"};
    }
}

UiPill healthAp(const UiSnapshot &s)
{
    if (s.probe_count == 0u) {
        return UI_PILL_WAIT;
    }
    if (s.ap_detected == 0u || s.ap_configured == 0u) {
        return UI_PILL_ERR;
    }
    if (s.ap_sample_count == 0u) {
        return UI_PILL_WAIT;
    }
    if (s.ap_settings_valid == 0u || s.ap_thr_write_ok == 0u || s.ap_thr_match == 0u) {
        return UI_PILL_ERR;
    }
    return UI_PILL_OK;
}

UiPill healthIcm(const UiSnapshot &s)
{
    if (s.probe_count == 0u) {
        return UI_PILL_WAIT;
    }
    if (s.icm_detected == 0u || s.icm_id_valid == 0u || s.icm_whoami != 0xAFu ||
        s.imu_configured == 0u) {
        return UI_PILL_ERR;
    }
    if (s.imu_sample_count == 0u || s.motion_valid == 0u) {
        return UI_PILL_WAIT;
    }
    return UI_PILL_OK;
}

UiPill healthAht(const UiSnapshot &s, const AhtCache &c)
{
    if (s.aht_error_code != 0u) {
        return UI_PILL_ERR;
    }
    if (s.aht_probe_count == 0u || !c.valid) {
        return UI_PILL_WAIT;
    }
    if (s.aht_calibrated == 0u) {
        return UI_PILL_WAIT;
    }
    return UI_PILL_OK;
}

UiPill healthAi(const UiSnapshot &s)
{
    if (s.ai_trained == 0u || s.ai_status == 3u) {
        return UI_PILL_ERR;
    }
    if (s.ai_status == 4u || s.ai_prediction > 2u) {
        return UI_PILL_WAIT;
    }
    if (s.ai_status == 2u) {
        return UI_PILL_OK;
    }
    if (s.ai_status == 1u && s.ai_windows > 0u) {
        return UI_PILL_OK;
    }
    return UI_PILL_WAIT;
}

UiPill healthUart(const UiSnapshot &s)
{
    if (s.uart_errors > 0u) {
        return UI_PILL_ERR;
    }
    if (s.uart_init == 0u) {
        return UI_PILL_WAIT;
    }
    return UI_PILL_OK;
}

UiPill healthRtos(const UiSnapshot &s)
{
    if (s.boot_error != 0u) {
        return UI_PILL_ERR;
    }
    if (s.diag_count == 0u || (s.free_heap == 0u && s.min_heap == 0u)) {
        return UI_PILL_WAIT;
    }
    return UI_PILL_OK;
}

void pillColors(UiPill p, uint16_t &fg, uint16_t &bg)
{
    switch (p) {
    case UI_PILL_OK: fg = kEmerald; bg = kTintEmerald; break;
    case UI_PILL_ERR: fg = kCoral; bg = kTintCoral; break;
    case UI_PILL_WAIT:
    default: fg = kAmber; bg = kTintAmber; break;
    }
}

const char *pillText(UiPill p)
{
    return p == UI_PILL_OK ? "OK" : (p == UI_PILL_ERR ? "ERR" : "WAIT");
}

const char *eventLabel(UiEvent ev)
{
    switch (ev) {
    case UI_EVT_A_SHORT: return UI_BUTTON_A_LABEL ":PAGE";
    case UI_EVT_B_SHORT: return UI_BUTTON_B_LABEL ":MUTE";
    case UI_EVT_SINGLE_SHORT: return "KEY:PAGE";
    case UI_EVT_SINGLE_LONG: return "KEY:MUTE";
    case UI_EVT_NONE:
    default: return "NONE";
    }
}

// ============================================================================
// Drawing: shared header, footer, splash
// ============================================================================
void drawHeaderBase(bool diag)
{
    const UiLayout &L = kLayout;
    lcdFillRect(0, 0, L.width, L.header_h, kBg);
    lcdDrawCircleOutline((int16_t)(L.logo.x + L.logo.w / 2),
                         (int16_t)(L.logo.y + L.logo.h / 2), 8, 2, kEmerald);
    uiDrawTextCentered(kFontTitle, (int16_t)(L.logo.x + L.logo.w / 2),
                       (int16_t)(L.logo.y + 12), "S", kEmerald, kBg);
    uiDrawText(kFontTitle, L.wordmark_x, L.wordmark_baseline, "StudySense", kText, kBg);
    if (diag) {
        uiDrawText(kFontTiny, 155, L.pill_text_baseline, "DIAG", kDim, kBg);
    }
}

void drawFooter(const char *text)
{
    const UiLayout &L = kLayout;
    lcdFillRect(0, (int16_t)(L.footer_baseline - 11), L.width, 13, kBg);
    uiDrawTextCentered(kFontLabel, (int16_t)(L.width / 2), L.footer_baseline, text, kMuted, kBg);
}

void drawLivePill(UiLivePill live)
{
    const UiLayout &L = kLayout;
    const UiRect &p = L.live_pill;
    lcdFillRect(p.x, p.y, p.w, p.h, kBg);
    uint16_t dot = kEmerald;
    uint16_t text = kMuted;
    const char *txt = "LIVE";
    if (live == UI_LIVE_INIT) {
        dot = kAmber;
        text = kAmber;
        txt = "INIT";
    } else if (live == UI_LIVE_ERR) {
        dot = kCoral;
        text = kCoral;
        txt = "ERR";
    }
    lcdDrawCircle((int16_t)(p.x + 3), (int16_t)(p.y + 9), 2, dot);
    uiDrawText(kFontTiny, (int16_t)(p.x + 10), L.pill_text_baseline, txt, text, kBg);
}

void drawMutePill(bool muted)
{
    const UiLayout &L = kLayout;
    const UiRect &p = L.mute_pill;
    lcdFillRect(p.x, p.y, p.w, p.h, kBg);
    if (muted) {
        lcdFillRoundRect(p.x, p.y, p.w, p.h, 9, kTintAmber);
        lcdDrawIcon(UiIconSpeakerMute, (int16_t)(p.x + 10), (int16_t)(p.y + 9), 11,
                    kAmber, kTintAmber);
        uiDrawText(kFontTiny, (int16_t)(p.x + 18), L.pill_text_baseline, "MUTE",
                   kAmber, kTintAmber);
    } else {
        lcdFillRoundRect(p.x, p.y, p.w, p.h, 9, kTintEmerald);
        lcdDrawIcon(UiIconSpeaker, (int16_t)(p.x + 10), (int16_t)(p.y + 9), 11,
                    kEmerald, kTintEmerald);
        uiDrawText(kFontTiny, (int16_t)(p.x + 18), L.pill_text_baseline, "ON",
                   kEmerald, kTintEmerald);
    }
}

void drawSplashDots(uint8_t phase)
{
    const UiLayout &L = kLayout;
    const int16_t cx = (int16_t)(L.width / 2);
    const int16_t cy = (int16_t)(L.height / 2);
    lcdFillRect((int16_t)(cx - 18), (int16_t)(cy + 62), 36, 9, kBg);
    for (uint8_t i = 0; i < 3; ++i) {
        int16_t x = (int16_t)(cx - 12 + i * 12);
        lcdDrawCircle(x, (int16_t)(cy + 66), 2, (i == phase) ? kEmerald : kTrack);
    }
}

void drawSplashBase()
{
    const UiLayout &L = kLayout;
    const int16_t cx = (int16_t)(L.width / 2);
    const int16_t cy = (int16_t)(L.height / 2);
    lcdFillScreen(kBg);
    const int16_t emblem_y = (int16_t)(cy - 39);
    lcdDrawCircle(cx, emblem_y, 25, kRingTrack);
    lcdDrawCircleOutline(cx, emblem_y, 22, 5, kEmerald);
    lcdDrawCircle(cx, emblem_y, 15, kTintEmerald);
    uiDrawTextCentered(kFontHero, cx, (int16_t)(emblem_y + 5), "S", kText, kTintEmerald);
    uiDrawTextCentered(kFontHero, cx, (int16_t)(cy + 24), "StudySense", kText, kBg);
    uiDrawTextCentered(kFontBody, cx, (int16_t)(cy + 46), "Local desk assistant", kMuted, kBg);
}

// ============================================================================
// Drawing: Main screen
// ============================================================================
void formatProgress(char *out, uint8_t cap, const UiAiView &ai)
{
    Str s;
    strInit(s, out, cap);
    if (ai.kind == UI_AI_UNTRAINED) {
        strAppend(s, "N/A");
    } else {
        uint32_t p = ai.progress > 5u ? 5u : ai.progress;
        strAppendU32(s, p);
        strAppend(s, "/5");
    }
}

void drawProgressRow(const UiAiView &ai, uint8_t pulse_seg, bool pulse_on)
{
    const UiLayout &L = kLayout;
    const AiStyle sty = aiStyle(ai.kind);
    lcdFillRect(0, (int16_t)(L.progress_baseline - 12), L.width, 16, kBg);
    uiDrawText(kFontTiny, L.progress_label_x, L.progress_baseline, "NEXT WINDOW",
               kMuted, kBg);
    uint8_t filled = (ai.kind == UI_AI_UNTRAINED) ? 0u : (ai.progress > 5u ? 5u : ai.progress);
    for (uint8_t i = 0; i < 5; ++i) {
        const int16_t sx = (int16_t)(L.seg_x + i * (L.seg_w + L.seg_gap));
        bool on = (i < filled) || (i == filled && i == pulse_seg && pulse_on);
        lcdDrawCircle((int16_t)(sx + L.seg_w / 2), (int16_t)(L.seg_y + L.seg_h / 2),
                      (int16_t)(L.seg_w / 2), on ? sty.accent : kTrack);
    }
    char buf[8];
    formatProgress(buf, (uint8_t)sizeof(buf), ai);
    uiDrawTextRight(kFontLabel, L.progress_value_right, L.progress_baseline, buf, kText, kBg);
}

void drawHeroCard(const UiAiView &ai, uint8_t pulse_seg, bool pulse_on)
{
    const UiLayout &L = kLayout;
    const AiStyle sty = aiStyle(ai.kind);
    lcdDrawCard(L.hero, 16, kCard, kBorder);
    lcdDrawCircle(L.emblem_cx, L.emblem_cy, (int16_t)(L.emblem_r + 3), kRingTrack);
    lcdDrawCircleOutline(L.emblem_cx, L.emblem_cy, L.emblem_r, 5, sty.accent);
    lcdDrawCircle(L.emblem_cx, L.emblem_cy, (int16_t)(L.emblem_r - 7), sty.tint);
    lcdDrawIcon(sty.icon, L.emblem_cx, L.emblem_cy, L.emblem_icon, sty.accent, sty.tint);
    uiDrawText(kFontHero, L.hero_text_x, L.hero_title_baseline, sty.title, sty.accent, kCard);
    uiDrawText(kFontBody, L.hero_text_x, L.hero_sub_baseline, sty.subtitle, kMuted, kCard);
    drawProgressRow(ai, pulse_seg, pulse_on);
}

void buildTileModel(uint8_t idx, const UiSnapshot &s, const AhtCache &c, UiTileModel &m)
{
    m.err_badge = false;
    m.value[0] = '\0';
    m.tag[0] = '\0';
    m.gauge = 0;
    Str v;
    Str t;
    strInit(v, m.value, (uint8_t)sizeof(m.value));
    strInit(t, m.tag, (uint8_t)sizeof(m.tag));

    switch (idx) {
    case 0: {  // LIGHT (ALS raw)
        strAppend(t, "ALS raw");
        if (s.ap_sample_count == 0u) {
            strAppend(v, "--");
            m.gauge = 0;
        } else {
            strAppendU32(v, s.ap_als_raw);
            uint32_t g = (s.ap_als_raw * 100u) / 4096u;  // UI-only raw gauge scale
            m.gauge = (uint8_t)(g > 100u ? 100u : g);
        }
        m.gauge_color = kAmber;
        m.value_color = kText;
        break;
    }
    case 1: {  // MOTION (mean / peak)
        strAppend(t, "mean/peak");
        if (s.motion_valid == 0u) {
            strAppend(v, "--");
            m.gauge = 0;
        } else {
            strAppendU32(v, s.motion_mean);
            strAppend(v, " / ");
            strAppendU32(v, s.motion_peak);
            uint32_t g = (s.motion_mean * 100u) / 400u;  // UI-only raw gauge scale
            m.gauge = (uint8_t)(g > 100u ? 100u : g);
        }
        m.gauge_color = kCoral;
        m.value_color = kText;
        break;
    }
    case 2: {  // TEMP / RH (cached AHT21 reading)
        if (s.aht_error_code != 0u) {
            strAppend(t, "ERR ");
            strAppendU32(t, s.aht_error_code);
            m.err_badge = true;
        } else {
            strAppend(t, "AHT21");
        }
        if (!c.valid) {
            strAppend(v, "--.-C --.-%");
            m.gauge = 0;
        } else {
            strAppendTempC(v, c.temp_centi);
            strPut(v, ' ');
            strAppendFixed1(v, c.hum_centi);
            strPut(v, '%');
            uint32_t g = c.hum_centi / 100u;  // RH% is already a percentage
            m.gauge = (uint8_t)(g > 100u ? 100u : g);
        }
        m.gauge_color = kSky;
        m.value_color = kText;
        break;
    }
    case 3:
    default: {  // PROX (PS raw + near state)
        if (s.ap_sample_count == 0u) {
            strAppend(t, "PS raw --");
            strAppend(v, "--");
            m.gauge = 0;
            m.gauge_color = kDim;
            m.value_color = kMuted;
        } else {
            bool near = (s.ap_near == 1u);
            strAppend(t, "PS raw ");
            strAppendU32(t, s.ap_ps_raw);
            strAppend(v, near ? "NEAR" : "CLEAR");
            uint32_t g = (s.ap_ps_raw * 100u) / 200u;  // UI-only raw gauge scale
            m.gauge = (uint8_t)(g > 100u ? 100u : g);
            m.gauge_color = near ? kOrange : kEmerald;
            m.value_color = near ? kOrange : kEmerald;
        }
        break;
    }
    }
}

bool tileEquals(const UiTileModel &a, const UiTileModel &b)
{
    return a.err_badge == b.err_badge && a.gauge == b.gauge &&
           a.gauge_color == b.gauge_color && a.value_color == b.value_color &&
           strEqual(a.value, b.value) && strEqual(a.tag, b.tag);
}

void drawTile(uint8_t idx, const UiTileModel &m)
{
    const UiLayout &L = kLayout;
    const UiRect &r = L.tiles[idx];
    lcdDrawCard(r, 12, kTile, kBorder);
    static const char *const kLabels[4] = {"LIGHT", "MOTION", "TEMP / RH", "PROX"};
    const int16_t baseline = (int16_t)(r.y + kTileLabelBaselineDy);
    uiDrawText(kFontTiny, (int16_t)(r.x + kTilePad), baseline, kLabels[idx], kMuted, kTile);
    if (m.err_badge) {
        int16_t tw = (int16_t)uiTextWidth(kFontTiny, m.tag);
        int16_t pw = (int16_t)(tw + 10);
        int16_t px = (int16_t)(r.x + r.w - kTilePad - pw);
        int16_t py = (int16_t)(r.y + 4);
        lcdFillRoundRect(px, py, pw, 12, 6, kTintCoral);
        uiDrawText(kFontTiny, (int16_t)(px + 5), baseline, m.tag, kCoral, kTintCoral);
    } else {
        uiDrawTextRight(kFontTiny, (int16_t)(r.x + r.w - kTilePad), baseline, m.tag,
                        kDim, kTile);
    }
    uiDrawText(kFontValue, (int16_t)(r.x + kTilePad),
               (int16_t)(r.y + kTileValueBaselineDy), m.value, m.value_color, kTile);
    const int16_t bx = (int16_t)(r.x + kTilePad);
    const int16_t by = (int16_t)(r.y + kTileBarY);
    const int16_t bw = (int16_t)(r.w - 2 * kTilePad);
    lcdFillRoundRect(bx, by, bw, kTileBarH, 1, kTrack);
    if (m.gauge > 0u) {
        int16_t fw = (int16_t)(((int32_t)bw * (int32_t)m.gauge + 50) / 100);
        if (fw < 4) {
            fw = 4;
        }
        if (fw > bw) {
            fw = bw;
        }
        lcdFillRoundRect(bx, by, fw, kTileBarH, 1, m.gauge_color);
    }
}

void computePulse(const UiAiView &ai, uint32_t now_ms, uint8_t &pulse_seg, bool &pulse_on)
{
    pulse_seg = 0xFFu;
    pulse_on = false;
    if (ai.kind == UI_AI_CALIBRATING && ai.progress < 5u) {
        pulse_seg = ai.progress;
        pulse_on = (((now_ms / 400u) & 1u) != 0u);
    }
}

void renderMainFull(UiState &st, const UiSnapshot &snap, const AhtCache &aht,
                    const UiAiView &ai, UiLivePill live, uint32_t now_ms)
{
    uint8_t pseg;
    bool pon;
    computePulse(ai, now_ms, pseg, pon);

    lcdFillScreen(kBg);
    drawHeaderBase(false);
    drawLivePill(live);
    drawMutePill(st.muted);
    drawHeroCard(ai, pseg, pon);

    MainCache &c = st.main_cache;
    c.live = live;
    c.muted = st.muted;
    c.kind = ai.kind;
    c.progress = ai.progress;
    c.pulse_seg = pseg;
    c.pulse_on = pon;
    for (uint8_t i = 0; i < 4; ++i) {
        buildTileModel(i, snap, aht, c.tiles[i]);
        drawTile(i, c.tiles[i]);
    }
    drawFooter(UI_FOOTER_MAIN);
    st.pills_valid = true;
    st.pills_live = live;
    st.pills_muted = st.muted;
}

void renderMainIncremental(UiState &st, const UiSnapshot &snap, const AhtCache &aht,
                           const UiAiView &ai, UiLivePill live, uint32_t now_ms)
{
    uint8_t pseg;
    bool pon;
    computePulse(ai, now_ms, pseg, pon);

    if (live != st.pills_live) {
        drawLivePill(live);
        st.pills_live = live;
    }
    if (st.muted != st.pills_muted) {
        drawMutePill(st.muted);
        st.pills_muted = st.muted;
    }

    MainCache &c = st.main_cache;
    if (ai.kind != c.kind) {
        drawHeroCard(ai, pseg, pon);
        c.kind = ai.kind;
        c.progress = ai.progress;
        c.pulse_seg = pseg;
        c.pulse_on = pon;
    } else if (ai.progress != c.progress || pseg != c.pulse_seg ||
               (pseg != 0xFFu && pon != c.pulse_on)) {
        drawProgressRow(ai, pseg, pon);
        c.progress = ai.progress;
        c.pulse_seg = pseg;
        c.pulse_on = pon;
    }

    for (uint8_t i = 0; i < 4; ++i) {
        UiTileModel m;
        buildTileModel(i, snap, aht, m);
        if (!tileEquals(m, c.tiles[i])) {
            c.tiles[i] = m;
            drawTile(i, c.tiles[i]);
        }
    }
}

// ============================================================================
// Drawing: Diagnostics screen
// ============================================================================
const char *const kDiagNames[6] = {
    "AP3216C", "ICM20608", "AHT21", "AI", "UART1", "RTOS"
};

void buildDiagCardModel(uint8_t idx, const UiSnapshot &s, const AhtCache &aht,
                        DiagCardModel &m)
{
    for (uint8_t k = 0; k < 3; ++k) {
        m.line[k][0] = '\0';
    }
    Str b;
    switch (idx) {
    case 0:
        m.pill = healthAp(s);
        strInit(b, m.line[0], (uint8_t)sizeof(m.line[0]));
        strAppend(b, "als ");
        strAppendU32(b, s.ap_als_raw);
        strAppend(b, " ps ");
        strAppendU32(b, s.ap_ps_raw);
        strInit(b, m.line[1], (uint8_t)sizeof(m.line[1]));
        strAppend(b, "near ");
        strAppendU32(b, s.ap_near);
        strAppend(b, " ps_ok ");
        strAppendU32(b, s.ap_ps_valid);
        strInit(b, m.line[2], (uint8_t)sizeof(m.line[2]));
        strAppend(b, "thr ");
        strAppendU32(b, s.ap_thr_low);
        strPut(b, '/');
        strAppendU32(b, s.ap_thr_high);
        strAppend(b, " ok ");
        strAppendU32(b, s.ap_thr_match);
        break;
    case 1:
        m.pill = healthIcm(s);
        strInit(b, m.line[0], (uint8_t)sizeof(m.line[0]));
        strAppend(b, "id 0x");
        strAppendHex2(b, s.icm_whoami);
        strAppend(b, " mv ");
        strAppendU32(b, s.motion_valid);
        strInit(b, m.line[1], (uint8_t)sizeof(m.line[1]));
        strAppend(b, "n ");
        strAppendU32(b, s.motion_samples);
        strAppend(b, " mean ");
        strAppendU32(b, s.motion_mean);
        strInit(b, m.line[2], (uint8_t)sizeof(m.line[2]));
        strAppend(b, "pk ");
        strAppendU32(b, s.motion_peak);
        strAppend(b, " gap ");
        strAppendU32(b, s.motion_max_gap);
        break;
    case 2:
        m.pill = healthAht(s, aht);
        strInit(b, m.line[0], (uint8_t)sizeof(m.line[0]));
        if (aht.valid) {
            strAppendTempC(b, aht.temp_centi);
            strAppend(b, " RH ");
            strAppendFixed1(b, aht.hum_centi);
            strPut(b, '%');
        } else {
            strAppend(b, "--.-C --.-%");
        }
        strInit(b, m.line[1], (uint8_t)sizeof(m.line[1]));
        strAppend(b, "err ");
        strAppendU32(b, s.aht_error_code);
        strAppend(b, " cal ");
        strAppendU32(b, s.aht_calibrated);
        strInit(b, m.line[2], (uint8_t)sizeof(m.line[2]));
        strAppend(b, "pres ");
        strAppendU32(b, s.aht_present);
        strAppend(b, " vld ");
        strAppendU32(b, s.aht_sample_valid);
        strAppend(b, " crc ");
        strAppendU32(b, s.aht_crc_ok);
        break;
    case 3:
        m.pill = healthAi(s);
        strInit(b, m.line[0], (uint8_t)sizeof(m.line[0]));
        strAppend(b, "trained ");
        strAppendU32(b, s.ai_trained);
        strAppend(b, " st ");
        strAppendU32(b, s.ai_status);
        strInit(b, m.line[1], (uint8_t)sizeof(m.line[1]));
        strAppend(b, "pred ");
        strAppendU32(b, s.ai_prediction);
        strAppend(b, " win ");
        strAppendU32(b, s.ai_windows);
        strInit(b, m.line[2], (uint8_t)sizeof(m.line[2]));
        strAppend(b, "n ");
        strAppendU32(b, s.ai_samples);
        strAppend(b, " cyc ");
        strAppendU32(b, s.ai_cycles);
        break;
    case 4:
        m.pill = healthUart(s);
        strInit(b, m.line[0], (uint8_t)sizeof(m.line[0]));
        strAppend(b, "log ");
        strAppendU32(b, s.log_count);
        strInit(b, m.line[1], (uint8_t)sizeof(m.line[1]));
        strAppend(b, "uart_err ");
        strAppendU32(b, s.uart_errors);
        strInit(b, m.line[2], (uint8_t)sizeof(m.line[2]));
        strAppend(b, "init ");
        strAppendU32(b, s.uart_init);
        break;
    case 5:
    default:
        m.pill = healthRtos(s);
        strInit(b, m.line[0], (uint8_t)sizeof(m.line[0]));
        strAppend(b, "boot ");
        strAppendU32(b, s.boot_error);
        strAppend(b, " heap ");
        strAppendU32(b, s.free_heap);
        strInit(b, m.line[1], (uint8_t)sizeof(m.line[1]));
        strAppend(b, "min ");
        strAppendU32(b, s.min_heap);
        strAppend(b, " ui ");
        strAppendU32(b, s.ui_hwm);
        strInit(b, m.line[2], (uint8_t)sizeof(m.line[2]));
        strAppend(b, "led ");
        strAppendU32(b, s.led_hwm);
        strAppend(b, " diag ");
        strAppendU32(b, s.diag_count);
        break;
    }
}

bool diagCardEquals(const DiagCardModel &a, const DiagCardModel &b)
{
    if (a.pill != b.pill) {
        return false;
    }
    for (uint8_t k = 0; k < 3; ++k) {
        if (!strEqual(a.line[k], b.line[k])) {
            return false;
        }
    }
    return true;
}

void drawDiagCard(uint8_t idx, const DiagCardModel &m)
{
    const UiLayout &L = kLayout;
    const UiRect &r = L.diag_cards[idx];
    lcdDrawCard(r, 12, kTile, kBorder);
    uiDrawText(kFontLabel, (int16_t)(r.x + 6), (int16_t)(r.y + kDiagNameBaselineDy),
               kDiagNames[idx], kText, kTile);
    uint16_t fg;
    uint16_t bg;
    pillColors(m.pill, fg, bg);
    const int16_t px = (int16_t)(r.x + r.w - 6 - L.diag_pill_w);
    const int16_t py = (int16_t)(r.y + L.diag_pill_dy);
    lcdFillRoundRect(px, py, L.diag_pill_w, L.diag_pill_h, 6, bg);
    uiDrawTextCentered(kFontTiny, (int16_t)(px + L.diag_pill_w / 2),
                       (int16_t)(r.y + kDiagPillBaselineDy), pillText(m.pill), fg, bg);
    for (uint8_t k = 0; k < 3; ++k) {
        uiDrawText(kFontMono, (int16_t)(r.x + 6),
                   (int16_t)(r.y + kDiagLine1Dy + k * kDiagLineStep),
                   m.line[k], kTextDim, kTile);
    }
}

void buildUiRow(char *out, uint8_t cap, const UiState &st)
{
    Str s;
    strInit(s, out, cap);
    strAppend(s, (st.screen == UI_SCREEN_DIAG) ? "DIAG" : "MAIN");
    strAppend(s, st.muted ? " mute 1" : " mute 0");
    strAppend(s, " last ");
    strAppend(s, eventLabel(st.last_event));
}

void drawUiRow(const char *text)
{
    const UiLayout &L = kLayout;
    const UiRect &r = L.ui_row;
    lcdDrawCard(r, 10, kTile, kBorder);
    uiDrawText(kFontLabel, (int16_t)(r.x + 8), (int16_t)(r.y + kUiRowBaselineDy),
               "UI", kBlue, kTile);
    uiDrawText(kFontMono, (int16_t)(r.x + 26), (int16_t)(r.y + kUiRowBaselineDy),
               text, kText, kTile);
}

void renderDiagFull(UiState &st, const UiSnapshot &snap, const AhtCache &aht,
                    UiLivePill live, uint32_t now_ms)
{
    lcdFillScreen(kBg);
    drawHeaderBase(true);
    drawLivePill(live);
    drawMutePill(st.muted);

    DiagCache &d = st.diag_cache;
    for (uint8_t i = 0; i < 6; ++i) {
        buildDiagCardModel(i, snap, aht, d.cards[i]);
        drawDiagCard(i, d.cards[i]);
    }
    buildUiRow(d.ui_row, (uint8_t)sizeof(d.ui_row), st);
    drawUiRow(d.ui_row);
    drawFooter(UI_FOOTER_DIAG);

    st.pills_valid = true;
    st.pills_live = live;
    st.pills_muted = st.muted;
    st.diag_valid = true;
    st.diag_force = false;
    st.diag_next_refresh_ms = now_ms + 500u;
}

void renderDiagIncremental(UiState &st, const UiSnapshot &snap, const AhtCache &aht,
                           UiLivePill live, uint32_t now_ms)
{
    if (live != st.pills_live) {
        drawLivePill(live);
        st.pills_live = live;
    }
    if (st.muted != st.pills_muted) {
        drawMutePill(st.muted);
        st.pills_muted = st.muted;
    }

    const bool due = st.diag_force || !st.diag_valid ||
                     ((int32_t)(now_ms - st.diag_next_refresh_ms) >= 0);
    if (!due) {
        return;
    }
    st.diag_force = false;
    st.diag_next_refresh_ms = now_ms + 500u;
    DiagCache &d = st.diag_cache;
    for (uint8_t i = 0; i < 6; ++i) {
        DiagCardModel m;
        buildDiagCardModel(i, snap, aht, m);
        if (!st.diag_valid || !diagCardEquals(m, d.cards[i])) {
            d.cards[i] = m;
            drawDiagCard(i, d.cards[i]);
        }
    }
    char row[42];
    buildUiRow(row, (uint8_t)sizeof(row), st);
    if (!st.diag_valid || !strEqual(row, d.ui_row)) {
        strCopy(d.ui_row, (uint8_t)sizeof(d.ui_row), row);
        drawUiRow(d.ui_row);
    }
    st.diag_valid = true;
}

// ============================================================================
// Buttons, buzzer patterns, LED patterns
// ============================================================================
void resetButton(ButtonState &b)
{
    b.stable_down = false;
    b.last_raw = false;
    b.same_count = 0;
    b.down_ms = 0;
    b.long_fired = false;
}

#if UI_BUTTON_COUNT >= 1
// Two consecutive identical samples (~66 ms) debounce the raw pin.
void pollButton(ButtonState &b, bool raw, uint32_t now_ms, bool allow_long,
                bool &short_press, bool &long_press)
{
    short_press = false;
    long_press = false;
    if (raw != b.last_raw) {
        b.last_raw = raw;
        b.same_count = 1;
    } else if (b.same_count < 3) {
        ++b.same_count;
    }
    if (b.same_count >= 2 && b.stable_down != b.last_raw) {
        bool now_down = b.last_raw;
        b.stable_down = now_down;
        if (now_down) {
            b.down_ms = now_ms;
            b.long_fired = false;
        } else if (!b.long_fired) {
            uint32_t held = now_ms - b.down_ms;
            if (allow_long && held >= UI_LONG_PRESS_MS) {
                b.long_fired = true;
                long_press = true;
            } else if (held < UI_LONG_PRESS_MS) {
                short_press = true;
            }
        }
    }
    if (allow_long && b.stable_down && !b.long_fired &&
        (uint32_t)(now_ms - b.down_ms) >= UI_LONG_PRESS_MS) {
        b.long_fired = true;
        long_press = true;
    }
}

void toggleMute(UiState &st)
{
    st.muted = !st.muted;
    if (st.muted) {
        st.buzzer.active = false;  // mute takes effect immediately
    }
}
#endif  // UI_BUTTON_COUNT >= 1

// Poll the debounced buttons for this frame and apply their mapped action.
// Buttons are ignored while the splash screen is showing.
void processButtons(UiState &st, bool raw_a, bool raw_b, uint32_t now_ms)
{
    if (st.screen == UI_SCREEN_SPLASH) {
        return;
    }
    bool shortA = false;
    bool longA = false;
    bool shortB = false;
    bool longB = false;
#if UI_BUTTON_COUNT >= 2
    pollButton(st.btn_a, raw_a, now_ms, false, shortA, longA);
    pollButton(st.btn_b, raw_b, now_ms, false, shortB, longB);
    if (shortA) {
        st.last_event = UI_EVT_A_SHORT;
        st.screen = (st.screen == UI_SCREEN_MAIN) ? UI_SCREEN_DIAG : UI_SCREEN_MAIN;
        st.need_full = true;
    }
    if (shortB) {
        st.last_event = UI_EVT_B_SHORT;
        toggleMute(st);
        st.diag_force = true;
    }
#elif UI_BUTTON_COUNT == 1
    (void)raw_b;
    pollButton(st.btn_a, raw_a, now_ms, true, shortA, longA);
    if (longA) {
        st.last_event = UI_EVT_SINGLE_LONG;
        toggleMute(st);
        st.diag_force = true;
    }
    if (shortA) {
        st.last_event = UI_EVT_SINGLE_SHORT;
        st.screen = (st.screen == UI_SCREEN_MAIN) ? UI_SCREEN_DIAG : UI_SCREEN_MAIN;
        st.need_full = true;
    }
#else
    (void)raw_a;
    (void)raw_b;
    (void)now_ms;
#endif
    (void)shortA; (void)longA; (void)shortB; (void)longB;
}

bool ledPattern(UiAiKind kind, uint32_t now_ms)
{
    switch (kind) {
    case UI_AI_STUDY_READY:
        return true;  // steady
    case UI_AI_IMPROVE_LIGHTING:
        return (now_ms % 1000u) < 500u;  // slow 500/500 blink
    case UI_AI_DESK_DISTURBANCE: {
        uint32_t t = now_ms % 800u;      // double blink 80/80/80/560
        return t < 80u || (t >= 160u && t < 240u);
    }
    case UI_AI_SENSOR_WAIT:
        return (now_ms % 360u) < 180u;  // warning blink 180/180
    case UI_AI_OCCLUDED:
        return (now_ms % 600u) < 300u;  // occluded blink 300/300 (distinct from SENSOR WAIT)
    case UI_AI_CALIBRATING:
        return (now_ms % 1000u) < 100u;  // subtle 100/900 pulse
    case UI_AI_UNTRAINED:
    default:
        return false;  // off
    }
}

void updateFeedback(UiState &st, UiAiKind kind, uint32_t now_ms)
{
    const bool warn = (kind == UI_AI_IMPROVE_LIGHTING || kind == UI_AI_DESK_DISTURBANCE);
    if (!st.ai_prev_valid) {
        st.ai_prev_valid = true;
        st.ai_prev_kind = kind;  // no boot chime for the first resolved state
    } else if (kind != st.ai_prev_kind) {
        st.ai_prev_kind = kind;
        st.buzzer.active = false;  // leaving any state cancels an in-flight chime
        if (warn && !st.muted) {
            bool cooldown_ok = !st.last_chime_valid ||
                               ((uint32_t)(now_ms - st.last_chime_ms) >= UI_BUZZER_COOLDOWN_MS);
            if (cooldown_ok) {
                st.buzzer.active = true;
                st.buzzer.is_double = (kind == UI_AI_DESK_DISTURBANCE);
                st.buzzer.step = 0;
                st.buzzer.phase_end_ms = now_ms + (st.buzzer.is_double ? 90u : 120u);
                st.last_chime_ms = now_ms;
                st.last_chime_valid = true;
            }
        }
    }
    if (st.muted) {
        st.buzzer.active = false;  // silence immediately
    }
    if (st.buzzer.active && (int32_t)(now_ms - st.buzzer.phase_end_ms) >= 0) {
        if (st.buzzer.is_double) {
            if (st.buzzer.step == 0u) {
                st.buzzer.step = 1;
                st.buzzer.phase_end_ms = now_ms + 90u;
            } else if (st.buzzer.step == 1u) {
                st.buzzer.step = 2;
                st.buzzer.phase_end_ms = now_ms + 90u;
            } else {
                st.buzzer.active = false;
            }
        } else {
            st.buzzer.active = false;
        }
    }
    bool out = false;
    if (st.buzzer.active) {
        out = st.buzzer.is_double ? (st.buzzer.step == 0u || st.buzzer.step == 2u) : true;
    }
    if (!st.buzzer.out_valid || st.buzzer.out_on != out) {
        st.buzzer.out_on = out;
        st.buzzer.out_valid = true;
        halBuzzerWrite(out);
    }
    const bool led = ledPattern(kind, now_ms);
    if (!st.led_valid || st.led_on != led) {
        st.led_on = led;
        st.led_valid = true;
        halLedWrite(led);
    }
}

}  // namespace

// ============================================================================
// Public: pure AI status priority resolver
// ============================================================================
UiAiView uiResolveAiView(uint32_t trained, uint32_t status, uint32_t prediction,
                         uint32_t window_count, uint32_t near_flag,
                         uint32_t samples_collected)
{
    UiAiView v;
    v.progress = 0;

    if (trained == 0u || status == 3u) {
        v.kind = UI_AI_UNTRAINED;
        return v;
    }
    if (status == 4u) {
        // Never expose the stale prediction while sensors are not fresh.
        v.kind = (near_flag == 1u) ? UI_AI_OCCLUDED : UI_AI_SENSOR_WAIT;
        return v;
    }
    const bool active = (prediction <= 2u) &&
                        (status == 2u || (status == 1u && window_count > 0u));
    if (active) {
        if (prediction == 0u) {
            v.kind = UI_AI_STUDY_READY;
        } else if (prediction == 1u) {
            v.kind = UI_AI_IMPROVE_LIGHTING;
        } else {
            v.kind = UI_AI_DESK_DISTURBANCE;
        }
    } else {
        v.kind = UI_AI_CALIBRATING;
    }
    v.progress = (uint8_t)(samples_collected > 5u ? 5u : samples_collected);
    return v;
}

// ============================================================================
// Public: LocalUITask entry point
// ============================================================================
void LocalUITask(void *parameters)
{
    (void)parameters;

    halUiInit();
    lcdInit();
    lcdSetBacklight(true);

    // Persistent state is zero-initialised in .bss before the scheduler starts
    // (see g_ui_state / g_ui_snapshot / g_ui_aht above); no large stack locals.
    UiState &st = g_ui_state;
    UiSnapshot &snap = g_ui_snapshot;
    AhtCache &aht = g_ui_aht;

    st.screen = UI_SCREEN_SPLASH;
    st.muted = false;  // boot unmuted
    st.last_event = UI_EVT_NONE;
    resetButton(st.btn_a);
    resetButton(st.btn_b);

    st.splash_start_ms = taskNowMs();
    drawSplashBase();
    drawSplashDots(0);
    st.splash_phase = 0;

    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        const uint32_t now_ms = taskNowMs();
        takeSnapshot(snap);
        updateAhtCache(aht, snap);

        // --- Buttons (debounced; ignored during the splash) -----------------
        bool rawA = false;
        bool rawB = false;
#if UI_BUTTON_COUNT >= 2
        rawA = halButtonRawA();
        rawB = halButtonRawB();
#elif UI_BUTTON_COUNT == 1
        rawA = halButtonRawA();
#endif
        processButtons(st, rawA, rawB, now_ms);

        if (st.screen == UI_SCREEN_SPLASH) {
            const uint32_t elapsed = now_ms - st.splash_start_ms;
            const uint8_t phase = (uint8_t)((elapsed / 300u) % 3u);
            if (phase != st.splash_phase) {
                st.splash_phase = phase;
                drawSplashDots(phase);
            }
            if (!st.led_valid || st.led_on) {
                st.led_valid = true;
                st.led_on = false;
                halLedWrite(false);
            }
            if (elapsed >= UI_SPLASH_MS) {
                st.screen = UI_SCREEN_MAIN;
                st.need_full = true;
                st.pills_valid = false;
                st.diag_valid = false;
                st.ai_prev_valid = false;
                resetButton(st.btn_a);
                resetButton(st.btn_b);
            }
        } else {
            // --- Resolve AI status + feedback --------------------------------
            const UiAiView ai = uiResolveAiView(snap.ai_trained, snap.ai_status,
                                                snap.ai_prediction, snap.ai_windows,
                                                snap.ap_near, snap.ai_samples);
            updateFeedback(st, ai.kind, now_ms);

            const UiLivePill live = (snap.boot_error != 0u)
                                        ? UI_LIVE_ERR
                                        : ((snap.diag_count == 0u) ? UI_LIVE_INIT : UI_LIVE_OK);

            // --- Render ------------------------------------------------------
            if (st.need_full) {
                st.need_full = false;
                if (st.screen == UI_SCREEN_MAIN) {
                    renderMainFull(st, snap, aht, ai, live, now_ms);
                } else {
                    renderDiagFull(st, snap, aht, live, now_ms);
                }
            } else if (st.screen == UI_SCREEN_MAIN) {
                renderMainIncremental(st, snap, aht, ai, live, now_ms);
            } else {
                renderDiagIncremental(st, snap, aht, live, now_ms);
            }
        }

        vTaskDelayUntil(&wake, pdMS_TO_TICKS(33));
    }
}
