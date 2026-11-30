#pragma once

#include "ecm_cont/route_energy.hpp"

#include <algorithm>

namespace ecm::lab::detail {

struct StorageUse {
    double stored_wh;
    double min_wh;
    double spilled_wh = 0.0;
    double distance_m = 0.0;
    bool depleted = false;
    ecm_cont::RouteEnergy used{0.0, 0.0, 0.0};
};

// Apply energy in time order, so energy spilled earlier cannot be spent later,
// and regeneration after an empty-pack stop cannot rescue an unfinished leg.
inline StorageUse use_storage(const ecm_cont::RouteEnergy& energy, double distance_m,
                              double initial_wh, double capacity_wh) {
    StorageUse result{initial_wh, initial_wh};
    if (energy.components) result.used.components = ecm::EnergyBreakdown{};
    const auto consume = [&](double seconds, double distance, double demand, double solar,
                             std::optional<ecm::EnergyBreakdown> parts) {
        const double net = demand - solar;
        result.depleted = net > result.stored_wh;
        const double fraction = result.depleted ? result.stored_wh / net : 1.0;
        result.used.seconds += seconds * fraction;
        result.distance_m += distance * fraction;
        result.used.demand_wh += demand * fraction;
        result.used.solar_wh += solar * fraction;
        const double next = result.stored_wh - net * fraction;
        result.spilled_wh += std::max(0.0, next - capacity_wh);
        result.stored_wh = std::clamp(next, 0.0, capacity_wh);
        result.min_wh = std::min(result.min_wh, result.stored_wh);
        if (result.used.components && parts) {
            auto& sum = *result.used.components;
            sum.drag_wh += parts->drag_wh * fraction;
            sum.rolling_wh += parts->rolling_wh * fraction;
            sum.climb_wh += parts->climb_wh * fraction;
            sum.kinetic_wh += parts->kinetic_wh * fraction;
            sum.traction_wh += parts->traction_wh * fraction;
            sum.auxiliary_wh += parts->auxiliary_wh * fraction;
            sum.recovered_wh += parts->recovered_wh * fraction;
        }
    };
    if (energy.storage_steps.empty()) {
        consume(energy.seconds, distance_m, energy.demand_wh, energy.solar_wh, energy.components);
    } else {
        for (const auto& step : energy.storage_steps) {
            consume(step.seconds, step.distance_m, step.traction_wh + step.auxiliary_wh,
                    step.solar_wh, step.breakdown());
            if (result.depleted) break;
        }
    }
    if (!result.depleted) result.distance_m = distance_m;
    return result;
}

}  // namespace ecm::lab::detail
