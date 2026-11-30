#include "ecm/lab.hpp"

#include <cmath>
#include <stdexcept>

using namespace ecm::lab;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void near(double actual, double expected, const char* message) {
    check(std::abs(actual - expected) < 1e-8, message);
}

const std::array route{Leg{1, "Finish", 1.0, 0.0, 0.0, 72.0}};
const std::array weather{Weather{0.0, 0.0, 1.0, 0.0}};

Config inertial_car() {
    Config config;
    config.vehicle = {.Cd = 0.0, .m = 100.0, .Crr = 0.0, .X = 0.0};
    config.drivetrain = {1.0, 1.0, 1e9};
    config.capacity_wh = 100.0;
    config.parked_clear_sky_wh_m2 = 0.0;
    config.energy_model = route_energy_model("cycle");
    return config;
}

void launch_must_precede_regeneration() {
    auto config = inertial_car();
    config.start_soc = .01;  // 1 Wh, versus 5.56 Wh needed to reach 20 m/s.
    const auto result = simulate(route, weather, config, Policy::steady);
    check(!result.completed, "future braking cannot power the initial launch");
    near(result.finish_soc, 0.0, "launch stops with an empty battery");
    // Kinetic work = ma * distance. 3,600 J / (100 kg * 0.6 m/s²) = 60 m.
    near(result.distance_km, .060, "depletion distance agrees with kinetic energy");
    near(result.demand_wh, 1.0, "only energy before depletion is counted");
}

void reserve_sees_the_temporary_dip() {
    auto config = inertial_car();
    config.start_soc = .10;
    config.reserve_soc = .08;
    const auto result = simulate(route, weather, config, Policy::steady);
    check(result.completed && result.reserve_breached, "reserve includes the acceleration dip");
    near(result.finish_soc, .10, "lossless stop returns kinetic energy");
    near(result.min_soc, (10.0 - .5 * 100.0 * 20.0 * 20.0 / 3600.0) / 100.0,
         "minimum charge agrees with the peak kinetic energy");
}

ecm_cont::RouteEnergy two_steps(double first_demand, double second_demand, double second_solar = 0.0) {
    ecm_cont::RouteEnergy energy{2.0, first_demand + second_demand, second_solar, ecm::EnergyBreakdown{}};
    for (int i = 0; i < 2; ++i) {
        ecm_cont::DriveCycleEnergy step;
        step.seconds = 1.0;
        step.distance_m = 500.0;
        step.traction_wh = i == 0 ? first_demand : second_demand;
        step.solar_wh = i == 0 ? 0.0 : second_solar;
        step.recovered_wh = std::max(0.0, -step.traction_wh);
        energy.components->traction_wh += step.traction_wh;
        energy.components->recovered_wh += step.recovered_wh;
        energy.storage_steps.push_back(step);
    }
    return energy;
}

void discarded_energy_cannot_be_spent_later() {
    auto config = inertial_car();
    config.start_soc = 1.0;
    config.energy_model = [](const auto&, const auto&, const auto&, const auto&) {
        return two_steps(-20.0, 30.0);
    };
    const auto result = simulate(route, weather, config, Policy::steady);
    check(result.completed, "full-pack regeneration case completes");
    near(result.spilled_wh, 20.0, "regeneration at a full pack is discarded");
    near(result.finish_soc, .70, "later demand cannot reuse discarded energy");
    near(result.finish_soc * config.capacity_wh,
         config.capacity_wh + result.solar_wh - result.demand_wh - result.spilled_wh,
         "time-ordered storage conserves energy");
}

void later_sunlight_cannot_rescue_depletion() {
    auto config = inertial_car();
    config.start_soc = .1;
    config.energy_model = [](const auto&, const auto&, const auto&, const auto&) {
        return two_steps(30.0, 0.0, 50.0);
    };
    const auto result = simulate(route, weather, config, Policy::steady);
    check(!result.completed, "a net-generating leg can still deplete before sunlight arrives");
    near(result.solar_wh, 0.0, "unreached sunlight is not credited");
    near(result.distance_km, .5 / 3.0, "depletion uses the interval where it occurs");
}

