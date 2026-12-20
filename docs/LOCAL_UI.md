# StudySense Local UI (Phase 1 — pin-independent)

Status: **Phase 1 complete, hardware pins NOT yet verified** (`UI_PINS_VERIFIED 0`).
The local UI compiles and runs on the existing firmware as a clean stub: no LCD,
button, buzzer or LED pin is claimed or touched. Phase 2 starts only after
instructor/schematic-verified RT-Spark (Spark-1, HW1.1) UI pins are supplied.

---

## 1. Architecture

| File | Role |
|---|---|
| `include/board_ui_pins.h` | Single source of truth for `UI_PINS_VERIFIED` (0), panel geometry (240×240 default, layout adapts to 320×240), splash/long-press/cooldown timings, Phase 2 TBD pin fill-in table, derived capability macros (`UI_LCD_PRESENT`, `UI_BUTTON_COUNT`, `UI_BUZZER_TYPE`, `UI_LED_COUNT`), footer hint strings. A `#error` stops the build if `UI_PINS_VERIFIED` is flipped to 1 before the TBD table is filled. |
| `include/ui_theme.h` | Black-canvas design system: RGB888 palette converted to RGB565 at compile time (`constexpr`), muted tints, shared tile/diagnostics metrics and `kLayout` computed from `UI_LCD_WIDTH`/`UI_LCD_HEIGHT`. Zero RAM. |
| `include/ui_fonts.h`, `src/ui_fonts.cpp`, `src/ui_text.cpp` | Seven compact 1-bpp ASCII (0x20–0x7E) bitmap fonts in Flash; opaque mono blit helpers (`uiTextWidth`, `uiDrawText`, `uiDrawTextRight`, `uiDrawTextCentered`), `'?'` fallback for non-ASCII bytes. |
| `tools/gen_ui_fonts.py` | Reproducible host generator for `src/ui_fonts.cpp` (Pillow/FreeType monochrome rasterizer, plus a targeted `X_OFF_OVERRIDES` bearing correction for `kFontTiny` `'T'`). Sources: Inter variable + JetBrains Mono Medium (both SIL OFL 1.1). Not compiled into firmware. |
| `include/lcd_driver.h`, `src/lcd_driver.cpp` | Pixel backend abstraction (`lcdInit`, `lcdSetBacklight`, `lcdFillRect`, `lcdBlitMono`, `lcdFlush` — all no-ops while unverified) plus hardware-independent integer vector primitives (rounded rects/cards, circles/rings, lines, triangles) and a 9-icon set (`UiIconCheckCircle`, `UiIconSun`, `UiIconPulse`, `UiIconCaution`, `UiIconEyeSlash`, `UiIconLock`, `UiIconTarget`, `UiIconSpeaker`, `UiIconSpeakerMute`). No floats, no libm, no framebuffer. |
| `include/local_ui.h`, `src/local_ui.cpp` | `LocalUITask`, pure `uiResolveAiView()` status resolver, snapshot copy, AHT21 cache, button debounce/mapping in `processButtons()`, buzzer/LED state machines, dirty-tracked splash/Main/Diagnostics renderers. Persistent UI state (`UiState`, `UiSnapshot`, `AhtCache`) lives in static `.bss`; the unreachable Phase 2 HAL/GPIO skeleton is collapsed to no-op helpers behind `#if UI_PINS_VERIFIED` `#error`. Defines `g_ui_stack_free_words`. |
| `src/main.cpp` | Creates `LocalUITask` ("LocalUI", 512-word stack, priority 1) after `SS_AI`, stores `g_ui_handle`, sets `g_boot_error = 12` on failure, and refreshes `g_ui_stack_free_words` in `DiagnosticsTask`. |

### Task and resource rules

