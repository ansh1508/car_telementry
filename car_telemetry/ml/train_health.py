"""Train the vehicle health model on SYNTHETIC data and export it for the ESP32.

    python ml/train_health.py        writes health_model.h and ml/health_report.md

There are no labelled runs of the real car yet, so this simulates an RC car: a healthy one, and one
with each of four faults at a severity from 0 to 1. A random forest learns to estimate the four
severities from a 2 s window of motion and temperature. Health score = 100 x (1 - worst severity).
The same forest then runs on the ESP32 (health.h), so the dashboard, app and buzzer agree.

The results say how well the model learned the simulation, NOT how accurate it is on a real car.
"""
from pathlib import Path

import numpy as np
from sklearn.ensemble import RandomForestRegressor

HERE = Path(__file__).resolve().parent
HZ, N = 100, 200                     # 2 s windows at the ESP32's sample rate
G = 9.80665
FEATURES = ["vibration", "rotation", "low", "mid", "high", "crest", "tone", "temp", "heating"]
FAULTS = ["wheel", "loose", "drag", "heat"]
NO_PROBE = (30.0, 0.0)               # temp, heating used when the probe is missing (same in health.h)
BANDS = ((1, 8), (8, 20), (20, 50))
WINDOWS_PER_RUN = 15                 # 30 s of driving
HANN = np.hanning(N)
FREQ = np.arange(N // 2 + 1) * HZ / N


def features(s, temp, heating):
    """s = (200, 6): acceleration m/s2, rotation deg/s. health.h must match this line for line."""
    a = np.linalg.norm(s[:, :3], axis=1)
    a = a - a.mean()
    vib = a.std()
    power = np.abs(np.fft.rfft(a * HANN)) ** 2
    power[(FREQ < 1) | (FREQ >= 50)] = 0
    total = power.sum() + 1e-9
    bands = [power[(FREQ >= lo) & (FREQ < hi)].sum() / total for lo, hi in BANDS]
    return [vib, np.sqrt((s[:, 3:].std(axis=0) ** 2).sum()), *bands,
            np.abs(a).max() / (vib + 1e-6), power.max() / total, temp, heating]


def noise(rng, lo, hi, rms):
    """Random vibration between two frequencies."""
    spec = np.fft.rfft(rng.normal(size=N))
    spec[(FREQ < lo) | (FREQ > hi)] = 0
    x = np.fft.irfft(spec, N)
    return x * rms / (x.std() + 1e-9)


def simulate_run(rng, fault, severity):
    """One 30 s drive of one car. Returns feature rows; every run has its own car, surface and weather."""
    t = np.arange(N) / HZ
    rough, motor_noise = rng.uniform(0.15, 0.9), rng.uniform(0.05, 0.4)
    gyro_gain, ambient, mount = rng.uniform(4, 14), rng.uniform(12, 38), rng.uniform(-0.15, 0.15, 2)
    sev = dict.fromkeys(FAULTS, 0.0)
    if fault:
        sev[fault] = severity
    heating0 = rng.uniform(0, 4) + 10 * sev["drag"] + 5 * sev["heat"]
    temp0 = ambient + rng.uniform(0, 10) + 10 * sev["drag"]
    if fault == "heat":
        temp0 = 50 + 35 * severity + rng.normal(0, 1.5)
    probe = rng.random() > 0.2       # some cars have no working temperature probe
    rows = []
    for w in range(WINDOWS_PER_RUN):
        v = rng.uniform(0.25, 1.0)   # throttle
        f_wheel = 2 + 11 * v         # wheel turns per second
        acc = np.zeros((N, 3))
        acc[:, 0] = G * mount[0] + noise(rng, 0.5, 4, 0.5 * v)
        acc[:, 1] = G * mount[1] + noise(rng, 0.5, 4, 0.5 * v)
        acc[:, 2] = G + noise(rng, 1, 25, rough * v) + noise(rng, 20, 49, motor_noise * v)
        for _ in range(rng.poisson(0.4)):  # bumps happen to healthy cars too
            i = rng.integers(0, N - 12)
            acc[i:i + 12, 2] += rng.uniform(1, 5) * v * np.exp(-np.arange(12) / 3) * np.cos(np.arange(12))
        phase = rng.uniform(0, 6.28)
        tone = (0.08 + 3.0 * sev["wheel"]) * v ** 1.5
        acc[:, 2] += tone * np.sin(2 * np.pi * f_wheel * t + phase)
        acc[:, 1] += 0.5 * tone * np.cos(2 * np.pi * f_wheel * t + phase)
        for _ in range(rng.poisson(14 * sev["loose"] * (0.4 + v))):  # a loose part rattles: sharp hits that ring
            i, k = rng.integers(0, N - 15), np.arange(15)
            hit = rng.uniform(2, 7) * (0.4 + sev["loose"]) * np.exp(-k / 4) * np.sin(2 * np.pi * rng.uniform(25, 45) / HZ * k)
            acc[i:i + 15] += hit[:, None] * rng.normal(0.6, 0.3, 3)
        if sev["drag"]:              # a dragging car surges and cogs at low speed
            acc[:, 0] += noise(rng, 1, 6, 1.6 * sev["drag"])
            acc[:, 2] += noise(rng, 1, 7, 1.2 * sev["drag"])
        acc += rng.normal(0, 0.03, (N, 3))
        gyro = np.stack([noise(rng, 0.5, 15, gyro_gain * rough * v + 14 * sev["wheel"] * v + 8 * sev["loose"]) for _ in range(3)], 1)
        s = np.hstack([np.clip(acc, -4 * G, 4 * G), np.clip(gyro, -500, 500)])
        temp = temp0 + heating0 * w * 2 / 60 + rng.normal(0, 0.1)
        rows.append(features(s, *((temp, heating0 + rng.normal(0, 0.5)) if probe else NO_PROBE)))
    target = [sev[f] for f in FAULTS]
    if not probe and fault == "heat":
        target[3] = 0.0              # nobody can see heat without the probe
    return rows, target


def make(rng, runs):
    X, Y, kind = [], [], []
    for r in range(runs):
        fault = [None, None, *FAULTS][r % 6]
        rows, target = simulate_run(rng, fault, rng.uniform(0.15, 1.0))
        X.append(rows), Y.append(target), kind.append(fault)
    return np.array(X, dtype=np.float32), np.array(Y), kind


def score(sev):
    return 100 * (1 - np.max(sev, axis=-1))


def export(model, path):
    feat, thr, right, leaves = [], [], [], []
    roots = []
    for est in model.estimators_:
        tr, base = est.tree_, len(feat)
        roots.append(base)
        for i in range(tr.node_count):
            if tr.children_left[i] < 0:
                feat.append(-1), thr.append(0.0), right.append(len(leaves))
                leaves.append(np.clip(np.round(tr.value[i][:, 0] * 255), 0, 255).astype(int))
            else:
                assert tr.children_left[i] == i + 1  # sklearn stores the left child next
                feat.append(int(tr.feature[i])), thr.append(float(tr.threshold[i])), right.append(base + int(tr.children_right[i]))
    assert len(feat) < 65536

    def arr(kind, name, vals):
        lines = [",".join(vals[i:i + 24]) for i in range(0, len(vals), 24)]
        return f"static const {kind} {name}[] = {{\n" + ",\n".join(lines) + "};\n"
    path.write_text(
        "// Generated by ml/train_health.py from SYNTHETIC data. Do not edit.\n#pragma once\n#include <stdint.h>\n"
        f"#define HM_TREES {len(roots)}\n" + arr("uint16_t", "HM_ROOT", [str(r) for r in roots])
        + arr("int8_t", "HM_FEAT", [str(f) for f in feat])
        + arr("float", "HM_THR", [(lambda s: s if "." in s or "e" in s else s + ".0")(f"{np.float32(t):.7g}") + "f" for t in thr])
        + arr("uint16_t", "HM_RIGHT", [str(r) for r in right])
        + arr("uint8_t", "HM_LEAF", [",".join(map(str, l)) for l in leaves]), encoding="utf-8")
    return len(feat), len(feat) * 7 + len(leaves) * 4


def main():
    rng = np.random.default_rng(7)
    X, Y, _ = make(rng, 2400)
    Xt, Yt, kind = make(np.random.default_rng(99), 900)  # different simulated cars
    model = RandomForestRegressor(24, max_depth=8, min_samples_leaf=25, max_features=0.6, random_state=0, n_jobs=-1)
    model.fit(X.reshape(-1, len(FEATURES)), np.repeat(Y, WINDOWS_PER_RUN, axis=0))
    nodes, size = export(model, HERE.parent / "health_model.h")

    run = model.predict(Xt.reshape(-1, len(FEATURES))).reshape(len(Xt), WINDOWS_PER_RUN, 4).mean(axis=1)
    got, want = score(run), score(Yt)
    healthy = np.array([k is None for k in kind])
    visible = Yt.max(axis=1) > 0
    named = np.array([run[i].argmax() == Yt[i].argmax() for i in range(len(Yt))])
    serious = Yt.max(axis=1) >= 0.5
    lines = ["# Health model: results on synthetic data", "",
             "**These numbers are for simulated cars only.** They show the model learned the simulation. "
             "They are not its accuracy on the real RC car, which has not been measured.", "",
             f"Random forest, {model.n_estimators} trees, {nodes} nodes, about {size / 1024:.0f} KB on the ESP32. "
             f"Trained on 2400 simulated 30 s runs, tested on 900 others.", "",
             "| Check | Result |", "|---|---|",
             f"| Average error of the score | {np.abs(got - want).mean():.1f} points |",
             f"| Healthy cars: median score | {np.median(got[healthy]):.0f} |",
             f"| Healthy cars scored below 80 (false warnings) | {(got[healthy] < 80).mean():.1%} |",
             f"| Serious faults (severity 0.5+) scored below 80 | {(got[serious] < 80).mean():.1%} |",
             f"| Serious faults given the right name | {named[serious].mean():.1%} |",
             f"| All faults, mild ones included, given the right name | {named[visible].mean():.1%} |", "",
             "| Fault | Average error (points) | Right name |", "|---|---|---|"]
    for j, f in enumerate(FAULTS):
        m = np.array([k == f for k in kind]) & visible
        lines.append(f"| {f} | {np.abs(got - want)[m].mean():.1f} | {named[m].mean():.1%} |")
    lines += ["", "Overheating is easy here because its severity is defined by the temperature itself."]
    (HERE / "health_report.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
