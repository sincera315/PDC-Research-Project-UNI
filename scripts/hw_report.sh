#!/usr/bin/env bash
# hw_report.sh -- Member 3: hardware / UMA verification report -> results/hw_report.md
# Usage: bash scripts/hw_report.sh [path-to-membw-binary]
mkdir -p results; OUT=results/hw_report.md; MEMBW=${1:-./membw}
{
echo "# Hardware report ($(date -u +%F))"
echo; echo "## Kernel / toolchain"; echo '```'; uname -a; g++ --version | head -1; echo '```'
echo; echo "## CPU (lscpu)"; echo '```'; lscpu | grep -E "Model name|Architecture|Byte Order|^CPU\(s\)|Thread|Core|Socket|NUMA|MHz|L1d|L1i|L2|L3"; echo '```'
echo; echo "## Per-logical-CPU max frequency (hybrid P-core / E-core check)"; echo '```'
lscpu -e=CPU,CORE,MAXMHZ 2>/dev/null || echo "lscpu -e not available"; echo '```'
echo "(Alder Lake: P-cores show the higher MAXMHZ and share a CORE id between 2 logical CPUs; E-cores have one logical CPU per CORE.)"
echo; echo "## SIMD flags"; echo '```'
for f in sse4_2 avx avx2 fma bmi2 avx512f avx_vnni; do if grep -qw "$f" /proc/cpuinfo; then echo "$f: yes"; else echo "$f: NO"; fi; done; echo '```'
echo; echo "## Cache line / sizes"; echo '```'
getconf LEVEL1_DCACHE_LINESIZE LEVEL1_DCACHE_SIZE LEVEL2_CACHE_SIZE LEVEL3_CACHE_SIZE 2>/dev/null; echo '```'
echo; echo "## Memory"; echo '```'; free -h; echo '```'
echo; echo "## NUMA / UMA check"; echo '```'
if command -v numactl >/dev/null; then numactl --hardware; else echo "numactl not installed (sudo apt install numactl); using /sys instead"; fi
echo "NUMA nodes in /sys: $(ls -d /sys/devices/system/node/node* 2>/dev/null | wc -l)"; echo '```'
N=$(ls -d /sys/devices/system/node/node* 2>/dev/null | wc -l)
if [ "$N" -le 1 ]; then echo "**Result: 1 NUMA node -> UMA.** Uniform memory latency; no NUMA partitioning needed (project scope)."
else echo "**WARNING: $N NUMA nodes** -> not UMA; results need numactl --interleave/--cpunodebind."; fi
echo; echo "## OpenMP"; echo '```'; echo "OMP_PLACES=${OMP_PLACES:-unset} OMP_PROC_BIND=${OMP_PROC_BIND:-unset} OMP_NUM_THREADS=${OMP_NUM_THREADS:-unset}"; echo '```'
if [ -x "$MEMBW" ]; then echo; echo "## Memory bandwidth (STREAM triad, GB/s)"; echo '```'; "$MEMBW" 1 2 4 8 12; echo '```'; fi
} > "$OUT"
cat "$OUT"
