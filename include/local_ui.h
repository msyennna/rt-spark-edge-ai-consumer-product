#pragma once
// ============================================================================
// StudySense local UI task (Phase 1: hardware-independent, pin-free).
//
// One consolidated FreeRTOS task ("LocalUI", priority 1, 512-word stack,
// 33 ms vTaskDelayUntil cadence) owns the boot splash, the Main status screen
// and the Diagnostics screen. No HAL_Delay, no timers, no full-screen
// framebuffer, no dynamic allocation; fonts and icons live in Flash.
// ============================================================================
#include <stdint.h>

// Stack high-water mark (words) for LocalUITask, refreshed by DiagnosticsTask
// in src/main.cpp (same pattern as g_led_stack_free_words).
extern volatile uint32_t g_ui_stack_free_words;

enum UiAiKind : uint8_t {
    UI_AI_UNTRAINED = 0,
    UI_AI_SENSOR_WAIT,
    UI_AI_OCCLUDED,
    UI_AI_CALIBRATING,
    UI_AI_STUDY_READY,
    UI_AI_IMPROVE_LIGHTING,
    UI_AI_DESK_DISTURBANCE
};

struct UiAiView {
    UiAiKind kind;
    uint8_t progress;  // 0..5 collected snapshots (0 for UNTRAINED)
};

// Pure, hardware-independent status priority resolver:
//   1. trained == 0 || status == 3                 -> UNTRAINED
//   2. status == 4                                 -> OCCLUDED when near == 1,
//                                                     else SENSOR_WAIT (both
//                                                     suppress prediction/chime)
//   3. status == 2, or status == 1 with a previous window and prediction <= 2
//                                                  -> STUDY_READY (0),
//                                                     IMPROVE_LIGHTING (1),
//                                                     DESK_DISTURBANCE (2)
//   4. otherwise                                   -> CALIBRATING x/5
// Progress is clamped to 5. Never exposes a stale prediction while status == 4.
UiAiView uiResolveAiView(uint32_t trained, uint32_t status, uint32_t prediction,
                         uint32_t window_count, uint32_t near_flag,
                         uint32_t samples_collected);

void LocalUITask(void *parameters);
