# Health model: results on synthetic data

**These numbers are for simulated cars only.** They show the model learned the simulation. They are not its accuracy on the real RC car, which has not been measured.

Random forest, 24 trees, 7406 nodes, about 65 KB on the ESP32. Trained on 2400 simulated 30 s runs, tested on 900 others.

| Check | Result |
|---|---|
| Average error of the score | 5.0 points |
| Healthy cars: median score | 98 |
| Healthy cars scored below 80 (false warnings) | 0.0% |
| Serious faults (severity 0.5+) scored below 80 | 100.0% |
| Serious faults given the right name | 100.0% |
| All faults, mild ones included, given the right name | 99.5% |

| Fault | Average error (points) | Right name |
|---|---|---|
| wheel | 6.8 | 99.3% |
| loose | 9.3 | 100.0% |
| drag | 4.6 | 98.7% |
| heat | 4.5 | 100.0% |

Overheating is easy here because its severity is defined by the temperature itself.
