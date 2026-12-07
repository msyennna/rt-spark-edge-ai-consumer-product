"""Interactive operator-supervised StudySense physical-trial batch collection.

This does not synthesize samples, automate physical actions, or infer ground truth.
Every trial calls the existing verified live-COM3 capture script separately.

Example from the Edge AI repository root:
  .\\.venv\\Scripts\\python.exe ml\\collect_studysense_motion_batch.py --split train --session motion_train_session03 --per-class 2

For planning without COM3 or any writes, add --plan-only.
"""
from __future__ import annotations

import argparse
from collections import Counter
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
CAPTURE = ROOT / "ml" / "capture_studysense_motion_trial.py"
BUILDER = ROOT / "ml" / "build_studysense_motion_dataset.py"
RAW = ROOT / "data" / "trials_motion_raw"
PREFIX = {"READY": "R", "LOW": "L", "TAPPING": "D"}
LABEL = {
    "READY": "STUDY_READY",
    "LOW": "IMPROVE_LIGHTING",
    "TAPPING": "DESK_DISTURBANCE",
}
FILE_RE = re.compile(r"^([RLD])(\d+)_((?:READY)|(?:LOW)|(?:TAPPING))\.csv$", re.I)
SESSION_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_-]{0,79}$")


def next_trial_numbers() -> dict[str, int]:
    """Assign new IDs from existing recorded CSV filenames across all splits."""
    next_ids = {key: 1 for key in PREFIX}
    inverse = {p: c for c, p in PREFIX.items()}
    if RAW.is_dir():
        for path in RAW.rglob("*.csv"):
            match = FILE_RE.fullmatch(path.name)
            if not match:
                continue  # The dataset builder will validate all CSV filenames.
            prefix, number, condition = match.groups()
            actual_condition = inverse.get(prefix.upper())
            if actual_condition == condition.upper():
                next_ids[actual_condition] = max(next_ids[actual_condition], int(number) + 1)
    return next_ids


def existing_trial_counts(split: str) -> Counter:
    out: Counter = Counter()
    folder = RAW / split
    if folder.is_dir():
        for f in folder.rglob("*.csv"):
            m = FILE_RE.fullmatch(f.name)
            if m:
                p, _, condition = m.groups()
                if PREFIX.get(condition.upper()) == p.upper():
                    out[condition.upper()] += 1
    return out


def plan(per_class: int) -> list[str]:
    """A paired still/tap test followed by low light; rotate next cycle order."""
    operations: list[str] = []
    for index in range(per_class):
        operations.extend(
            ["READY", "TAPPING", "LOW"] if index % 2 == 0
            else ["LOW", "READY", "TAPPING"]
        )
    return operations


