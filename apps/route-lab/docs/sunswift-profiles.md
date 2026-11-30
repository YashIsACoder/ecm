# Sunswift scenarios

| Input | SR7 · 2025 Cruiser | SR8 · provisional |
| --- | ---: | ---: |
| Effective driving mass | 660 kg | 850 kg |
| Drag coefficient / frontal area | 0.095 / ~2.10 m² | 0.18 / 1.55 m² |
| Rolling coefficient / effective wheel radius | ~0.004 / 0.27 m | 0.007 / 0.31 m |
| Auxiliary draw | 150 W | 250 W |
| Default battery capacity | 55 MJ (about 15.28 kWh) | 45 kWh |
| Initial charge | 100% | 95% |
| External overnight charging | 1.5 kW battery-side default | — |
| Fixed motoring / regeneration efficiency | 0.91 / 0.60 | 0.91 / 0.62 |
| Regenerative power cap | 2.5 kW | 4.0 kW |
| PV area / efficiency / system factor | 4.8 m² / 0.22 / 0.92 | 4.5 m² / 0.23 / 0.92 |

The SR7 driving mass treats UNSW's published 500 kg as the vehicle mass and
adds two 80 kg ballasted occupants. The UNSW-hosted technical presentation (slides 35–36) gives an approximate
2.1 m² frontal area, 0.095 drag coefficient and 0.004 rolling coefficient,
and describes 4.8 m² of PV modules at roughly 22% efficiency. These are
published reference inputs rather than measured telemetry for the loaded
2025 race configuration. The wheel radius, auxiliary draw, fixed drivetrain
efficiencies and battery-side charger power remain scenario assumptions.
SR7 defaults to the fixed-efficiency drive cycle. Mapped and gust modes use
an explicitly illustrative motor map; they are sensitivity cases, not a
calibrated SR7 powertrain.
[UNSW SR7 race profile](https://www.unsw.edu.au/newsroom/news/2025/08/Sunswift-Bridgestone-World-Solar-Challenge-2025) ·
[UNSW-hosted PV seminar](https://www2.pv.unsw.edu.au/videos/John-Rodriguez-11April2025/slides/John-Rodriguez-The-Realities-of-Vehicle-Integrated-PV.pdf)

The 55 MJ cap is the 2025 Cruiser nominal storage limit. The default
assumes the full nominal capacity is usable. Use `--pack-kwh` or
`Config::capacity_wh` to model a smaller usable window. The rulebook
allows external charging between driving days. After crediting parked
solar, the model takes at most the smaller of the remaining pack capacity
and charger power times parked hours. A pack depleted on a leg ends the
trial. [2025 BWSC regulations, §§2.5–2.8 and 3.19](https://worldsolarchallenge.org/files/3297_2025_bwsc_regulations_release_v20_published_28_october_2024.pdf)

All numerical SR8 inputs are provisional. UNSW describes SR8 as a
solar, battery and hydrogen fuel-cell design. This scenario covers
battery and solar only. [UNSW Sunswift project](https://www.unsw.edu.au/challeng/vertically-integrated-projects/explore-vertically-integrated-projects/sunswift-racing)

## Physics check

At 82 km/h on a flat road without headwind or solar, the SR7 fixed-efficiency
inputs imply 2.84 kWh per 100 km of DC demand. This comes from wheel work
against aerodynamic drag and rolling resistance, divided by motoring
efficiency, plus 150 W of auxiliaries over the drive time. The gust-aware
mode integrates wind load around the forecast headwind.
[Route estimator equations](../../../docs/route-models.md)

Battery updates follow each cycle's acceleration, cruise and braking order.
Capacity spill, empty-pack stops and the minimum charge are evaluated within
the leg. A net-positive-energy leg can still be impossible if the pack runs
out before its later regeneration. See the [physics validation](../../../docs/sr7-validation.md)
for analytic cases and remaining limits. Matching observed race traces still
requires measured usable pack, road load, drivetrain and weather inputs.

## Model sensitivity

All four models ran the same 500 August-prior draws with seed 2025, timed
stages and a 15% reserve target for the energy envelope. This compares
finish counts from the recorded lab configuration.

| Estimator | Steady | Push | Reserve-first |
| --- | ---: | ---: | ---: |
| Segment | 197 | 30 | 482 |
| Cycle | 194 | 29 | 483 |
| Mapped | 220 | 34 | 484 |
| Gust-aware | 210 | 30 | 485 |

These are synthetic-scenario outputs after the SR7 road-load and chronological
storage corrections, reproduced with Apple Clang 17. They are not measured
SR7 finish probabilities. The larger reference frontal area increases drag;
parameters were not tuned to maximise completion rates. [Reproduction commands](../README.md)