- **One consolidated task** `LocalUI`: priority 1, 512-word stack (2,048 B from the FreeRTOS heap), fixed 33 ms cadence with `vTaskDelayUntil`, no `HAL_Delay()` in the loop, no `xTimerCreate()` (`configUSE_TIMERS` stays 0). Persistent UI state (`UiState` 648 B, `UiSnapshot` 188 B, `AhtCache` 16 B = 852 B) lives in static `.bss`. A fresh ARM `-Os -fstack-usage` compile reports a 128 B `LocalUITask` frame and a 320 B worst-case static call chain (`LocalUITask` 128 + `drawHeroCard` 48 + `lcdDrawIcon` 64 + `mapLine` 48 + `lcdDrawLine` 32), 15.6% of the 2,048 B task stack before context/interrupt use. The main text/progress path is 296 B (`LocalUITask` 128 + `drawHeroCard` 48 + `drawProgressRow` 72 + `uiDrawText` 48); LCD primitives are not all zero-frame. (The prior pre-redesign measurement was 288 B.)
- **Timing**: `xTaskGetTickCount()` / `portTICK_PERIOD_MS` and `vTaskDelayUntil()` only. `DWT->CYCCNT` is not read or modified (owned by sensors/AI). Runtime clock is 16 MHz HSI (no `SystemCoreClock` reconfiguration is performed here); any Phase 2 SPI/PWM timing must be derived from `SystemCoreClock`/`HAL_GetTick()` at runtime, never assumed 168 MHz.
- **No dynamic UI memory**: long-lived state lives in static `.bss` (852 B); stack buffers are small and short-lived. No `malloc`, no `String`, no `snprintf`/float formatting. Text is formatted with a tiny integer-only bounded string builder.
- **Flash-only assets**: font tables, glyph records, icons and all strings are `const` data in `.rodata` (verified in the ELF map). `.bss` additions are `g_ui_state` (648 B), `g_ui_snapshot` (188 B), `g_ui_aht` (16 B), `g_ui_stack_free_words` (4 B) and `g_ui_handle` (4 B in `main.cpp`).
- **Critical sections**: once per 33 ms frame, `taskENTER_CRITICAL()` copies the 47 shared globals (188 B) into `g_ui_snapshot` in `.bss`. No LCD/GPIO waits or I2C happen inside the critical section.
- **Dirty-region rendering**: full screen is painted only on entering a screen (splash, Main, Diagnostics). Afterwards only changed regions are redrawn opaquely: header `LIVE`/`MUTE` pills, the whole hero card on state change, otherwise just the progress row, individual metric tiles, and individual diagnostics cards (rebuilt at 4 Hz, immediately on entry or button events).

---

## 2. Visual design system

### Palette (`include/ui_theme.h`, RGB888 → RGB565)

| Token | RGB888 | RGB565 | Use |
|---|---|---|---|
| `kBg` | `#000000` | `0x0000` | Pure-black canvas |
| `kCard` | `#16181D` | `0x10C3` | Tonal hero surface (quantized `#101818`) |
| `kTile` | `#1D2027` | `0x1904` | Tonal metric/diagnostics surfaces (quantized `#182021`) |
| `kBorder` | `#383C45` | `0x39E8` | Compatibility border argument; cards do not paint outlines |
| `kTrack` | `#30343B` | `0x31A7` | Empty gauges and progress dots |
| `kRingTrack` | `#2A2D35` | `0x2966` | Dark outer activity-ring track |
| `kText` | `#F5F5F7` | `0xF7BE` | Primary / hero text |
| `kTextDim` | `#C7CBD1` | `0xC65A` | Diagnostics detail text |
| `kMuted` | `#A1A1AA` | `0xA515` | Secondary text / tile labels |
| `kDim` | `#8E929B` | `0x8C93` | Tertiary tags |
| `kEmerald` | `#30D158` | `0x368B` | STUDY READY, OK, speaker ON |
| `kAmber` | `#F59E0B` | `0xF4E1` | IMPROVE LIGHTING, WAIT, MUTE |
| `kCoral` | `#F55858` | `0xF2CB` | DESK DISTURBANCE, ERR |
| `kSky` | `#38BDF8` | `0x3DFF` | SENSOR WAIT |
| `kOrange` | `#FF9F0A` | `0xFCE1` | OCCLUDED / NEAR |
| `kBlue` | `#60A5FA` | `0x653F` | CALIBRATING |
| `kSlate` | `#94A3B8` | `0x9517` | UNTRAINED (neutral) |

RGB565 tint fills (muted emblem cores, status pills and error badges):
`kTintEmerald #102B1C` (`0x1143`), `kTintAmber #35270D` (`0x3121`),
`kTintCoral #311719` (`0x30A3`), `kTintSky #102A38` (`0x1147`),
`kTintOrange #35220F` (`0x3101`), `kTintBlue #172943` (`0x1148`),
`kTintSlate #202329` (`0x2105`).

