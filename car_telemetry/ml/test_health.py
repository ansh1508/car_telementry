"""Checks that the ESP32's C++ health code gives the same answers as Python. Needs gcc.

    python ml/test_health.py
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import train_health as th

ROOT = Path(__file__).resolve().parent.parent
MAIN = """
#include <stdio.h>
#include "health.h"
int main(int c, char **v) {
  static float w[HEALTH_N][6]; float t[2], f[HEALTH_FEATURES], s[HEALTH_FAULTS];
  FILE *in = fopen(v[1], "rb");
  while (fread(w, sizeof w, 1, in) == 1 && fread(t, sizeof t, 1, in) == 1) {
    healthFeatures(w, t[0], t[1], f); healthPredict(f, s);
    for (int i = 0; i < HEALTH_FEATURES; i++) printf("%.6g ", f[i]);
    for (int i = 0; i < HEALTH_FAULTS; i++) printf("%.6g ", s[i]);
    puts("");
  }
  return 0;
}"""


def main():
    rng = np.random.default_rng(3)
    captured = []
    original = th.features

    def spy(s, temp, heating):
        captured.append((s.astype(np.float32), temp, heating))
        return original(s, temp, heating)
    th.features = spy
    for fault in [None, *th.FAULTS]:
        for _ in range(4):
            th.simulate_run(rng, fault, rng.uniform(0.2, 1))
    expect = np.array([original(*c) for c in captured])
    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        (d / "t.c").write_text(MAIN)
        with open(d / "in.bin", "wb") as fh:
            for s, temp, heating in captured:
                fh.write(s.tobytes() + np.array([temp, heating], np.float32).tobytes())
        subprocess.run(["gcc", "-O1", "-std=gnu99", "-D_USE_MATH_DEFINES", f"-I{ROOT}", str(d / "t.c"), "-o", str(d / "t.exe"), "-lm"], check=True)
        out = subprocess.run([str(d / "t.exe"), str(d / "in.bin")], capture_output=True, text=True, check=True).stdout
    got = np.array([[float(x) for x in line.split()] for line in out.splitlines()])
    nf = len(th.FEATURES)
    assert len(got) == len(expect)
    err = np.abs(got[:, :nf] - expect) / (np.abs(expect) + 0.01)
    assert err.max() < 0.01, f"features differ by {err.max():.2%} ({th.FEATURES[int(err.max(0).argmax())]})"
    sev = got[:, nf:]
    assert ((sev >= 0) & (sev <= 1)).all()
    by_run = sev.reshape(-1, th.WINDOWS_PER_RUN, 4).mean(1)
    print(f"OK: {len(got)} windows, largest feature difference {err.max():.3%}")
    for i, fault in enumerate([None, *th.FAULTS]):
        print(f"  {fault or 'healthy':8} scores", th.score(by_run[i * 4:i * 4 + 4]).round().astype(int))


if __name__ == "__main__":
    main()
