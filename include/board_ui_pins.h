#pragma once
// ============================================================================
// StudySense local UI hardware bindings (RT-Spark Spark-1, HW1.1)
// ----------------------------------------------------------------------------
// PHASE 1 (current): UI_PINS_VERIFIED == 0.
//   No LCD, button, buzzer or LED pin is claimed or configured. Every
//   low-level UI HAL helper in local_ui.cpp / lcd_driver.cpp compiles to a
//   clean no-op stub, so the firmware builds and runs exactly as before.
//
// PHASE 2 (after the user supplies verified schematic pins):
//   Fill in the TBD table below, set UI_PINS_VERIFIED to 1 and re-test.
//   DO NOT GUESS PINS.
//
// Pins already claimed elsewhere and NEVER available to the UI:
//   PF12      - on-board status LED driven by LEDTask (src/main.cpp)
//   PF0/PF1   - I2C2 SDA/SCL (ICM20608 @ 0x68, AP3216C @ 0x1E)
//   PE0/PE1   - AHT21 software I2C (0x38)
//   PA9/PA10  - USART1 diagnostic logger
//   DWT->CYCCNT - timing owned by sensors/AI; not touched by the UI
// ============================================================================
#define UI_PINS_VERIFIED 0

// Panel geometry used for layout (layout adapts to 320x240 as well).
#define UI_LCD_WIDTH 240
#define UI_LCD_HEIGHT 240

// Default display behaviour.
#define UI_SPLASH_MS 1500u       // non-blocking boot splash duration
#define UI_LONG_PRESS_MS 800u    // single-button long press = mute toggle
#define UI_BUZZER_COOLDOWN_MS 3000u

// ----------------------------------------------------------------------------
// PHASE 2 FILL-IN TABLE - every value is TBD until verified on the schematic.
// ----------------------------------------------------------------------------
#if UI_PINS_VERIFIED
// --- LCD panel / controller (TBD) -------------------------------------------
// Controller: TBD (e.g. ST7789 / ILI9341 / GC9A01), colour order TBD
#define UI_LCD_DRIVER_ST7789 1   // TBD replace with verified controller
#define UI_LCD_SPI_HZ 20000000UL // TBD derived from SystemCoreClock, not HSI-guessed
#define UI_LCD_GPIO_PORT GPIOA   // TBD
#define UI_LCD_PIN_CS GPIO_PIN_0 // TBD
#define UI_LCD_PIN_DC GPIO_PIN_0 // TBD
#define UI_LCD_PIN_RST GPIO_PIN_0 // TBD
#define UI_LCD_PIN_BLK GPIO_PIN_0 // TBD backlight, if fitted
#define UI_LCD_BLK_ACTIVE_HIGH 1 // TBD

// --- Buttons (TBD) -----------------------------------------------------------
#define UI_BUTTON_COUNT_CFG 2    // TBD: 1 = single button, 2 = KEY0 + KEY1
#define UI_BUTTON_A_PORT GPIOB   // TBD (KEY0: short = page toggle)
#define UI_BUTTON_A_PIN GPIO_PIN_0 // TBD
#define UI_BUTTON_B_PORT GPIOB   // TBD (KEY1: short = mute toggle)
#define UI_BUTTON_B_PIN GPIO_PIN_0 // TBD
#define UI_BUTTON_ACTIVE_LOW 1   // TBD (internal pull-up assumed when 1)
#define UI_BUTTON_A_LABEL "KEY0"
#define UI_BUTTON_B_LABEL "KEY1"

// --- Buzzer (TBD) ------------------------------------------------------------
#define UI_BUZZER_TYPE_CFG 0     // TBD: 0 = none, 1 = active GPIO, 2 = passive PWM
#define UI_BUZZER_PORT GPIOB     // TBD
#define UI_BUZZER_PIN GPIO_PIN_0 // TBD
#define UI_BUZZER_ACTIVE_HIGH 1  // TBD

// --- Extra status LEDs (TBD; PF12 is owned by LEDTask and excluded) ---------
#define UI_LED_COUNT_CFG 0       // TBD: number of dedicated UI LEDs
#if UI_LED_COUNT_CFG > 0
#define UI_LED_PORT GPIOB        // TBD
#define UI_LED_PIN GPIO_PIN_0    // TBD
#define UI_LED_ACTIVE_HIGH 1     // TBD
#endif

// Phase 2 must replace every TBD above before this error can be removed.
#error "UI_PINS_VERIFIED=1: fill in verified RT-Spark HW1.1 UI pins in include/board_ui_pins.h first"
#endif  // UI_PINS_VERIFIED

// ----------------------------------------------------------------------------
// Derived capability macros (never reference unverified pins when 0).
// ----------------------------------------------------------------------------
#if UI_PINS_VERIFIED
#define UI_LCD_PRESENT 1
#define UI_BUTTON_COUNT UI_BUTTON_COUNT_CFG
#define UI_BUZZER_TYPE UI_BUZZER_TYPE_CFG
#define UI_LED_COUNT UI_LED_COUNT_CFG
#ifndef UI_BUTTON_A_LABEL
#define UI_BUTTON_A_LABEL "KEY0"
#endif
#ifndef UI_BUTTON_B_LABEL
#define UI_BUTTON_B_LABEL "KEY1"
#endif
#else
#define UI_LCD_PRESENT 0
#define UI_BUTTON_COUNT 0
#define UI_BUZZER_TYPE 0
#define UI_LED_COUNT 0
#define UI_BUTTON_A_LABEL "KEY0"
#define UI_BUTTON_B_LABEL "KEY1"
#endif

// Footer hint strings adapt to the verified control count.
#if UI_BUTTON_COUNT >= 2
#define UI_FOOTER_MAIN "[" UI_BUTTON_A_LABEL "] DIAG  [" UI_BUTTON_B_LABEL "] MUTE"
#define UI_FOOTER_DIAG "[" UI_BUTTON_A_LABEL "] BACK  [" UI_BUTTON_B_LABEL "] MUTE"
#elif UI_BUTTON_COUNT == 1
#define UI_FOOTER_MAIN "[" UI_BUTTON_A_LABEL "] PAGE  HOLD: MUTE"
#define UI_FOOTER_DIAG "[" UI_BUTTON_A_LABEL "] BACK  HOLD: MUTE"
#else
#define UI_FOOTER_MAIN "[" UI_BUTTON_A_LABEL "] DIAG  [" UI_BUTTON_B_LABEL "] MUTE"
#define UI_FOOTER_DIAG "[" UI_BUTTON_A_LABEL "] BACK  [" UI_BUTTON_B_LABEL "] MUTE"
#endif
