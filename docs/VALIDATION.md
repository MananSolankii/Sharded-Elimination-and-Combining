# Validation record

Date: 12 October 2026. Environment: Linux x86-64 container, GCC 13.3.0 (Ubuntu 13.3.0-6ubuntu2~24.04), C++17, pthreads.

| Check | Result |
| --- | --- |
| `make all` with `-O2 -g -Wall -Wextra -Wpedantic` | Passed; example, tests, benchmark compiled without emitted warnings |
| `make test` / normal test executable | Passed |
| `ASAN_OPTIONS=detect_leaks=0 make asan` | Passed; no AddressSanitizer or UndefinedBehaviorSanitizer reports |
| `make tsan` | Passed; no ThreadSanitizer reports |
| Concurrent producer example | Passed; four values printed |
| SEC benchmark, 4 workers, 2 aggregators, 10,000 operations/worker, 100%, 50%, and 10% updates | Passed; CSV emitted |
| Mutex benchmark, 4 workers, 10,000 operations/worker, 50% updates | Passed; CSV emitted |
| Invalid benchmark inputs (zero workers and 101% updates) | Rejected with exit code 2 |

Each correctness execution checked:

- Aggregator counts 1, 2, 3, 4, and 5, including configurations with fewer workers than aggregators.
- Empty results, non-destructive peek, 1,000 sequential pushes and LIFO pops, and a negative value with no reserved sentinel.
- Zero-count construction and invalid thread-ID rejection.
- Concurrent push/drain and mixed push/pop/peek with 1, 2, 4, and 8 workers, 1,500 pushes per worker. Exact counts and unique values were checked after draining.
- 100 histories per aggregator configuration: nine operations across three workers, checked by exhaustive search for a sequential stack history respecting real-time precedence. Total: 500 histories per test executable.
- Active old-epoch pinning of a retired object and deletion after the guard exits.
- Quiescent reclamation and non-empty destruction.

All three correctness builds produced:

```text
PASS aggregators=1: LIFO, empty, peek, concurrent conservation, 100 bounded histories
PASS aggregators=2: LIFO, empty, peek, concurrent conservation, 100 bounded histories
PASS aggregators=3: LIFO, empty, peek, concurrent conservation, 100 bounded histories
PASS aggregators=4: LIFO, empty, peek, concurrent conservation, 100 bounded histories
PASS aggregators=5: LIFO, empty, peek, concurrent conservation, 100 bounded histories
PASS epoch pinning/reclamation and input validation
```

## Limits of these results

LeakSanitizer was disabled locally because its process inspection failed in the earlier package's run in this traced environment. No successful leak-check result is claimed for this package. AddressSanitizer and UndefinedBehaviorSanitizer remained enabled. The GitHub ASan workflow leaves leak detection at its default setting.

ThreadSanitizer passed locally, but this does not prove the absence of all races in every execution. The bounded history checker validates only the observed small histories. Large stress tests check value conservation, not full concurrent LIFO histories. Allocation-failure behavior, all rare interleavings, epoch wraparound, and non-x86 hardware were not exercised.

Benchmark runs were smoke tests in a shared container. Their throughput is not included as a performance claim, and the paper's comparisons were not reproduced. GitHub Actions jobs are configured but have not been run on GitHub in preparing this archive.