Surface separation after RGB565 quantization is subtle but visible against
black: `kCard` is `#101818` (1.17:1 luminance ratio vs `kBg`), and `kTile` is
`#182021` (1.27:1). RGB565 values above are the exact stored pixels; expanded
hex values are shown for the two surfaces to make the separation explicit.

Contrast (WCAG 2.x relative luminance, calculated after RGB565 quantization
and bit-replication back to 8-bit RGB):

| Foreground | Background | Ratio |
|---|---|---:|
| `kText` | `kBg` / `kCard` / `kTile` | 19.60:1 / 16.81:1 / 15.47:1 |
| `kTextDim` | `kTile` | 10.19:1 |
| `kMuted` | `kBg` / `kTile` | 8.37:1 / 6.61:1 |
| `kDim` | `kBg` / `kTile` | 6.71:1 / 5.29:1 |
| Each state accent | Its matching tinted badge | 5.25:1–7.91:1 |
| Each state accent | `kCard` hero surface | 5.60:1–9.09:1 |

Matching accent/tint badge ratios: emerald 7.91:1, amber 7.10:1, coral 5.25:1,
sky 7.21:1, orange 7.57:1, blue 6.00:1, slate 6.26:1. The minimum text or
badge pair is above 4.5:1. Each AI state also has a distinct vector icon and
visible label, so meaning does not depend on hue.

### Typography (1-bpp, ASCII 0x20–0x7E; bold hero hierarchy and quiet secondary copy)

| Font | Source | Size | Bitmap pool | Role |
|---|---|---|---|---|
| `kFontTiny` | Inter SemiBold | 9 px | 592 B | Pills, tile labels/tags, `NEXT WINDOW`, error badge |
| `kFontLabel` | Inter SemiBold | 10 px | 702 B | Diagnostics card names, progress value, footer hints, `UI` |
| `kFontBody` | Inter Regular | 12 px | 825 B | Hero subtitle, splash subtitle |
| `kFontTitle` | Inter Bold | 13 px | 884 B | Wordmark / screen title / logo letter |
| `kFontHero` | Inter Bold | 15 px | 1,206 B | Hero status heading, splash wordmark |
| `kFontMono` | JetBrains Mono Medium | 9 px | 598 B | Diagnostics lines (5 px tabular advance) |
| `kFontValue` | JetBrains Mono Medium | 11 px | 687 B | Live tile values (7 px tabular advance) |

Typography uses a bold 15 px state title, 12 px muted subtitle, prominent
11 px monospaced sensor values, and quieter 9–10 px labels. Font pools total
5,494 B; glyph records (95 × 7 × 8 B) 5,320 B; font headers 112 B.
The generator keeps the targeted `kFontTiny` `'T'` bearing override:
5×7 px, advance 6, `x_off = 1` (ink columns 1..5), avoiding overlap in `MUTE`,
`MOTION`, `NEXT WINDOW`, `AHT21` and `TEMP / RH`. Advance widths, bitmap pools
and glyph counts are unchanged.

### Geometry (240×240 master, adaptive)

- Canvas is `kBg` black. Header occupies `y=0..27`: 16×16 emerald ring emblem, StudySense wordmark, LIVE status dot/label and a right-aligned 48×18 `ON`/`MUTE` pill (radius 9); the active pill uses a low-saturation emerald or amber tint. Footer hints are minimal centered text at baseline `H−9`.
- Main hero squircle: `x=8, y=32, w=W−16, h=78` at 240×240, corner radius 16, no outline. A concentric badge uses a 22 px radius accent ring (5 px stroke), tinted 15 px radius core and centered 20 px vector icon over the dark ring track; bold title and muted subtitle sit to its right.
- `NEXT WINDOW` and `x/5`/`N/A` are drawn directly on black below the hero. Five circular dots are 7 px at 240 px width and scale to 9 px at 320 px; the CALIBRATING in-progress dot blinks at 400 ms.
- 2×2 metric tiles start at `y=141` and `y=184` on 240×240, are 109×38 px with 5 px gaps and 12 px corners. At 320×240 they expand to 149 px columns. Each contains a quiet label/tag, prominent mono value, and 3 px slim rounded gauge.
- Hero, tiles and diagnostics are filled borderless round-rect surfaces: `lcdDrawCard` uses only the fill, never a heavy box outline. Diagnostics use 2×3 `h=51` cards at `y=32, 86, 140` (12 px corners), compact `OK`/`WAIT`/`ERR` pills (32×13, 6 px corners), three 9 px mono lines, then a 240×20 UI state row at `y=196`.
- Splash uses a centered concentric emblem and `StudySense` wordmark on black, a muted subtitle and three accent/track dots. Icon precision is retained: the caution dot has a 1 px gap from the bar, and the lock keyhole remains centered (0 px symmetric offset).
- 320×240 keeps the same vertical layout while the hero, tiles and diagnostics columns expand proportionally. Heights above 240 share extra vertical space between hero and tiles.

