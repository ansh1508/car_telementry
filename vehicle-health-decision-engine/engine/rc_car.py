"""Health decision for the RC car, from its ESP32 motion logs.

The main engine needs OBD signals and about 17 minutes of driving to learn. An RC run is 3-5 minutes
of motion and temperature, so this module works on 2-second windows instead, with the same decisions
and persistence ratios:

  100 Hz log -> 2 s windows -> keep the windows where the car is driving
  -> compare each with the range of this car's normal runs -> share of driving that is outside it
  -> decision + evidence
"""
import json

import numpy as np
import pandas as pd

from .config import ACTIONS, DECISIONS, EMERGING_RATIO, PERSIST_RATIO

WINDOW_SEC = 2.0
MOVING = 0.15           # m/s2; a parked car reads about 0.02
MAX_TILT = 60           # degrees; a car on its side or roof is not driving (same limit as the dashboard)
MIN_DRIVE_SEC = 30      # less driving than this = DATA UNAVAILABLE
MIN_NORMAL_RUNS = 2
NORMAL_TOP = 0.95       # the top of the normal range: 95% of normal driving is below it
TEMP_LOOKBACK = 30      # windows (1 min) over which the heating rate is measured

# The frequency shares describe how the car shakes rather than how hard, so a car that is simply
# driven faster is not mistaken for a faulty one as easily.
BANDS = {"low": (1, 8), "mid": (8, 20), "high": (20, 50)}

# Features grouped into signals. One fault moves several features of a group at once, so a group
# counts as one piece of evidence. Only high values count: the pattern shares add up to 1, so any change
# in pattern raises at least one of them, and that one names the new shaking.
SIGNALS = {
    "shaking":     {"label": "Vibration strength", "features": ["vibration", "rotation"]},
    "pattern":     {"label": "Vibration pattern", "features": ["low", "mid", "high"]},
    "temperature": {"label": "Heating rate", "features": ["heating"]},
}
DESCRIBE = {
    "vibration": ("vibration", "m/s²"), "rotation": ("body rotation", "°/s"),
    "low": ("share of slow shaking (1–8 Hz)", ""), "mid": ("share of medium shaking (8–20 Hz)", ""),
    "high": ("share of fast shaking (20–50 Hz)", ""), "heating": ("heating rate", "°C/min"),
}
FEATURES = [f for s in SIGNALS.values() for f in s["features"]]

# column names in the SD-card log and in the dashboard's older CSV download
SD = {"ax": "ax", "ay": "ay", "az": "az", "gx": "gx", "gy": "gy", "gz": "gz"}
DASHBOARD = {"ax_ms2": "ax", "ay_ms2": "ay", "az_ms2": "az", "gx_dps": "gx", "gy_dps": "gy", "gz_dps": "gz"}


def load_log(path) -> pd.DataFrame:
    """Read an SD-card log (log_001.csv) or a dashboard recording. Returns t (s), ax..gz, temp."""
    raw = pd.read_csv(path, encoding_errors="replace", on_bad_lines="skip", low_memory=False)
    if "ms" in raw and set(SD) <= set(raw):
        names, t = SD, pd.to_numeric(raw["ms"], errors="coerce") / 1000
    elif "time_s" in raw and set(DASHBOARD) <= set(raw):
        names, t = DASHBOARD, pd.to_numeric(raw["time_s"], errors="coerce")
    else:
        raise ValueError(f"{path}: not a car telemetry log (columns: {', '.join(map(str, raw.columns[:6]))})")
    df = pd.DataFrame({new: pd.to_numeric(raw[old], errors="coerce") for old, new in names.items()})
    df.insert(0, "t", t)
    df["temp"] = pd.to_numeric(raw["temp_c"], errors="coerce") if "temp_c" in raw else np.nan
    # switching the car off can cut the last line short
    df = df.dropna(subset=["t", *names.values()])
    return df.sort_values("t").reset_index(drop=True)


