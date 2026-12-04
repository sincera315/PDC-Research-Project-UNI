// membw.cpp -- Member 3: STREAM-triad style memory bandwidth vs thread count.
// Used to justify the UMA / memory-bound claims and to explain why scaling flattens.
#include <omp.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>
int main(int argc, char** argv) {
    size_t n = 1ull << 24;                                  // 16M doubles = 128 MB per array (>> 12 MB L3)
    std::vector<int> th{1, 2, 4, 8, 12}; if (argc > 1) { th.clear(); for (int i = 1; i < argc; ++i) th.push_back(atoi(argv[i])); }
    double *a = (double*)aligned_alloc(64, n * 8), *b = (double*)aligned_alloc(64, n * 8), *c = (double*)aligned_alloc(64, n * 8);
    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < n; ++i) { a[i] = 0; b[i] = 1; c[i] = 2; }     // first touch
    printf("# triad a[i]=b[i]+s*c[i], %zu MB moved per pass (3 arrays)\n# threads  GB/s\n", 3 * n * 8 >> 20);
    for (int T : th) {
        double best = 0;
        for (int rep = 0; rep < 5; ++rep) {
            auto t0 = std::chrono::steady_clock::now();
            #pragma omp parallel for schedule(static) num_threads(T)
            for (size_t i = 0; i < n; ++i) a[i] = b[i] + 3.0 * c[i];
            double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            best = std::max(best, 3.0 * n * 8 / s / 1e9);
        }
        printf("%7d  %6.1f\n", T, best);
    }
    return a[n / 2] > 1e300;                                  // keep the loop alive
}