void reserve_controller_checks_within_leg_charge() {
    auto config = inertial_car();
    config.start_soc = 1.0;
    config.reserve_soc = .15;
    config.energy_model = [](const ecm_cont::RouteInput& input, const auto&, const auto&, const auto&) {
        const double draw = input.road.cruise_speed_mps * 3.6;
        return two_steps(draw, -draw);
    };
    auto uncapped = route;
    uncapped[0].pace_cap_kmh = 120.0;
    const auto result = simulate(uncapped, weather, config, Policy::reserve_first, [](const LegObservation& leg) {
        near(leg.cruise_kmh, 85.0, "reserve controller rejects a fast pace with an intra-leg reserve dip");
    });
    check(result.completed && !result.reserve_breached, "medium tier preserves reserve before later recovery");
}

void rejects_inconsistent_storage_steps() {
    auto config = inertial_car();
    config.energy_model = [](const auto&, const auto&, const auto&, const auto&) {
        auto energy = two_steps(1.0, 1.0);
        energy.demand_wh = 0.0;
        return energy;
    };
    try {
        (void)simulate(route, weather, config, Policy::steady);
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("inconsistent step totals accepted");
}

void sr7_reference_and_weather_sensitivity() {
    const auto config = vehicle_config("sr7");
    // Independent steady-road reference: UNSW seminar, slides 35–36.
    const ecm_cont::RouteInput flat{{100000.0, 82.0 / 3.6, 82.0 / 3.6, 82.0 / 3.6, 0.0, 0.0}, 0.0};
    const auto base = config.energy_model(flat, config.vehicle, config.drivetrain, config.array);
    near(base.demand_wh, 2837.3256975810497, "SR7 steady-road reference is 2.8373 kWh per 100 km");
    auto windy = flat;
    windy.road.headwind_mps = 5.0;
    const auto headwind = config.energy_model(windy, config.vehicle, config.drivetrain, config.array);
    check(headwind.demand_wh > base.demand_wh, "headwind increases SR7 DC demand");
    windy.road.headwind_mps = -5.0;
    check(config.energy_model(windy, config.vehicle, config.drivetrain, config.array).demand_wh < base.demand_wh,
          "tailwind reduces SR7 DC demand");
    auto sunny = flat;
    sunny.irradiance_w_m2 = 1000.0;
    const auto solar = config.energy_model(sunny, config.vehicle, config.drivetrain, config.array);
    near(solar.demand_wh, base.demand_wh, "sunlight does not change road-load demand");
    near(solar.solar_wh, 4.8 * .22 * .92 * 1000.0 * 100.0 / 82.0,
         "SR7 solar collection matches the published area and efficiency");

    const std::array hills{Leg{1, "Crest", 10.0, 2.0, 700.0, 90.0},
                           Leg{1, "Valley", 10.0, -2.0, 700.0, 90.0}};
    std::mt19937_64 random(2025);
    for (const auto model : {"cycle", "mapped", "gust"}) {
        auto scenario = config;
        scenario.start_soc = .95;
        scenario.energy_model = route_energy_model(model);
        for (int draw = 0; draw < 10; ++draw) {
            const auto conditions = draw_weather(hills, random);
            for (const auto policy : policies) {
                const auto result = simulate(hills, conditions, scenario, policy);
                check(result.min_soc >= 0.0 && result.min_soc <= result.finish_soc && result.finish_soc <= 1.0,
                      "all SR7 cycle variants keep physically bounded battery states");
                near(result.finish_soc * scenario.capacity_wh,
                     scenario.start_soc * scenario.capacity_wh + result.solar_wh - result.demand_wh - result.spilled_wh,
                     "SR7 energy is conserved across weather draws and speed policies");
            }
        }
    }
}
}  // namespace

int main() {
    launch_must_precede_regeneration();
    reserve_sees_the_temporary_dip();
    discarded_energy_cannot_be_spent_later();
    later_sunlight_cannot_rescue_depletion();
    reserve_controller_checks_within_leg_charge();
    rejects_inconsistent_storage_steps();
    sr7_reference_and_weather_sensitivity();
}
