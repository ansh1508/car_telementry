"""RC car health check from the ESP32's SD-card logs.

Usage (from repo root; put the logs in logs/):
  # 1. see what is in a log
  python -m tools.rc_car show logs/log_053.csv

  # 2. learn the car's normal behaviour from healthy runs (2 or more, 5 is better)
  python -m tools.rc_car learn logs/log_060.csv logs/log_061.csv logs/log_062.csv

  # 3. check a new run
  python -m tools.rc_car check logs/log_070.csv

  # 4. measure how often it is right. runs.csv has two columns: file,label
  #    (label = normal, or the fault: wheel_weight, loose_nut, ...)
  python -m tools.rc_car evaluate logs/runs.csv
"""
import argparse
import os
import sys

import pandas as pd

from engine import rc_car

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASELINE = os.path.join(ROOT, "baselines", "rc_car.json")
REPORT = os.path.join(ROOT, "results", "rc_car_report.md")
NORMAL = "normal"


def read(path):
    return rc_car.windows(rc_car.load_log(path))


def show(files):
    for f in files:
        w = read(f)
        d = w[w["driving"].astype(bool)]
        print(f"\n{os.path.basename(f)}: {len(w) * rc_car.WINDOW_SEC / 60:.1f} min logged, "
              f"{len(d) * rc_car.WINDOW_SEC:.0f} s driving")
        if len(d):
            print(d[rc_car.FEATURES].median().round(3).to_string())


def learn(files):
    normal = rc_car.learn([read(f) for f in files])
    os.makedirs(os.path.dirname(BASELINE), exist_ok=True)
    rc_car.save(normal, BASELINE)
    print(f"learned normal from {normal['runs']} runs, {normal['drive_sec'] / 60:.1f} min of driving -> {BASELINE}")
    missing = [f for f in rc_car.FEATURES if f not in normal["ranges"]]
    if missing:
        print("not learned (no data in the logs):", ", ".join(missing))


def check(files):
    if not os.path.exists(BASELINE):
        sys.exit("no normal runs learned yet: run `python -m tools.rc_car learn ...` first")
    normal = rc_car.load(BASELINE)
    for f in files:
        r = rc_car.assess(read(f), normal)
        print(f"\n=== {os.path.basename(f)}: {r['decision']}  ({r['drive_sec']:.0f} s of driving) ===")
        for e in r["evidence"]:
            print(" -", e)
        print("Action:", r["action"])


def evaluate_runs(runs: pd.DataFrame) -> pd.DataFrame:
    """runs: file, label, windows. A normal run is judged only against the other normal runs."""
    normal = runs[runs["label"] == NORMAL]
    rows = []
    for i, run in runs.iterrows():
        learned = rc_car.learn(normal.drop(index=i, errors="ignore")["windows"].tolist())
        r = rc_car.assess(run["windows"], learned)
        rows.append({"file": run["file"], "label": run["label"], "decision": r["decision"], "level": r["level"],
                     "evidence": " ".join(r["evidence"])})
    return pd.DataFrame(rows)


def evaluate(manifest):
    runs = pd.read_csv(manifest)
    if not {"file", "label"} <= set(runs):
        sys.exit(f"{manifest} needs the columns: file,label")
    runs["label"] = runs["label"].str.strip().str.lower()
    folder = os.path.dirname(os.path.abspath(manifest))
    runs["windows"] = [read(os.path.join(folder, f)) for f in runs["file"].str.strip()]
    res = evaluate_runs(runs)
    judged = res[res["level"] >= 0]
    alert = judged["level"] >= 2
    is_normal = judged["label"] == NORMAL
    lines = ["# RC car: real-run results", "",
             "Each normal run is judged against the other normal runs only, so no run is tested on itself.",
             "An alert is Inspect Soon or High Priority.", "",
             f"- Faulty runs detected: {int((alert & ~is_normal).sum())} of {int((~is_normal).sum())}",
             f"- False alerts on normal runs: {int((alert & is_normal).sum())} of {int(is_normal.sum())}",
             f"- Not judged (too little driving): {len(res) - len(judged)}", "",
             "| Run | Actual | Decision | Evidence |", "|---|---|---|---|"]
    lines += [f"| {r.file} | {r.label} | {r.decision} | {r.evidence} |" for r in res.itertuples()]
    os.makedirs(os.path.dirname(REPORT), exist_ok=True)
    with open(REPORT, "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines) + "\n")
    print("\n".join(lines[5:8]))
    print(res[["file", "label", "decision"]].to_string(index=False))
    print(f"report saved {REPORT}")


def main(argv=None):
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")     # °C and ² on a Windows console
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("show", "learn", "check"):
        sub.add_parser(name).add_argument("files", nargs="+")
    sub.add_parser("evaluate").add_argument("manifest")
    a = ap.parse_args(argv)
    try:
        evaluate(a.manifest) if a.cmd == "evaluate" else {"show": show, "learn": learn, "check": check}[a.cmd](a.files)
    except (ValueError, OSError) as e:
        sys.exit(str(e))


if __name__ == "__main__":
    main()
