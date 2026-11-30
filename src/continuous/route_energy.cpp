#include "ecm_cont/route_energy.hpp"

#include "detail/energy_inputs.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace ecm_cont {
namespace {

template <class Evaluate>
RouteEnergy chronological_energy(std::span<const SpeedInterval> profile, const Evaluate& evaluate) {
    RouteEnergy result{0.0, 0.0, 0.0, ecm::EnergyBreakdown{}};
    for (const auto& interval : profile) {
        const double panels = interval.initial_speed_mps == interval.final_speed_mps
            ? 1.0 : std::ceil(interval.seconds);
        if (panels > 1'000'000.0) {
            throw std::invalid_argument("route ramp requests more than one million storage steps");
        }
        const auto count = static_cast<std::size_t>(panels);
        for (std::size_t i = 0; i < count; ++i) {
            auto step = interval;
            step.seconds /= count;
            step.initial_speed_mps = std::lerp(interval.initial_speed_mps, interval.final_speed_mps,
                                              static_cast<double>(i) / count);
            step.final_speed_mps = std::lerp(interval.initial_speed_mps, interval.final_speed_mps,
                                            static_cast<double>(i + 1) / count);
            const auto energy = evaluate(step);
            result.seconds += energy.seconds;
            result.demand_wh += energy.traction_wh + energy.auxiliary_wh;
            result.solar_wh += energy.solar_wh;
            auto& parts = *result.components;
            parts.drag_wh += energy.drag_wh;
            parts.rolling_wh += energy.rolling_wh;
            parts.climb_wh += energy.climb_wh;
            parts.kinetic_wh += energy.kinetic_wh;
            parts.traction_wh += energy.traction_wh;
            parts.auxiliary_wh += energy.auxiliary_wh;
            parts.recovered_wh += energy.recovered_wh;
            result.storage_steps.push_back(energy);
        }
    }
    const auto& parts = *result.components;
    for (const double value : {result.seconds, result.demand_wh, result.solar_wh, parts.drag_wh,
                              parts.rolling_wh, parts.climb_wh, parts.kinetic_wh, parts.traction_wh,
                              parts.auxiliary_wh, parts.recovered_wh}) {
        if (!std::isfinite(value)) throw std::overflow_error("route energy totals exceed numeric range");
    }
    return result;
}

}  // namespace

std::vector<SpeedInterval> route_speed_profile(const RouteInput& input, RampRates rates) {
    const auto& road = input.road;
    using ecm::detail::nonnegative;
    using ecm::detail::positive;
    if (!positive(road.distance_m) || !positive(road.cruise_speed_mps) ||
        !nonnegative(road.entry_speed_mps) || !nonnegative(road.exit_speed_mps) ||
        !positive(rates.acceleration_mps2) || !positive(rates.braking_mps2) ||
        !std::isfinite(road.grade) || !std::isfinite(road.headwind_mps) || !nonnegative(input.irradiance_w_m2)) {
        throw std::invalid_argument("invalid route, irradiance or ramp rates");
    }
    const auto ramp_seconds = [rates](double from, double to) {
        return to >= from ? (to - from) / rates.acceleration_mps2
                          : (from - to) / rates.braking_mps2;
    };
    const auto ramp_distance = [&](double from, double to) {
        return ramp_seconds(from, to) * std::midpoint(from, to);
    };
    const double entry = road.entry_speed_mps;
    const double exit = road.exit_speed_mps;
    const double length = road.distance_m;
    const double tolerance = 1e-12 * length;
    if (ramp_distance(entry, exit) - length > tolerance) {
        throw std::invalid_argument("leg is too short for its entry and exit speeds");
    }

    double cruise = road.cruise_speed_mps;
    if (ramp_distance(entry, cruise) + ramp_distance(cruise, exit) - length > tolerance) {
        const double acceleration = rates.acceleration_mps2;
        const double braking = rates.braking_mps2;
        const double divisor = 1.0 / acceleration + 1.0 / braking;
        if (!std::isfinite(divisor) || divisor <= 0.0) {
            throw std::overflow_error("ramp rates exceed double precision range");
        }
        if (cruise >= std::max(entry, exit)) {
            const double peak_squared = (2.0 * length + entry * entry / acceleration + exit * exit / braking) / divisor;
            if (!std::isfinite(peak_squared)) {
                throw std::overflow_error("peak speed exceeds double precision range");
            }
            cruise = std::max(std::max(entry, exit), std::sqrt(peak_squared));
        } else if (cruise <= std::min(entry, exit)) {
            const double trough_squared = (entry * entry / braking + exit * exit / acceleration - 2.0 * length) / divisor;
            if (!std::isfinite(trough_squared)) {
                throw std::overflow_error("trough speed exceeds double precision range");
            }
            cruise = std::min(std::min(entry, exit), std::sqrt(std::max(0.0, trough_squared)));
        }
    }
    const double remaining = length - ramp_distance(entry, cruise) - ramp_distance(cruise, exit);
    if (!std::isfinite(remaining) || remaining < -tolerance || (remaining > tolerance && cruise <= 0.0)) {
        throw std::overflow_error("cannot construct a finite route speed profile");
    }

    std::vector<SpeedInterval> intervals;
    intervals.reserve(3);
    const auto append = [&](double seconds, double start, double finish) {
        if (!std::isfinite(seconds)) {
            throw std::overflow_error("route duration exceeds double precision range");
        }
        if (seconds > 0.0) {
            intervals.push_back({seconds, start, finish, road.grade, road.headwind_mps, input.irradiance_w_m2});
        }
    };
    append(ramp_seconds(entry, cruise), entry, cruise);
    if (remaining > tolerance) {
        append(remaining / cruise, cruise, cruise);
    }
    append(ramp_seconds(cruise, exit), cruise, exit);
    if (intervals.empty()) {
        throw std::overflow_error("route duration is too small to represent");
    }
    return intervals;
}

