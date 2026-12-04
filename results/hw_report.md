# Hardware report (2026-12-03)

## Kernel / toolchain
```
Linux DESKTOP-EDSR6CM 6.6.87.2-microsoft-standard-WSL2 #1 SMP PREEMPT_DYNAMIC Thu Jun  5 18:30:46 UTC 2025 x86_64 x86_64 x86_64 GNU/Linux
g++ (Ubuntu 11.4.0-1ubuntu1~22.04.3) 11.4.0
```

## CPU (lscpu)
```
Architecture:                         x86_64
Byte Order:                           Little Endian
CPU(s):                               12
Model name:                           12th Gen Intel(R) Core(TM) i5-1235U
Thread(s) per core:                   2
Core(s) per socket:                   6
Socket(s):                            1
L1d cache:                            288 KiB (6 instances)
L1i cache:                            192 KiB (6 instances)
L2 cache:                             7.5 MiB (6 instances)
L3 cache:                             12 MiB (1 instance)
NUMA node(s):                         1
NUMA node0 CPU(s):                    0-11
```

## Per-logical-CPU max frequency (hybrid P-core / E-core check)
```
CPU CORE MAXMHZ
  0    0      -
  1    0      -
  2    1      -
  3    1      -
  4    2      -
  5    2      -
  6    3      -
  7    3      -
  8    4      -
  9    4      -
 10    5      -
 11    5      -
```
(Alder Lake: P-cores show the higher MAXMHZ and share a CORE id between 2 logical CPUs; E-cores have one logical CPU per CORE.)

## SIMD flags
```
sse4_2: yes
avx: yes
avx2: yes
fma: yes
bmi2: yes
avx512f: NO
avx_vnni: yes
```

## Cache line / sizes
```
```

## Memory
```
               total        used        free      shared  buff/cache   available
Mem:            15Gi       1.2Gi        12Gi       3.0Mi       1.4Gi        14Gi
Swap:          4.0Gi          0B       4.0Gi
```

## NUMA / UMA check
```
numactl not installed (sudo apt install numactl); using /sys instead
NUMA nodes in /sys: 1
```
**Result: 1 NUMA node -> UMA.** Uniform memory latency; no NUMA partitioning needed (project scope).

## OpenMP
```
OMP_PLACES=unset OMP_PROC_BIND=unset OMP_NUM_THREADS=unset
```

## Memory bandwidth (STREAM triad, GB/s)
```
# triad a[i]=b[i]+s*c[i], 384 MB moved per pass (3 arrays)
# threads  GB/s
      1    22.2
      2    25.8
      4    28.0
      8    27.4
     12    27.7
```