---

## 3. Screens and controls

### Screens

1. **Splash** (non-blocking, 1,500 ms): centered concentric emerald emblem and `StudySense` wordmark on black, `Local desk assistant`, and three dots with the active dot advancing every 300 ms (only the 36×9 dot strip is redrawn). Buttons are ignored during the splash; the first resolved AI state after the splash never triggers a boot chime.
2. **Main**:
   - Black header: StudySense wordmark, LIVE dot with a quiet label after the first `DiagnosticsTask` cycle, amber `INIT` dot/label for the first ~2 s, or coral `ERR` if `g_boot_error != 0`; right-side tinted pill shows `ON`/`MUTE`.
   - Hero status card (section 4).
   - Four metric tiles:
     - `LIGHT` — tag `ALS raw`, value = `g_ap3216c_als_raw` counts (`--` before first sample), amber gauge scaled 0..4096 raw counts (UI-only full scale).
     - `MOTION` — tag `mean/peak`, value = `g_motion_mean_delta / g_motion_peak_delta` raw LSB deltas (`--` until `g_motion_valid`), coral gauge scaled 0..400 raw LSB (UI-only full scale). Mean/peak are read from the last completed 2-s window; they are not calibrated physical units.
     - `TEMP / RH` — tag `AHT21`, or coral badge `ERR <g_aht_error_code>` only when `g_aht_error_code != 0`; value = cached validated temperature and RH (`25.3C 56.8%`, `--.-C --.-%` before the first valid CRC-ok sample), sky gauge 0..100 %RH.
     - `PROX` — tag `PS raw <g_ap3216c_ps_raw>` counts (`PS raw --` before first sample), value `NEAR` (orange) / `CLEAR` (emerald) from `g_ap3216c_object_near`, gauge scaled 0..200 raw counts (UI-only full scale).
   - Footer hints: `[KEY0] DIAG  [KEY1] MUTE` (2-button), `[KEY0] PAGE  HOLD: MUTE` (1-button).
3. **Diagnostics** (cards update at 4 Hz, immediately on entry or button event; only changed cards are redrawn):

| Card | Health pill rule | Detail lines (displayed fields) |
|---|---|---|
| AP3216C | WAIT before first probe; ERR if not detected/configured; WAIT before first valid sample; ERR if PS settings/threshold write/threshold match not ok; else OK | `als <als_raw> ps <ps_raw>` / `near <n> ps_ok <ps_valid>` / `thr <low>/<high> ok <thresholds_match>` |
| ICM20608 | WAIT before first probe; ERR if not detected or whoami ≠ 0xAF or not configured; WAIT until IMU sample + first motion window valid; else OK | `id 0x<whoami> mv <motion_valid>` / `n <samples> mean <mean_delta>` / `pk <peak_delta> gap <max_gap_ms>` |
| AHT21 | ERR if `err_code != 0`; WAIT before first probe or before cached valid CRC-ok sample; WAIT if not calibrated; else OK | cached `T RH` (`25.3C RH 56.8%`) / `err <err_code> cal <calibrated>` / `pres <present> vld <sample_valid> crc <crc_ok>` |
| AI | ERR if `trained == 0` or `status == 3`; WAIT if `status == 4` or `prediction > 2`; OK for `status == 2` or (`status == 1` with `window_count > 0`); else WAIT | `trained <t> st <status>` / `pred <pred> win <window_count>` / `n <samples> cyc <inference_cycles>` |
| UART1 | ERR if `uart_errors > 0`; WAIT if not initialized; else OK | `log <log_count>` / `uart_err <uart_errors>` / `init <uart_initialized>` |
| RTOS | ERR if `boot_error != 0`; WAIT until first diagnostics cycle; else OK | `boot <boot_err> heap <free_heap>` / `min <min_heap> ui <ui_hwm>` / `led <led_hwm> diag <diag_count>` |

   - UI state row: `UI` label + `<MAIN|DIAG> mute <0|1> last <event>` with event labels `NONE`, `KEY0:PAGE`, `KEY1:MUTE` (2-button), `KEY:PAGE`, `KEY:MUTE` (1-button).
   - Footer hints: `[KEY0] BACK  [KEY1] MUTE` / `[KEY0] BACK  HOLD: MUTE`.

