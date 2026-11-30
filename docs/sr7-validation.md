# SR7 physics validation

The SR7 preset is a published-reference scenario, not a fitted digital twin.
The repository contains no measured SR7 speed, DC power or battery telemetry.
Consequently, no real-car percentage prediction error is claimed.

## Road-load reference

The [UNSW technical seminar, slides 35–36](https://www2.pv.unsw.edu.au/videos/John-Rodriguez-11April2025/slides/John-Rodriguez-The-Realities-of-Vehicle-Integrated-PV.pdf)
lists approximately 2.1 m² frontal area, Cd 0.095, rolling coefficient 0.004,
500 kg curb mass and 4.8 m² of PV modules at about 22% efficiency. The loaded
scenario adds two 80 kg occupants. Air density 1.18 kg/m³, drive efficiency
0.91 and 150 W auxiliary draw remain explicit assumptions. The 2025 Cruiser
storage limit of 55 MJ is treated as usable; it is not a measured usable
capacity or a claim about SR7's earlier record-run battery configuration.

At a steady 82 km/h, on level ground without wind or solar, these inputs
give **2.8373256976 kWh/100 km** of DC demand. `ECM.Storage` checks this
independent numerical reference and verifies that headwind increases demand,
tailwind reduces it, and solar changes the net balance without changing the
road-load demand. The original 1.4 m² frontal-area assumption understated
drag relative to this reference. Parameters are not tuned to make the race
finish or to maximise a strategy's completion rate.

## Battery chronology

The fixed, mapped and gust drive cycles supply energy in time order. Each
ramp interval is at most one second; constant-power cruise uses one interval.
The battery applies spill, depletion and minimum-charge checks at each step.
Reserve-first checks both arrival charge and the current leg's minimum charge
when a candidate can meet its target. Custom backends without storage steps,
including the original segment approximation, use the documented leg average.

Regression tests cover:

- A lossless 100 kg car with 1 Wh stops after 60 m while accelerating at
  0.6 m/s². Regeneration planned later in the leg cannot power that launch.
- A launch and stop with zero net energy still has a reserve dip equal to
  peak kinetic energy divided by pack capacity.
- Regenerating 20 Wh into a full 100 Wh pack spills that energy. A subsequent
  30 Wh demand leaves 70 Wh, rather than incorrectly reusing the spill.
- Sunlight available after an empty-pack stop is not credited.
- A pace whose arrival charge recovers above reserve is rejected when its
  earlier charge dip would cross reserve and a safer tier is available.
- Storage intervals conserve distance, duration, DC energy and solar input;
  inconsistent custom intervals are rejected.
- All three cycle backends conserve stored energy and keep charge within
  0–100% across seeded SR7 hill, weather and policy cases.

`ECM.DriveCycle` separately checks the wheel/DC integrator against closed-form
kinetic-energy, signed-tailwind and regeneration-cap examples, and checks
convergence of the illustrative efficiency-map quadrature. These validate
the equations and implementation, rather than the vehicle's fitted accuracy.

## Reproduce

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DECM_BUILD_PYTHON=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure

build/bin/solar-race --vehicle sr7 --model cycle --weather posterior \
  --rain-multiplier 1 --bwsc-2025-timing --reserve-strategy envelope \
  --reserve-target-pct 15 --reserve-slow-kmh 65 --seed 2025 --trials 500 \
  > sr7-cycle.csv
python3 apps/route-lab/analysis/analyse.py sr7-cycle.csv
```

The [profile comparison](../apps/route-lab/docs/sunswift-profiles.md#model-sensitivity)
records the four-backend synthetic sensitivity run. Standard-library random
draws can differ across toolchains.

## What measurements would establish accuracy

Use timestamped speed, DC battery voltage/current or power, usable pack energy,
SOC, payload, road elevation, irradiance and wind. Estimate road-load and
drivetrain parameters on one set of drives, then report energy, SOC and
depletion errors on separate drives. Do not fit and validate on the same trip.

Remaining idealisations include prescribed accelerations without motor torque
or tyre-force limits; constant per-leg road, weather and irradiance; no
crosswind-yaw calibration; an ideal battery without voltage sag, temperature,
ageing or charge-power taper; aggregate overnight solar; and control holds
with no energy transfer. Usable pack, motor limits and charging data are
needed to replace those assumptions without inventing vehicle specifications.
One-second ramp storage interpolation also introduces a bounded time-resolution
approximation. Browser traces interpolate between recorded leg endpoints and
do not display every simulated acceleration sample.
