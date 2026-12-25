"""RC car tests on made-up motion logs. They check the logic, not the accuracy on the real car."""
import numpy as np
import pandas as pd
import pytest

from engine import rc_car
from tools.rc_car import evaluate_runs

COLS = ["ms", "ax", "ay", "az", "gx", "gy", "gz", "lat", "lon", "kmph", "alt_m", "sats", "hdop", "utc", "temp_c"]


def make_log(seed, sec=120, shake=1.0, wheel=0.0, heat=2.0, parked=10):
    """SD-format log: parked, then driving with road noise; wheel = strength of a 12 Hz wheel shake."""
    rng = np.random.default_rng(seed)
    t = np.arange(0, sec, 0.01)
    on = t >= parked
    pace = 1 + 0.3 * np.sin(2 * np.pi * t / 17 + rng.uniform(0, 6))
    road = np.convolve(rng.normal(0, 1, len(t)), np.ones(3) / 3, "same") * shake * pace * on
    az = 9.81 + rng.normal(0, 0.02, len(t)) + road + wheel * np.sin(2 * np.pi * 12 * t) * on
    noise = lambda s: rng.normal(0, 0.02, len(t)) + rng.normal(0, s, len(t)) * on
    df = pd.DataFrame({"ms": (t * 1000).round().astype(int), "ax": noise(.2), "ay": noise(.2), "az": az,
                       "gx": noise(8 * shake), "gy": noise(8 * shake), "gz": noise(8 * shake),
                       "temp_c": 25 + heat / 60 * np.maximum(t - parked, 0)})
    return df.reindex(columns=COLS)


def run(tmp_path, name="run", **kw):
    p = tmp_path / f"{name}.csv"
    make_log(**kw).to_csv(p, index=False)
    return rc_car.windows(rc_car.load_log(p))


@pytest.fixture
def normal(tmp_path):
    return rc_car.learn([run(tmp_path, f"n{i}", seed=i) for i in range(4)])


def test_parked_time_is_not_driving(tmp_path):
    w = run(tmp_path, seed=1, sec=60, parked=20)
    assert w["driving"].sum() == 20


def test_normal_run_continues(tmp_path, normal):
    assert rc_car.assess(run(tmp_path, seed=99), normal)["decision"] == "Continue"


def test_driving_harder_is_normal_if_it_was_learned_as_normal(tmp_path):
    varied = rc_car.learn([run(tmp_path, f"v{i}", seed=i, shake=s) for i, s in enumerate([.8, 1, 1.3])])
    assert rc_car.assess(run(tmp_path, seed=99, shake=1.25), varied)["level"] < 2
    assert rc_car.assess(run(tmp_path, seed=99, shake=1.25, wheel=1.5), varied)["level"] >= 2


def test_wheel_shake_is_flagged_with_a_reason(tmp_path, normal):
    r = rc_car.assess(run(tmp_path, seed=99, wheel=1.5), normal)
    assert r["level"] >= 2
    assert any("8–20 Hz" in e for e in r["evidence"])


def test_overheating_alone_is_one_signal(tmp_path, normal):
    r = rc_car.assess(run(tmp_path, seed=99, heat=12), normal)
    assert r["decision"] == "Inspect Soon"
    assert "Heating rate" in " ".join(r["evidence"])


def test_too_little_driving_is_never_healthy(tmp_path, normal):
    assert rc_car.assess(run(tmp_path, seed=99, sec=30), normal)["decision"] == "DATA UNAVAILABLE"


def test_missing_probe_is_reported_not_assumed_healthy(tmp_path, normal):
    w = run(tmp_path, seed=99)
    w["heating"] = np.nan
    r = rc_car.assess(w, normal)
    assert r["level"] == 0 and "Heating rate: no data, not checked." in r["evidence"]


def test_car_on_its_side_is_not_driving(tmp_path):
    df = make_log(seed=1)
    df["ay"], df["az"] = -df["az"], df["ay"]
    p = tmp_path / "side.csv"
    df.to_csv(p, index=False)
    assert not rc_car.windows(rc_car.load_log(p))["driving"].any()


def test_both_log_formats_give_the_same_result(tmp_path):
    df = make_log(seed=3)
    old = df.rename(columns={v: k for k, v in rc_car.DASHBOARD.items()}).assign(time_s=df["ms"] / 1000)
    a, b = tmp_path / "sd.csv", tmp_path / "dash.csv"
    df.to_csv(a, index=False)
    old[["time_s", *rc_car.DASHBOARD]].to_csv(b, index=False)
    wa, wb = (rc_car.windows(rc_car.load_log(p)) for p in (a, b))
    np.testing.assert_allclose(wa["vibration"], wb["vibration"])


def test_power_cut_mid_line_and_wrong_file(tmp_path):
    p = tmp_path / "cut.csv"
    text = make_log(seed=1, sec=20).to_csv(index=False)
    p.write_text(text[:-40])
    assert len(rc_car.load_log(p)) >= 1998
    p.write_text("a,b\n1,2\n")
    with pytest.raises(ValueError, match="not a car telemetry log"):
        rc_car.load_log(p)


def test_learning_needs_enough_normal_runs(tmp_path):
    with pytest.raises(ValueError, match="normal runs"):
        rc_car.learn([run(tmp_path, seed=1), run(tmp_path, "short", seed=2, sec=20)])


def test_saved_baseline_gives_the_same_decision(tmp_path, normal):
    rc_car.save(normal, tmp_path / "b.json")
    assert rc_car.load(tmp_path / "b.json") == normal


def test_evaluate_never_judges_a_normal_run_against_itself(tmp_path, monkeypatch):
    seen = []
    learn = rc_car.learn
    monkeypatch.setattr(rc_car, "learn", lambda runs: seen.append([id(r) for r in runs]) or learn(runs))
    runs = pd.DataFrame({"file": list("abcd"), "label": ["normal"] * 3 + ["wheel_weight"],
                         "windows": [run(tmp_path, f"e{i}", seed=i, wheel=1.5 * (i == 3)) for i in range(4)]})
    res = evaluate_runs(runs)
    assert all(id(runs["windows"][i]) not in seen[i] for i in range(3)) and len(seen[3]) == 3
    assert res["level"].iloc[3] >= 2