### Controls

| Hardware | Action | Effect |
|---|---|---|
| 2 buttons (`UI_BUTTON_COUNT_CFG 2`) | Button A (`KEY0`) short press | Toggle Main ↔ Diagnostics |
| | Button B (`KEY1`) short press | Toggle mute |
| 1 button (`UI_BUTTON_COUNT_CFG 1`) | Short press (< 800 ms) | Toggle Main ↔ Diagnostics |
| | Long press (≥ 800 ms, fires once while held) | Toggle mute |
| 0 buttons (Phase 1 unverified) | none | Display-only stub; input helpers are no-ops |

- Debounce: two consecutive identical 33 ms samples (~66 ms); the 800 ms long-press timer starts when the press is debounced.
- Mute state is RAM-only and resets to **unmuted** on every boot; switching screens never changes mute.
- Footer hints change automatically from the capability macros when the button configuration is filled in for Phase 2.

---

## 4. AI state table (priority order, `uiResolveAiView`)

The first matching row wins. `status == 4` (sensor wait) always suppresses any
stale prediction value, replacing the hero with SENSOR WAIT / OCCLUDED.

| Priority | Condition | Hero state | Accent | Icon | Title / subtitle | Progress bar (`NEXT WINDOW`) | Buzzer | Extra LED |
|---|---|---|---|---|---|---|---|---|
| 1 | `g_ai_model_trained == 0` OR `g_ai_status == 3` | UNTRAINED | `#94A3B8` slate | lock | `UNTRAINED` / `No trained model loaded` | 0 filled, `N/A` | silent | off |
| 2a | `status == 4` && `g_ap3216c_object_near == 0` | SENSOR WAIT | `#38BDF8` sky | caution triangle | `SENSOR WAIT` / `Waiting for valid sensors` | 0 filled, `0/5` | silent (cancels any in-flight chime) | 180 on / 180 off |
| 2b | `status == 4` && `g_ap3216c_object_near == 1` | OCCLUDED | `#F97316` orange | eye-slash | `OCCLUDED` / `Clear proximity sensor` | 0 filled, `0/5` | silent (cancels any in-flight chime) | 300 on / 300 off |
| 3a | (`status == 2` OR (`status == 1` && `window_count > 0`)) && `prediction == 0` | STUDY READY | `#10B981` emerald | check-circle | `STUDY READY` / `Good light, desk still` | live `x/5` from `g_ai_samples_collected` (5 right after prediction, then 1..5 while the next window collects) | silent | steady on |
| 3b | same, `prediction == 1` | IMPROVE LIGHTING | `#F59E0B` amber | sun | `IMPROVE LIGHTING` / `Turn on desk lamp` | live `x/5` | single 120 ms chime on entry (3 s cooldown) | 500 on / 500 off |
| 3c | same, `prediction == 2` | DESK DISTURBANCE | `#F55858` coral | pulse waveform | `DESK DISTURBANCE` / `Reduce table vibration` | live `x/5` | double chirp 90/90/90 ms on entry (3 s cooldown) | 80 on / 80 off / 80 on / 560 off |
| 4 | anything else (`status == 0`, first window collecting, or `status == 2` with invalid `prediction > 2`) | CALIBRATING | `#60A5FA` blue | target | `CALIBRATING` / `Measuring environment` | `x/5` from `g_ai_samples_collected`; the next segment (index `x`) blinks every 400 ms while waiting for the next snapshot | silent | 100 on / 900 off |

Preview/mock renders used to validate the 240×240 and 320×240 layouts live
only in the session temp folder (not committed).

### Buzzer rules