def windows(df: pd.DataFrame) -> pd.DataFrame:
    """One row of features per 2 s window, with a `driving` flag."""
    if len(df) < 2:
        return pd.DataFrame(columns=["t", *FEATURES, "driving"])
    dt = float(df["t"].diff().median())
    need = int(0.9 * WINDOW_SEC / dt)
    rows = []
    for k, w in df.groupby(((df["t"] - df["t"].iloc[0]) // WINDOW_SEC).astype(int)):
        if len(w) < need:          # dropped samples would distort the frequencies
            continue
        acc = w[["ax", "ay", "az"]].to_numpy()
        # |a| does not depend on which way round the sensor is mounted
        a = np.linalg.norm(acc, axis=1)
        a = a - a.mean()
        power = np.abs(np.fft.rfft(a * np.hanning(len(a)))) ** 2
        freq = np.fft.rfftfreq(len(a), dt)
        bands = {b: power[(freq >= lo) & (freq < hi)].sum() for b, (lo, hi) in BANDS.items()}
        total = sum(bands.values()) or 1.0
        gravity = acc.mean(axis=0)
        tilt = np.degrees(np.arccos(np.clip(gravity[2] / (np.linalg.norm(gravity) or 1.0), -1, 1)))
        vib = a.std()
        rows.append({"t": k * WINDOW_SEC, "vibration": vib,
                     "rotation": np.sqrt((w[["gx", "gy", "gz"]].std(ddof=0) ** 2).sum()),
                     **{b: p / total for b, p in bands.items()},
                     "temp": w["temp"].mean(), "driving": bool(vib > MOVING and tilt < MAX_TILT)})
    out = pd.DataFrame(rows, columns=["t", *[f for f in FEATURES if f != "heating"], "temp", "driving"])
    minutes = out["t"].diff(TEMP_LOOKBACK) / 60
    out["heating"] = out["temp"].diff(TEMP_LOOKBACK) / minutes
    return out


def _driving(run: pd.DataFrame) -> pd.DataFrame:
    return run[run["driving"].astype(bool)]


def learn(runs: list) -> dict:
    """Learn this car's normal range from healthy runs (each the output of `windows`)."""
    driven = [d for d in map(_driving, runs) if len(d) * WINDOW_SEC >= MIN_DRIVE_SEC]
    if len(driven) < MIN_NORMAL_RUNS:
        raise ValueError(f"need at least {MIN_NORMAL_RUNS} normal runs with {MIN_DRIVE_SEC}+ s of driving each, "
                         f"got {len(driven)}")
    ranges = {}
    for f in FEATURES:
        # the widest normal run sets the limit: averaging would flag the faster half of normal driving
        have = [d[f] for d in driven if d[f].notna().any()]
        if len(have) >= MIN_NORMAL_RUNS:
            ranges[f] = {"high": float(max(x.quantile(NORMAL_TOP) for x in have)),
                         "typical": float(np.mean([x.median() for x in have]))}
    return {"runs": len(driven), "drive_sec": float(sum(map(len, driven)) * WINDOW_SEC), "ranges": ranges}


def assess(run: pd.DataFrame, normal: dict) -> dict:
    """Decision for one run (the output of `windows`) against the learned normal."""
    d = _driving(run)
    drive_sec = len(d) * WINDOW_SEC
    if drive_sec < MIN_DRIVE_SEC:
        return _result(-1, drive_sec, {}, [f"Only {drive_sec:.0f} s of driving in this log; "
                                           f"at least {MIN_DRIVE_SEC} s is needed."])
    ratios, evidence = {}, []
    for name, spec in SIGNALS.items():
        best = None
        for f in spec["features"]:
            r = normal["ranges"].get(f)
            x = d[f].dropna()
            if r is None or len(x) * WINDOW_SEC < MIN_DRIVE_SEC:
                continue
            share = float((x > r["high"]).mean())
            if best is None or share > best[0]:
                best = (share, f, float(x.median()), r["typical"])
        if best is None:
            evidence.append(f"{spec['label']}: no data, not checked.")
            continue
        share, f, now, typical = best
        ratios[name] = round(share, 3)
        if share >= EMERGING_RATIO:
            what, unit = DESCRIBE[f]
            values = f"{now:.0%}, normally {typical:.0%}" if not unit else f"{now:.2f} {unit}, normally {typical:.2f}"
            state = "persistent" if share >= PERSIST_RATIO else "emerging"
            evidence.append(f"{what[0].upper()}{what[1:]} above this car's normal range for {share:.0%} "
                            f"of the drive ({values}); {state}.")
    persistent = sum(r >= PERSIST_RATIO for r in ratios.values())
    emerging = any(r >= EMERGING_RATIO for r in ratios.values())
    level = 3 if persistent >= 2 else 2 if persistent == 1 else 1 if emerging else 0
    if level == 0:
        evidence.insert(0, "Everything checked is within this car's normal range.")
    return _result(level, drive_sec, ratios, evidence)


def _result(level, drive_sec, ratios, evidence):
    return {"decision": DECISIONS[level], "level": level, "drive_sec": drive_sec,
            "outside_normal": ratios, "evidence": evidence, "action": ACTIONS[level]}


def save(normal: dict, path):
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(normal, fh, indent=2)


def load(path) -> dict:
    with open(path, encoding="utf-8") as fh:
        return json.load(fh)
