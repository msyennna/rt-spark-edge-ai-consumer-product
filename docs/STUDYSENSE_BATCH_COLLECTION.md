# StudySense Stage 4 — supervised batch recording

This is a **convenience wrapper** around the already-tested `ml/capture_studysense_motion_trial.py` and `ml/build_studysense_motion_dataset.py` on `feature/edge-ai`. It is NOT a replacement sensor parser, not a synthetic data generator, and not an ML model. It opens the actual RT-Spark UART on COM3 for every accepted trial.

## Install

From PowerShell in `C:\Users\Yena\rt-spark-edge-ai-consumer-product`:

```powershell
Expand-Archive "$env:USERPROFILE\Downloads\StudySense_Batch_Stage4.zip" -DestinationPath . -Force
.\.venv\Scripts\python.exe -m py_compile ml\collect_studysense_motion_batch.py
```

## First check (NO new trials)

```powershell
.\.venv\Scripts\python.exe ml\collect_studysense_motion_batch.py --split train --session motion_train_session03 --per-class 2 --plan-only
```

The plan should continue IDs from real files already saved on this computer (e.g. `R006`, `L005`, `D006` if your previous 14 trials are present). No serial port opens and no files are written in plan-only mode.

## Record when ready

Use the actual current recording session. If you are still continuing the real session named `motion_train_session03`, use it; if you have genuinely started a different collection session after a break/reset, use a truthful new session ID.

```powershell
.\.venv\Scripts\python.exe ml\collect_studysense_motion_batch.py --split train --session motion_train_session03 --per-class 2
```

The script prompts you to **physically prepare and confirm** each READY, TAPPING, and LOW trial, then asks for a truthful setup note and invokes the existing 23-column live serial collector. Five valid ~2-second sensor windows produce **one** trial. It selects unused trial IDs, never overwrites existing trial files, and rebuilds the dataset after a complete batch.

- Do not repeatedly record the same unchanged physical setup with new names. Recreate/reset the lamp/desk condition each time; photograph actual setups when useful.
- READY and TAPPING can use a matched lamp position so that the motion change, not accidental light differences, explains the class. Vary acceptable lamp positions and tapping intensities across independent trials and document changes.
- Start desk tapping as the TAPPING collector begins and continue throughout all five readings; gently tap the **table**, not the board.
- Mixing lighting positions and trial order across real sessions reduces systematic confounding. The script alternates cycle order while preserving matched READY/TAPPING pairs where possible.
- `--per-class 2` collects **six** physical trials (2 of each class). Set 1–10 per class for manageable sessions, not automated or fabricated trials.
- Close the PlatformIO serial monitor first because only one program can own COM3.
- The `--split test` and `--split final` modes require `--allow-evaluation` and explicit confirmation. These must be genuinely separate held-out sessions. Final trials must use the **frozen trained on-MCU product**, not this untrained placeholder.
- Never commit raw data or setup notes publicly before reviewing them for privacy, provenance, and repository size. Save a backup.

## Limits and targets

The lab minimums for each class are **30 independent training trials**, **10 independently held-out test trials**, and **20 final product trials**. At the time this wrapper was prepared, your successful `build_studysense_motion_dataset.py` output showed 5 READY, 4 LOW, 5 TAPPING (14 training trials). It does **not** make the existing five-sample windows magically independent. To meet the requirement, physical interventions and session separation are necessary.

The training script deliberately refuses to produce a model until it finds >=30 train and >=10 held-out test **physical trials in every class**. Until then, the STM32 inference framework should report `trained=0` and `class_id=255`.