- Entry-only detection (kind transition), never repeats while a state persists.
- Cooldown: 3,000 ms since the last triggered chime; transitions suppressed by the cooldown do not replay later.
- No chime for the first resolved state after boot/splash.
- Leaving a warning state cancels an in-flight pattern; toggling mute stops output in the same 33 ms tick.
- Transitions while muted are silent and do not replay on unmute.
- `buzzer_nonblocking`: phase timestamps driven from the 33 ms loop (no delays).
- Phase 2 expects either an active buzzer (GPIO level) or a passive buzzer (PWM frequency/duty computed from `SystemCoreClock` at runtime; the template stops the build with `#error` until implemented).

### Extra LED rules

`PF12` (on-board LED) is owned by `LEDTask` and **excluded**. Dedicated UI
LEDs are `UI_LED_COUNT 0` (none fitted/verified) in Phase 1, so `halLedWrite`
is a stub; patterns are time-based from `now_ms` (wrap-safe modulo) and
written only on change. Distinct patterns per state are listed in the table
above.

### AHT21 glitch handling

`AhtCache` stores the last temperature/RH only when `g_aht_sample_count`
advances **and** `g_aht_sample_valid && g_aht_crc_ok`. The periodic ~100 ms
measurement glitch before each 2 s conversion therefore never blanks or
flickers the tile. Formatting is integer-only signed (`int32_t centi-C`):
`-5.3C` for `-534`, `25.3C` for `2534`, one decimal truncation; when the
truncated whole and tenths digits are both zero the sign is suppressed
(`-5` centi formats as `0.0C`, never `-0.0C`). The `ERR n`
badge is shown only while `g_aht_error_code != 0`; it replaces the `AHT21`
tag on the tile and never erases the last good reading.

### Honest units

- AP3216C values are raw ADC counts, always labelled `ALS raw` / `PS raw`
  (never lux or distance).
- Motion mean/peak are raw LSB deltas per the definitions in
  `include/motion_probe.h`; they are never labelled physical units.
- Gauge full scales (ALS 0..4096, motion mean 0..400, RH 0..100 %, PS 0..200)
  are **UI-only raw bar scales**, not calibrated thresholds or physical ranges.
- `g_ai_*_sum` globals are 5-snapshot sums (never displayed as averages);
  `g_ai_motion_peak_max` is already a maximum and is not relabelled.
- Temperature/RH remain `centi`-units in firmware and are only divided for
  one-decimal display; no floating point or float printf is used anywhere in
  the UI.

---

## 5. Phase 2 pin fill-in table (ALL VALUES TBD — DO NOT GUESS)

Fill in `include/board_ui_pins.h`, implement the pixel backend in
`src/lcd_driver.cpp`, implement `halUiInit()` / button / buzzer / LED helpers
in `src/local_ui.cpp`, remove the Phase 2 `#error`, then set
`UI_PINS_VERIFIED` to `1`.

