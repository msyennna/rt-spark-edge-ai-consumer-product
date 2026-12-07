# StudySense Edge-AI Verification Evidence and Teammate Handoff

## 1. Frozen Model and Firmware Reference

- **Firmware repository / branch / commit:** `rt-spark-studysense-logger`, branch `feature/studysense-logger`, commit `edc475d` (deployed model commit `5272780`).
- **Host ML repository / branch:** `rt-spark-edge-ai-consumer-product`, branch `feature/edge-ai` (evidence commit `0505f21`).
- **Target hardware / build:** STM32F407ZGT6 (`black_f407zg`, PlatformIO env `rt_spark_f407zg`, `stm32cube` + FreeRTOS, ST-Link, COM3 at 115200 baud, runtime HCLK = `16,000,000 Hz`).
- **Frozen `models/studysense_motion_tree.joblib` SHA-256:** `4AE4D1BAF2D1E692F26214AFC247B81C950E2BA46C74501CCFE81A22256496C6`
- **Frozen `include/studysense_model_generated.h` SHA-256:** `2141E6ED7EA7B2CA1564BB169693F30430216F301C59F8F54948007AF4A9D6E2`
- **Class ID mapping:** `0 = STUDY_READY`, `1 = IMPROVE_LIGHTING`, `2 = DESK_DISTURBANCE`, `255 = invalid/untrained`.
- **Model features (five consecutive 2-second snapshots = one 10-second physical trial):** `als_mean`, `motion_mean_delta_mean`, `motion_peak_delta_max`, `temperature_c`, `humidity_pct`.

## 2. Dataset Summary and Physical Trial Independence Audit

Dataset artifact: `data/studysense_motion_windows.csv` (`181` physical trials, `0` session leakage across splits).

| Split | Sessions | Collection Dates (UTC) | STUDY_READY | IMPROVE_LIGHTING | DESK_DISTURBANCE | Total |
| --- | ---: | --- | ---: | ---: | ---: | ---: |
| `train` | 9 | 2026-11-04, 2026-11-25 | 30 | 30 | 30 | 90 |
| `test` | 2 | 2026-11-25 | 11 | 10 | 10 | 31 |
| `final` | 4 | 2026-12-07 | 20 | 20 | 20 | 60 |
| **Total** | **15** | **3 dates** | **61** | **60** | **60** | **181** |

- **Independence audit:** Session-level separation is strictly enforced (`0` shared sessions across `train`, `test`, and `final`). Across all 181 raw trial `setup_note` entries, 50 notes referenced an unchanged/same setup: 25 were `TAPPING` trials that intentionally kept the preceding `READY` lamp position per the matched-pair protocol while adding continuous desk tapping, and 25 were `READY`/`LOW` trials (20 `train`, 2 `test`: `L034`, `L037`; 3 `final`: `L044`, `R049`, `L052`) where the operator did not physically change the setup between repeats. Because the collector verifies sensor stream validity rather than physical reset, those 25 non-tapping repeats are recorded honestly as a dataset limitation.

## 3. Model Evaluation (Held-Out Test and Frozen Final Product Trials)

### Held-Out Test Split (31 trials, pre-freeze)

- **Combined model (`als_mean`, motion, environment):** Accuracy `0.839`, macro P/R/F1 `0.86 / 0.85 / 0.84`.
- **Baselines:** Light-only `0.645`, Motion-only `0.613`.
- **Feature importances:** `motion_mean_delta_mean` `0.413`, `als_mean` `0.388`, `motion_peak_delta_max` `0.121`, `temperature_c` `0.078`, `humidity_pct` `0.0`.
- **Test confusion matrix (rows true / cols pred: `STUDY_READY`, `IMPROVE_LIGHTING`, `DESK_DISTURBANCE`):**
  `[[7, 4, 0], [0, 10, 0], [1, 0, 9]]`

### Final Product Trials (60 trials, frozen `edc475d`, zero tuning)

- **Overall:** Accuracy `0.883` (`53 / 60`), macro P/R/F1 `0.89 / 0.88 / 0.88`, `float32`-vs-`float64` parity `60 / 60`.

