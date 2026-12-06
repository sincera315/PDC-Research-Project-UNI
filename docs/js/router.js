(function attachGraphRouter(root, factory) {
  const api = factory();
  if (typeof module === "object" && module.exports) {
    module.exports = api;
  } else {
    root.GraphRouter = api;
  }
})(globalThis, function createGraphRouter() {
  const defaults = Object.freeze({
    low_avg_deg: 6.0,
    uniform_skew: 16.0,
    uniform_l2_skew: 2.0,
    skewed_skew: 64.0,
    avx2_max_threads: 8,
    hybrid_threshold: 0.05,
    static_below: 0,
  });

  function topologyMetrics(metrics) {
    const avg_deg = Number(metrics.avg_deg ?? metrics.averageDegree);
    const skew = Number(metrics.skew);
    if (!Number.isFinite(avg_deg) || avg_deg < 0 || !Number.isFinite(skew) || skew < 0) {
      throw new TypeError("Router metrics require non-negative finite average degree and skew.");
    }
    return { avg_deg, skew };
  }

  function classify(metrics, params = defaults) {
    const { avg_deg, skew } = topologyMetrics(metrics);
    if (avg_deg < params.low_avg_deg && skew < params.uniform_skew) return "UniformLowDegree";
    if (avg_deg >= params.low_avg_deg && skew >= params.skewed_skew) return "Skewed";
    return "Moderate";
  }

  function route(layer, parallelization, simd, topology, reason, params) {
    return {
      layer,
      direction: "DensePull-SparsePush",
      parallelization,
      simd,
      topology,
      hybrid_threshold: params.hybrid_threshold,
      static_below: params.static_below,
      reason,
      config: `${layer}/${"DensePull-SparsePush"}/${parallelization}${layer === "L2" ? `/${simd}` : ""}`,
    };
  }

  function route_measured(metrics, algorithm, threads, params = defaults) {
    const topology = classify(metrics, params);
    let result;
    switch (topology) {
      case "UniformLowDegree":
        result = route(
          "L1",
          "static-vertex-parallel",
          "ompsimd",
          topology,
          "low avg degree and no hubs: scalar CSR + static chunks; per-level setup cost dominates",
          params,
        );
        break;
      case "Skewed":
        result = route(
          "L2",
          "edge-aware-dynamic-vertex-parallel",
          threads <= params.avx2_max_threads ? "avx2" : "ompsimd",
          topology,
          "hubs present: Vector-Sparse DensePull-SparsePush with edge-aware chunking",
          params,
        );
        if (algorithm === "bfs" && threads >= 4) {
          result = route(
            "L1",
            "dynamic-vertex-parallel",
            "ompsimd",
            topology,
            "BFS on skewed graph at p>=4: Layer 1 hybrid, dynamic chunks (measured faster than Layer 2)",
            params,
          );
        }
        break;
      default:
        result = route(
          "L1",
          "dynamic-vertex-parallel",
          "ompsimd",
          topology,
          "no measured evidence for Layer 2 here: conservative Layer 1 hybrid, dynamic chunks",
          params,
        );
    }
    return result;
  }

  function route_spec(metrics, _algorithm, threads, params = defaults) {
    const topology = classify(metrics, params);
    if (topology === "UniformLowDegree") {
      return route(
        "L2",
        "edge-aware-dynamic-vertex-parallel",
        threads <= params.avx2_max_threads ? "avx2" : "ompsimd",
        topology,
        "spec: uniform low-degree -> Vector-Sparse SIMD + OpenMP",
        params,
      );
    }
    return route(
      "L1",
      "edge-aware-dynamic-vertex-parallel",
      "ompsimd",
      topology,
      "spec: skewed/other -> edge-aware OpenMP hybrid push-pull",
      params,
    );
  }

  function route_v3(metrics, algorithm, threads, params = defaults) {
    const result = route_measured(metrics, algorithm, threads, params);
    if (result.topology !== "UniformLowDegree") {
      result.reason = `v3: retain the measured rule outside uniform-low-degree graphs; ${result.reason}`;
      return result;
    }

    const { skew } = topologyMetrics(metrics);
    if (skew < params.uniform_l2_skew) {
      return route(
        "L1",
        "static-vertex-parallel",
        "ompsimd",
        result.topology,
        "v3: near-regular low-degree graph -> Layer 1 static chunks",
        params,
      );
    }

    if (algorithm === "bfs" && threads === 1) {
      return route(
        "L1",
        "edge-aware-dynamic-vertex-parallel",
        "ompsimd",
        result.topology,
        "v3: irregular low-degree BFS at p=1 -> Layer 1 edge-aware",
        params,
      );
    }

    return route(
      "L2",
      "edge-aware-dynamic-vertex-parallel",
      threads <= params.avx2_max_threads ? "avx2" : "ompsimd",
      result.topology,
      "v3: irregular low-degree graph -> Layer 2 SIMD with edge-aware chunks",
      params,
    );
  }

  return {
    defaults,
    classify,
    route_measured,
    route_spec,
    route_v3,
  };
});