| Item | `board_ui_pins.h` symbol(s) | Verified HW1.1 value | Status |
|---|---|---|---|
| UI pin verification flag | `UI_PINS_VERIFIED` | must stay `0` until every row below is verified | **0 (Phase 1)** |
| LCD fitted? | `UI_LCD_PRESENT` (derived) | TBD (e.g. 1.8"/2.0"/2.4" panel, controller unknown) | TBD |
| LCD resolution | `UI_LCD_WIDTH`, `UI_LCD_HEIGHT` | default 240×240; layout also supports 320×240 | default |
| LCD controller / driver IC | `UI_LCD_DRIVER_ST7789` (placeholder) | TBD (ST7789 / ILI9341 / GC9A01 / other) | TBD |
| LCD interface & bus pins | (backend in `lcd_driver.cpp`) | TBD (SPI1/SPI2/FSMC, SCLK, MOSI, MISO, DMA) | TBD |
| LCD CS / DC / RST | `UI_LCD_GPIO_PORT`, `UI_LCD_PIN_CS`, `UI_LCD_PIN_DC`, `UI_LCD_PIN_RST` | TBD | TBD |
| LCD backlight pin + polarity | `UI_LCD_PIN_BLK`, `UI_LCD_BLK_ACTIVE_HIGH` | TBD (or not fitted) | TBD |
| LCD SPI clock | `UI_LCD_SPI_HZ` | TBD, computed from runtime `SystemCoreClock` (16 MHz HSI) | TBD |
| Button count | `UI_BUTTON_COUNT_CFG` | TBD: 1 or 2 | TBD |
| Button A (`KEY0`) port / pin / level | `UI_BUTTON_A_PORT`, `UI_BUTTON_A_PIN`, `UI_BUTTON_ACTIVE_LOW` | TBD | TBD |
| Button B (`KEY1`) port / pin / level | `UI_BUTTON_B_PORT`, `UI_BUTTON_B_PIN` | TBD | TBD |
| Button labels (footer hints) | `UI_BUTTON_A_LABEL`, `UI_BUTTON_B_LABEL` | TBD (`KEY0`/`KEY1` placeholders) | TBD |
| Buzzer fitted / type | `UI_BUZZER_TYPE_CFG` | TBD: 0 none, 1 active (GPIO), 2 passive (PWM) | TBD |
| Buzzer port / pin / polarity | `UI_BUZZER_PORT`, `UI_BUZZER_PIN`, `UI_BUZZER_ACTIVE_HIGH` | TBD | TBD |
| Extra UI LED(s) | `UI_LED_COUNT_CFG`, `UI_LED_PORT`, `UI_LED_PIN` | TBD: none verified; `PF12` excluded | TBD |

### Pins claimed elsewhere — NEVER assign to the UI

| Pin / resource | Owner | Usage |
|---|---|---|
| `PF12` | `LEDTask` in `src/main.cpp` | Existing 500 ms heartbeat LED |
| `PF0` / `PF1` | I2C2 in `src/sensor_probe.cpp` | ICM20608 @ 0x68, AP3216C @ 0x1E |
| `PE0` / `PE1` | AHT21 software I2C in `src/aht21_probe.cpp` | AHT21 @ 0x38 |
| `PA9` / `PA10` | USART1 in `src/studysense_logger.cpp` | Diagnostic CSV logger |
| `DWT->CYCCNT` | sensors / AI timing | Must not be touched by the UI |
| SysTick | HAL 1 ms tick + FreeRTOS | Not modified by the UI |

---

## 6. Build, memory and test evidence

Build command (from the repository root):

```powershell
& "C:\Users\amaru\.platformio\penv\Scripts\pio.exe" run -e rt_spark_f407zg
```

Result: **SUCCESS**, zero compiler warnings.

| Metric | Baseline (before UI) | Previous UI revision | Current minimalist UI | Delta vs baseline | Delta vs previous |
|---|---:|---:|---:|---:|---:|
| RAM (`.data` + `.bss`) | 17,284 B | 18,144 B | 18,144 B | **+860 B** | **0 B** |
| Flash (`.isr_vector` + `.text` + `.rodata`) | 20,600 B | 41,372 B | 41,212 B | **+20,612 B** | **−160 B** |

The static RAM increase is `g_ui_state` (648 B), `g_ui_snapshot` (188 B),
`g_ui_aht` (16 B), `g_ui_stack_free_words` (4 B) and `g_ui_handle` (4 B).
Font pools and glyph tables remain read-only Flash assets (`.rodata`).

FreeRTOS heap margin: heap is 16,384 B; the pre-UI firmware reported about
4,096 B free. `LocalUITask` reserves 2,048 B stack + TCB (~92 B on
Cortex-M4F) at creation, leaving an estimated **~1,950 B** free heap.
The exact live values are shown on the Diagnostics `RTOS` card (`heap`,
`min`, `ui`, `led`) and in the ST-LINK watch pane (`g_free_heap_bytes`,
`g_min_ever_free_heap_bytes`, `g_ui_stack_free_words`). `ui` is the words
free on the LocalUI stack. The fresh static maximum is 320 B of the 2,048 B
stack, leaving 1,728 B before context save and interrupts; verify the runtime
high-water mark on hardware and do not raise the stack unless it proves needed.

Host verification (temporary harness outside the repository, real sources
copied verbatim except the unverified pin macros; `UI_PINS_VERIFIED` stays 0):

- Unit tests exercise the real `uiResolveAiView()`, AHT21 cache, integer
  formatting, button debounce/mapping (2-button and 1-button builds), buzzer
  state machine and LED patterns: **650 / 650 checks passed** in each button
  configuration.
- Pixel-accurate 240×240 and 320×240 RGB565 framebuffer renders use the real
  `lcd_driver.cpp`, `ui_text.cpp`, `ui_fonts.cpp`, `ui_theme.h` and
  `local_ui.cpp` drawing routines: splash, all seven AI states, the
  muted/negative-temperature/AHT error edge case and Diagnostics (10 frames
  per size); 0 out-of-bounds draw operations and 0 layout-fit violations.

Assumptions:

- Runtime HCLK remains 16 MHz HSI (no clock configuration change); UI code
  performs no busy waits and uses tick-based delays/animations only.
- `g_ap3216c_sample_count` and `g_aht_sample_count` are monotonic counters
  that advance only on validated samples (as implemented in the sensor tasks);
  wrap-around is harmless for the equality check.
- A 33 ms loop with one 48-word snapshot copy and at most a handful of small
  opaque region redraws fits comfortably even at 16 MHz when real SPI writes
  are added in Phase 2; SPI pixel transfer timing must be derived from
  `SystemCoreClock` and measured on the real panel.
- No BLE/Wi-Fi/network UI is implemented (inside the Phase 1 scope).

### On-board test checklist (run once Phase 2 pins are verified)

1. **Build gate**: filled-in `board_ui_pins.h` with `UI_PINS_VERIFIED 1`
   compiles; `arm-none-eabi-size` shows UI fonts still in `.rodata`; no
   warnings.
2. **Boot**: blocky splash appears for ~1.5 s with three dots advancing every
   300 ms, then Main; no boot chime; boot unmuted (`ON` pill); header shows
   `INIT` for the first ~2 s, then `LIVE`.
3. **AI priority** (verify against ST-LINK watch of `g_ai_*`):
   - `trained == 0` / `status == 3` → slate `UNTRAINED` lock, `N/A`, silent, LED off.
   - Cover AP3216C (proximity `near = 1`, sensor invalid) → orange `OCCLUDED`
     eye-slash, `0/5`, no buzzer, no stale prediction; sensor invalid with
     `near = 0` → sky `SENSOR WAIT` caution triangle, `0/5`, silent.
   - Dim the desk → amber `IMPROVE LIGHTING` sun, single 120 ms chime on entry
     only, slow LED blink; re-entering within 3 s stays silent.
   - Tap/shake the desk → coral `DESK DISTURBANCE` pulse icon, double chirp on
     entry only, LED double-blink.
   - Steady desk in good light → emerald `STUDY READY` check, silent, steady
     LED; live progress shows 5/5 immediately after a prediction then counts
     1..5 for the next window.
   - `CALIBRATING` shows blue accent, `x/5`, and the next segment blinking
     every 400 ms until the snapshot arrives.
4. **Mute**: `KEY1` short (2-button) or `KEY0` hold ≥ 800 ms (1-button) toggles
   `ON` ↔ `MUTE`; an active chirp stops within one 33 ms frame; state changes
   while muted make no sound and do not replay on unmute; reset returns to
   unmuted.
5. **AHT21**: tile holds the last valid `T RH` during the ~100 ms glitch before
   every 2 s measurement (no flicker or blanking); `ERR n` badge appears only
   when `g_aht_error_code != 0`; negative temperatures format like `-5.3C`
   (and `-5` centi prints `0.0C`, never `-0.0C`).
6. **Tiles**: labels read `ALS raw`, `PS raw …`, `mean/peak`, `TEMP / RH`,
   `PROX`; raw counts match globals; `CLEAR`/`NEAR` switches colour + text +
   gauge; missing samples show `--` / `--.-C --.-%`.
7. **Diagnostics**: `KEY0` toggles Main ↔ Diagnostics; six cards show live
   values matching the watch pane; each pill shows the expected
   `OK`/`WAIT`/`ERR` for the six health rules; UI row shows `DIAG mute <0|1>
   last <event>`; only changed cards redraw at 4 Hz; footer shows
   `BACK` / `MUTE` hints.
8. **1-button variant**: build with `UI_BUTTON_COUNT_CFG 1`; short press pages,
   800 ms hold mutes, footer shows `PAGE  HOLD: MUTE`, UI row shows
   `KEY:PAGE` / `KEY:MUTE`.
9. **320×240 variant**: build with `UI_LCD_WIDTH 320`; verify no clipping,
   tile/card columns widen to 150 px, progress segments cap at 18 px, footer
   centred.
10. **RTOS health**: Diagnostics RTOS card shows `boot 0`, healthy
    `heap`/`min`, and `ui` HWM with comfortable free words; no boot error 12;
    all existing sensor/AI/logger behavior and UART CSV output unchanged.