| Class | Precision | Recall | F1 | Support | Confusion Row (`READY`, `LIGHTING`, `DISTURBANCE`) |
| --- | ---: | ---: | ---: | ---: | --- |
| `STUDY_READY` | 0.88 | 0.75 | 0.81 | 20 | `[15, 5, 0]` |
| `IMPROVE_LIGHTING` | 0.79 | 0.95 | 0.86 | 20 | `[1, 19, 0]` |
| `DESK_DISTURBANCE` | 1.00 | 0.95 | 0.97 | 20 | `[1, 0, 19]` |

- **Error analysis (7 misclassified final trials):**
  - 5 `STUDY_READY` trials (`R044`, `R045`, `R047`, `R057`, `R058`; `als_mean` `167.4` to `990.8`) were predicted as `IMPROVE_LIGHTING` because `motion_peak_delta_max` (`276` to `300`) fell below tree Node 4 (`<= 312.0`).
  - 1 `IMPROVE_LIGHTING` trial (`L048`, `als_mean = 34.4`) sat `0.4` counts above Node 1 (`<= 34.0`).
  - 1 `DESK_DISTURBANCE` trial (`D041`, `motion_mean_delta_mean = 169.8`) fell below Node 0 (`<= 189.3`) because tapping began partway through the 5-window trial.

## 4. On-Board STM32 Verification (Latency, Parity, Faults, Soak, Memory)

- **On-board latency and parity (`data/mcu_validation/mcu_timing_20261125_131006.csv`, `n = 50` windows, `16 MHz` HCLK, `DWT->CYCCNT`):**
  - MCU-vs-Python prediction parity: `50 / 50`.
  - Cycles: min `196`, median `284.0`, mean `285.46`, p95 `476.75`, max `479`.
  - Inference time: min `12.25 us`, **median `17.75 us`**, mean `17.84 us`, **p95 `29.80 us`**, max `29.94 us`.
  - Sampling-to-response delay: 5 consecutive 2-second snapshots (`10 s` nominal aggregation window) plus `< 30 us` on-MCU inference.
- **Live class verification (`data/mcu_validation/live_gt_20261207_*.txt`):** All 3 classes (`0`, `1`, `2`) verified live on COM3. Window `508` in `live_gt_20261207_READY_v2.txt` also reproduced the Node 4 still-desk misclassification live (`last_als_sum = 23379`, `last_peak = 284` -> `class_id = 1`).
- **Controlled fault rejection (`data/mcu_validation/live_fault_20261207_NEAR_v2.txt`):** Covering the AP3216C drove `ps_raw` to `166` to `428` (above firmware high hysteresis threshold `120`), setting `near = 1`. Inference paused with `status = 4, collecting = 0` (`windows` held at `516`) instead of classifying occluded readings, and recovered cleanly (`near = 0, boot_error = 0`) upon uncovering.
- **Continuous offline soak test (`data/mcu_validation/soak_15min_20261207.txt`):** `15.54 min` continuous MCU uptime (`932.5 s`, `467` CSV rows, `94` unique inference windows) with no network dependency, satisfying both the 15-minute continuous run and 5-minute offline inference requirements. Observed `0` resets, `0` timing anomalies, `0` `boot_error`, `0` invalid sensor flags, `0` sequence gaps, `0` failed motion reads, max IMU polling gap `21 ms`, and `0 / 94` false alerts under steady dark/still `IMPROVE_LIGHTING` operation (`17.75` to `17.94 us` latency).
- **Compiled footprint and live FreeRTOS diagnostics (`firmware.elf`, `data/mcu_validation/rtos_memory_diag_20261207.txt`):**
  - Flash (`text + data`): `21,008 bytes` (`text = 20,864`, `data = 144`, ~2.0% of 1 MB Flash).
  - Static RAM (`data + bss`): `18,832 bytes` (`data = 144`, `bss = 18,688`, includes `16,384-byte` FreeRTOS heap).
  - Live ST-LINK/OpenOCD readback (`g_diag_count = 5659`, ~3.14 h uptime): `g_boot_error = 0`, `g_free_heap_bytes = 4,096`, `g_min_ever_free_heap_bytes = 4,096` (`12,288 / 16,384 bytes` allocated, 25.0% margin), `g_led_stack_free_words = 167 / 192` (`25 words` / `100 bytes` peak).