def protocol(condition: str) -> str:
    if condition == "READY":
        return ("LAMP ON: set a genuine study-light position. Desk completely STILL. "
                "Remove the paper marker. For a matched pair, leave lamp/board in place until TAPPING.")
    if condition == "TAPPING":
        return ("LAMP ON, preferably same position as preceding READY. "
                "Start gently tapping TABLE BESIDE the board immediately after confirming, "
                "and continue during all five displayed sensor windows. Never hit the electronics.")
    return ("LAMP OFF / genuine lower-light setup, desk STILL; allow light to settle. "
            "Do not block the sensor with paper. If taking another LOW trial, "
            "physically reset/recreate the condition first.")


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Record a small, supervised batch of independent physical StudySense trials."
    )
    parser.add_argument("--split", choices=["train", "test", "final"], default="train")
    parser.add_argument("--session", required=True, help="Real collection session ID; never rename a session to fabricate independence.")
    parser.add_argument("--per-class", type=int, default=2, help="1-10 physical trials of EACH class, default 2 (six trials total)")
    parser.add_argument("--port", default="COM3")
    parser.add_argument("--plan-only", action="store_true", help="Print proposed trials without collecting or writing anything")
    parser.add_argument("--allow-evaluation", action="store_true", help="Explicitly enable test/final splits, which must be held out")
    args = parser.parse_args()
    if not SESSION_RE.fullmatch(args.session):
        parser.error("--session: 1-80 ASCII letters/digits/_/-, beginning with a letter or digit")
    if not 1 <= args.per_class <= 10:
        parser.error("--per-class must be between 1 and 10")
    if args.split != "train" and not args.plan_only and not args.allow_evaluation:
        parser.error("held-out test/final recording requires --allow-evaluation; do NOT train on these splits")
    for other in ("train", "test", "final"):
        if other != args.split and (RAW / other / args.session).is_dir():
            parser.error(f"session {args.session!r} already exists in split {other!r}; do not mix splits")
    if not CAPTURE.is_file():
        parser.error(f"existing proven capture script not found: {CAPTURE}")
    if not BUILDER.is_file():
        parser.error(f"existing dataset builder not found: {BUILDER}")

    next_ids = next_trial_numbers()
    sequence = plan(args.per_class)
    counts = existing_trial_counts(args.split)
    print("\nStudySense supervised physical trials (REAL STM32 COM3 recordings only)")
    print(f"Split: {args.split} | Session: {args.session} | Port: {args.port}")
    print("Current CSV file counts:", ", ".join(f"{LABEL[c]}={counts[c]}" for c in PREFIX))
    print("Planned order (same-position READY/TAPPING pair where possible):")
    for n, condition in enumerate(sequence, 1):
        print(f"  {n:2d}. {PREFIX[condition]}{next_ids[condition]:03d}  {LABEL[condition]}")
        next_ids[condition] += 1
    if args.plan_only:
        print("\nPLAN ONLY: no serial port opened, no files created.")
        return
    if args.split != "train":
        print("\nCAUTION: Held-out test must be a genuine separate session; freeze choices before evaluating.")
        print("Final product trials belong AFTER trained on-MCU inference is deployed and frozen.")
        if input("Type EVALUATE to continue, or anything else to stop: ").strip() != "EVALUATE":
            print("Stopped without capturing data.")
            return

    # Generate again: planning above must not consume the IDs.
    next_ids = next_trial_numbers()
    completed = 0
    print("\nEvery trial REQUIRES a physical re-preparation. Changing a filename is not independent evidence.")
    print("Enter honest setup notes; avoid personal information that you would not want in a public repository.")
    for index, condition in enumerate(sequence, 1):
        trial_id = f"{PREFIX[condition]}{next_ids[condition]:03d}"
        print(f"\n--- Physical trial {index}/{len(sequence)}: {trial_id} [{LABEL[condition]}] ---")
        print(protocol(condition))
        try:
            while True:
                answer = input(f"AFTER preparing this physical condition, type {condition} to start, or Q to quit: ").strip().upper()
                if answer in ("Q", "QUIT"):
                    print("Stopped. Already saved trial files remain on disk.")
                    if completed:
                        print(f"Run: {sys.executable} {BUILDER}  to rebuild your dataset.")
                    return
                if answer == condition:
                    break
                print("No recording started; confirmation must match the condition exactly.")
            note = ""
            while len(note) < 5:
                note = input("Brief truthful setup note (e.g., lamp location and what you reset): ").strip()
                if len(note) < 5:
                    print("Please describe the actual physical setup in a few words.")
            command = [sys.executable, str(CAPTURE), "--split", args.split,
                       "--session", args.session, "--condition", condition,
                       "--trial", trial_id, "--setup-note", note, "--port", args.port]
            print("Starting the EXISTING live UART collector; capture must pass all sensor checks...", flush=True)
            result = subprocess.run(command, check=False)
        except KeyboardInterrupt:
            print("\nInterrupted. Any previously completed raw trial files remain intact.")
            return
        if result.returncode != 0:
            print(f"\nCollector exited with code {result.returncode}. Batch stopped; failed trial is NOT counted.")
            print("Do not invent data or relabel earlier trials. Correct the problem and rerun if needed.")
            return
        completed += 1
        next_ids[condition] += 1
        print(f"Completed {completed}/{len(sequence)} verified collector calls (one physical trial each).")

    print("\nRebuilding features from actual raw files...")
    result = subprocess.run([sys.executable, str(BUILDER)], check=False)
    if result.returncode:
        sys.exit("Dataset builder reported an issue; raw captures remain saved. Inspect its error.")
    print(f"\nBATCH COMPLETE: {completed} separately operator-prepared trials captured.")
    print("The recorder can verify sensor data, NOT physical independence or label truth.")
    print("Do not count as final product trials until the finished trained STM32 model is frozen.")


if __name__ == "__main__":
    main()
