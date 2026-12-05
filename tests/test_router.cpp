#include "adaptive_selector.h"

#include <cstdio>

namespace {
int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}
}  // namespace

int main() {
    l3::TopologyMetrics grid;
    grid.n = 1'000'000;
    grid.m = 3'996'000;
    grid.avg_deg = 3.996;
    grid.max_deg = 4;
    grid.skew = 1.001;

    const auto grid_bfs = l3::route_v3(grid, l3::Algo::BFS, 8);
    check(grid_bfs.layer == l3::Layer::Layer1 &&
              grid_bfs.par == l2::Par::StaticVertex,
          "near-regular grid uses Layer 1 static scheduling");

    l3::TopologyMetrics road;
    road.n = 23'947'347;
    road.m = 57'708'624;
    road.avg_deg = 2.4098;
    road.max_deg = 9;
    road.skew = 3.735;

    const auto road_bfs_one = l3::route_v3(road, l3::Algo::BFS, 1);
    check(road_bfs_one.layer == l3::Layer::Layer1 &&
              road_bfs_one.par == l2::Par::EdgeAwareDynamicVertex,
          "irregular low-degree BFS at one thread uses Layer 1");

    const auto road_bfs_many = l3::route_v3(road, l3::Algo::BFS, 8);
    check(road_bfs_many.layer == l3::Layer::Layer2 &&
              road_bfs_many.par == l2::Par::EdgeAwareDynamicVertex &&
              road_bfs_many.simd == l2::Simd::Avx2,
          "irregular low-degree BFS uses Layer 2 SIMD above one thread");

    const auto road_pr = l3::route_v3(road, l3::Algo::PRDelta, 8);
    check(road_pr.layer == l3::Layer::Layer2 &&
              road_pr.par == l2::Par::EdgeAwareDynamicVertex &&
              road_pr.simd == l2::Simd::Avx2,
          "irregular low-degree PageRankDelta uses Layer 2 SIMD");

    l3::TopologyMetrics skewed;
    skewed.avg_deg = 15.0;
    skewed.skew = 100.0;
    const auto skewed_route = l3::route_v3(skewed, l3::Algo::BFS, 8);
    check(skewed_route.layer == l3::Layer::Layer1 &&
              skewed_route.par == l2::Par::DynamicVertex,
          "v3 retains the measured rule for skewed BFS");

    if (failures) return 1;
    std::puts("ROUTER V3 OK (0 failures)");
    return 0;
}