## 5. FreeRTOS Task Summary (Frozen `edc475d`, `src/main.cpp`)

| Task | Stack (words) | Priority | Role / Notes |
| --- | ---: | ---: | --- |
| `LED` | 192 | 2 | Heartbeat toggle (`GPIOF` pin 12, 500 ms `vTaskDelayUntil`); HWM tracked (`167` words free) |
| `Health` | 192 | 1 | HAL tick heartbeat (`1000 ms` `vTaskDelayUntil`) |
| `Diagnostics` | 256 | 1 | Updates FreeRTOS heap and `LED` HWM globals (`2000 ms` `vTaskDelayUntil`) |
| `SensorProbe` | 384 | 1 | AP3216C optical/proximity acquisition |
| `AHT21` | 384 | 1 | AHT21 temperature/humidity acquisition with CRC check |
| `SS_Log` | 384 | 1 | 23-column CSV and `# AI_STATUS` UART1 logger (`2000 ms` `vTaskDelayUntil`) |
| `Motion` | 384 | 2 | Fast (~50 Hz) ICM20608 motion window sampler |
| `SS_AI` | 512 | 1 | Aggregates 5 valid 2 s snapshots and executes `studysense_ml::Predict()` (`2000 ms` `vTaskDelayUntil`) |

Stack overflow checking (`configCHECK_FOR_STACK_OVERFLOW = 2`) and malloc failure hooks (`configUSE_MALLOC_FAILED_HOOK = 1`) are enabled globally.

## 6. Known Limitations and Two Test-Supported Improvements

1. **Remove environmental features from the classifier and clean ambient-light overlap:** In the frozen tree, 6 `IMPROVE_LIGHTING` training trials with `als_mean > 34` led to splits on `temperature_c <= 34.576 C` (Node 3, making `STUDY_READY` unreachable if board temperature exceeds `34.576 C`) and `motion_peak_delta_max <= 312.0` (Node 4, causing 5 of 7 final errors and 2 of 5 test errors on still, well-lit desks). Restricting the classifier to `als_mean` and motion features under consistent ambient-light calibration would eliminate these failure modes.
2. **Expand RTOS task-stack telemetry and sensor synchronization:** Store `TaskHandle_t` and expose stack high-water marks for all scheduled tasks (currently only `LEDTask` is queried in `DiagnosticsTask`), and pass synchronized sensor frames through FreeRTOS queues/mutexes rather than asynchronous global polling.

## 7. Teammate Handoff Contract (`feature/local-ui` Integration)

The UI workstream can consume live on-device inference state directly from `src/studysense_inference.cpp` (via `include/studysense_inference.h`) inside a brief critical section (`taskENTER_CRITICAL()` / `taskEXIT_CRITICAL()`), matching `src/studysense_logger.cpp`:

- `g_ai_model_trained` (`uint32_t`): `1` when trained model is active, `0` otherwise.
- `g_ai_status` (`uint32_t`): `0` = init, `1` = collecting snapshots, `2` = valid prediction ready, `3` = invalid/untrained class, `4` = invalid or stale sensor snapshot rejected (e.g., `near = 1`).
- `g_ai_prediction` (`uint32_t`): `0 = STUDY_READY`, `1 = IMPROVE_LIGHTING`, `2 = DESK_DISTURBANCE`, `255 = invalid/untrained`.
- `g_ai_samples_collected` (`uint32_t`), `g_ai_window_count` (`uint32_t`), `g_ai_inference_cycles` (`uint32_t`).

Remaining team integration items outside the Edge-AI workstream: local UI outputs (LCD/LED/buzzer), at least one user input control (button), integrated module diagnostic UI, and a final verification pass on the merged firmware.
