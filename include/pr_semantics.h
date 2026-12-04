#pragma once
#include <cmath>
#include <cstddef>
namespace l2 {
struct PRParams {
    double damping  = 0.85;
    double eps      = 0.0;      // unused: Member 1 has no global L1 stop
    double eps2     = 1e-7;     // = PRDeltaParams::epsilon (relative activation threshold)
    int    max_iter = 100;      // = max_iterations
};
inline void pr_step(bool first, double ngh, double& rank, double& delta, bool& active,
                    const PRParams& P, double inv_n) {
    if (first) { rank = P.damping * ngh + (1.0 - P.damping) * inv_n; delta = rank - inv_n; }
    else       { delta = P.damping * ngh; rank += delta; }
    active = std::fabs(delta) > P.eps2 * rank;
}
inline bool pr_should_stop(double /*l1_delta*/, size_t frontier_count, const PRParams&) {
    return frontier_count == 0;
}
}  // namespace l2