RouteEnergy segment_route_energy(const RouteInput& input, const ecm::VehicleParams& vehicle,
                                  const ecm::Drivetrain& drivetrain, const ecm::SolarArray& array) {
    const auto energy = ecm::drive_energy(vehicle, input.road, drivetrain);
    return {energy.seconds, energy.demand_wh(), ecm::solar_energy_wh(array, input.irradiance_w_m2, energy.seconds),
            energy.breakdown()};
}

RouteEnergy cycle_route_energy(const RouteInput& input, const ecm::VehicleParams& vehicle,
                                const ecm::Drivetrain& drivetrain, const ecm::SolarArray& array, RampRates rates) {
    const auto profile = route_speed_profile(input, rates);
    return chronological_energy(profile, [&](const SpeedInterval& step) {
        return drive_cycle(vehicle, std::span{&step, 1}, drivetrain, array);
    });
}

RouteEnergy mapped_route_energy(const RouteInput& input, const ecm::VehicleParams& vehicle,
                                 const ecm::Drivetrain& drivetrain, const ecm::SolarArray& array,
                                 const ecm::EfficiencyMap& map, RampRates rates, double max_speed_step_mps) {
    const auto profile = route_speed_profile(input, rates);
    return chronological_energy(profile, [&](const SpeedInterval& step) {
        return drive_cycle_mapped(vehicle, std::span{&step, 1}, drivetrain, map, max_speed_step_mps, array);
    });
}

RouteEnergy gust_route_energy(const RouteInput& input, const ecm::VehicleParams& vehicle,
                             const ecm::Drivetrain& drivetrain, const ecm::SolarArray& array,
                             const ecm::EfficiencyMap& map, double gust_sd_mps, RampRates rates,
                             double max_speed_step_mps) {
    if (!ecm::detail::nonnegative(gust_sd_mps)) {
        throw std::invalid_argument("gust standard deviation must be nonnegative and finite");
    }

    const auto profile = route_speed_profile(input, rates);
    return chronological_energy(profile, [&](SpeedInterval step) {
        const auto evaluate = [&] {
            return drive_cycle_mapped(vehicle, std::span{&step, 1}, drivetrain, map, max_speed_step_mps, array);
        };
        auto result = evaluate();
        if (gust_sd_mps == 0.0) return result;
        // Apply drivetrain losses and regeneration caps before averaging.
        const double offset = std::sqrt(3.0) * gust_sd_mps;
        step.headwind_mps = input.road.headwind_mps - offset;
        const auto low = evaluate();
        step.headwind_mps = input.road.headwind_mps + offset;
        const auto high = evaluate();
        const auto average = [](double lo, double mean, double hi) {
            return lo / 6.0 + mean * (2.0 / 3.0) + hi / 6.0;
        };
        result.drag_wh = average(low.drag_wh, result.drag_wh, high.drag_wh);
        result.wheel_wh = average(low.wheel_wh, result.wheel_wh, high.wheel_wh);
        result.traction_wh = average(low.traction_wh, result.traction_wh, high.traction_wh);
        result.recovered_wh = average(low.recovered_wh, result.recovered_wh, high.recovered_wh);
        return result;
    });
}

}  // namespace ecm_cont
