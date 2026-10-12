# SEC Stack: Sharded Elimination and Combining

A standalone C++17 implementation of the SEC concurrent stack design from **Sharded Elimination and Combining for Highly-Efficient Concurrent Stacks**, by Ajay Singh, Nikos Metaxakis, and Panagiota Fatourou (PPoPP 2026).

SEC distributes threads across aggregators, eliminates matching push/pop operations within batches, and combines the remaining operations into shared-stack CAS updates. It is a **blocking** algorithm, as specified in the paper.

This repository is an independent educational implementation based on the paper and the project's earlier prototype. It includes its own epoch-based memory reclamation, examples, correctness tests, and a small benchmark. It is not the authors' official implementation or a reproduction of their performance results.

- [Paper DOI](https://doi.org/10.1145/3774934.3786458)
- [Paper on arXiv](https://arxiv.org/abs/2601.04523)
- [Authors' official implementation and experiment framework](https://github.com/ConcurrentDistributedLab/combXAgg)
- [Paper's artifact archive](https://zenodo.org/records/18109078)

## Features

- Configurable number of aggregators at runtime.
- Push/pop elimination using fetch-and-increment sequence numbers.
- Batch combining with CAS retry loops.
- `push`, `pop`, and `peek` operations.
- Built-in reclamation of obsolete batches and removed/eliminated nodes.
- `std::optional<T>` for empty results, so no value is reserved as a sentinel.
- Sequential, concurrent conservation, and bounded linearizability tests.
- A benchmark with update-heavy, mixed, and read-heavy workloads and a mutex baseline.
- No `record_manager.h`, DEBRA, mimalloc, or Setbench dependency.

## Quick start

Use a C++17 compiler, GNU Make, and pthreads on Linux or Ubuntu in WSL. If these are not installed on Ubuntu:

```bash
sudo apt update
sudo apt install build-essential
```

From this repository's root:

```bash
make all
make test
make example
```

On Windows, run those commands inside WSL. The Makefile does not target native MSVC or PowerShell.

## Example

```cpp
#include "sec/sec_stack.hpp"
#include <iostream>

int main() {
    sec::SecStack<int> stack(4, 2); // four thread slots, two aggregators
    stack.push(0, 10);
    stack.push(0, 20);
    if (auto value = stack.pop(0)) std::cout << *value << '\n'; // 20
    if (auto value = stack.peek(0)) std::cout << *value << '\n'; // 10
}
```

Compile your own program with:

```bash
g++ -std=c++17 -O2 -pthread -Iinclude your_program.cpp -o your_program
```

`examples/basic.cpp` demonstrates two concurrent producers. Their outputs may interleave.

## API

| Call | Meaning |
| --- | --- |
| `SecStack<T>(thread_count, aggregator_count = 2, backoff_yields = 1)` | Construct a stack with fixed thread slots |
| `push(tid, value)` | Push one value |
| `pop(tid)` | Return and remove the top, or `std::nullopt` |
| `peek(tid)` | Return the top without removing it, or `std::nullopt` |
| `reclaim_quiescent()` | Reclaim all retired objects after all workers have finished |

Values must be trivially copyable and nothrow-copyable, such as `int` or `std::uint64_t`. Each simultaneous caller needs a distinct `tid` in `[0, thread_count)`. Calls with one ID must not overlap or nest. An ID may be reused after its previous worker has joined. The stack and its epoch domain cannot be copied.

All workers must finish before destruction or `reclaim_quiescent()`. The latter is optional: destruction also cleans up retired objects and nodes remaining on the stack. An allocation failure inside push/pop terminates the process because abandoning announced batch work could strand other threads. This is not a recoverable low-memory API.

## How SEC works

1. **Shard:** map a thread to a contiguous group with its own aggregator.
2. **Announce:** reserve a push or pop position in the active batch using fetch-and-increment.
3. **Freeze:** elect one freezer, snapshot pop then push counts, and publish a fresh batch.
4. **Eliminate:** match a push and pop with the same included position.
5. **Combine:** one remaining operation's thread applies all unmatched operations in that batch through a shared-stack CAS.
6. **Reclaim:** retire completed batches and consumed nodes; delete them only after older readers finish.

For algorithm-to-code details and the pseudocode edge cases handled here, see [PAPER_MAPPING.md](docs/PAPER_MAPPING.md).

## Tests

```bash
make test
make asan     # AddressSanitizer + UndefinedBehaviorSanitizer
make tsan     # ThreadSanitizer; requires a compatible host runtime
```

Tests cover aggregator counts 1–5 and worker counts 1, 2, 4, and 8. They check sequential LIFO order, empty results, peek, preservation of unique values, and 500 bounded histories containing push/pop/peek. A separate reclamation test verifies that an old active epoch prevents deletion until it exits.

Each bounded history has nine operations from three threads. The checker searches for a legal sequential stack order respecting observed real-time precedence. Passing these finite histories is useful evidence, not a correctness proof for all schedules. See [VALIDATION.md](docs/VALIDATION.md) for the actual local results and sanitizer limitations.

## Benchmark

```bash
make benchmark
./build/benchmark sec   4 2 100000 100
./build/benchmark mutex 4 2 100000 100
./build/benchmark sec   4 2 100000 50
./build/benchmark sec   4 2 100000 10
```

Arguments are `algorithm threads aggregators operations_per_thread update_percent`. Updates are split equally between pushes and pops; the remaining operations are peeks. `update_percent` must be even and between 0 and 100. The mutex baseline ignores the aggregator count and emits zero for that CSV column.

The benchmark prefills 1,000 values, starts workers together, and prints elapsed time, total operations, throughput in millions of operations/second, and a checksum. It uses a fixed operation count and seeded per-thread random generators; concurrent return values and checksums are schedule-dependent. The timed section includes random generation and thread completion/join overhead, and excludes construction, prefill, and final destruction.

For meaningful comparisons, use an otherwise idle machine, repeat each configuration at least five times, and record CPU, OS, compiler, flags, thread/aggregator counts, and individual results. The mutex stack is a simple vector-based baseline, not the paper's suite of competitors. No claim of outperforming those competitors is made.

## Differences from the paper's artifact

| Aspect | This repository | Paper's reported setup |
| --- | --- | --- |
| Reclamation | Small standalone epoch domain | DEBRA |
| Allocation | Standard `new` / `delete` | mimalloc |
| C++ / memory ordering | C++17; sequentially consistent atomics | C++14 benchmark build; artifact-specific choices |
| Benchmark | Fixed operation count; mutex baseline | Timed experiments and multiple concurrent-stack competitors |
| Purpose | Understand, modify, and test SEC | Evaluate the paper's implementation |

Epoch collection scans the fixed thread slots periodically. A stalled reader can delay reclamation, and a stalled freezer/combiner/publisher can block operations. These limitations and the reasoning behind object lifetime protection are documented in [MEMORY_RECLAMATION.md](docs/MEMORY_RECLAMATION.md). Performance and memory use need evaluation for the intended workload.

## Repository contents

| Path | Contents |
| --- | --- |
| `include/sec/sec_stack.hpp` | SEC stack |
| `include/sec/epoch_domain.hpp` | Standalone epoch reclamation |
| `examples/basic.cpp` | Concurrent producer example |
| `tests/test_sec.cpp` | Correctness and lifetime tests |
| `benchmarks/benchmark.cpp` | CSV benchmark and mutex baseline |
| `Makefile` | Build, test, and sanitizer commands |
| `.github/workflows/ci.yml` | Automated test jobs |
| `docs/` | Design mapping, reclamation, validation, upload instructions |
| `CITATION.cff` | Attribution to the SEC paper |
| `LICENSE` | MIT license for this implementation |

## Attribution

The SEC algorithm is due to **Ajay Singh, Nikos Metaxakis, and Panagiota Fatourou**. Describe work on this repository as an implementation or study of their algorithm. New experiments or modifications should be identified separately. The authors' source code, paper PDF, and plots are not bundled here. The MIT license covers this repository's implementation; it does not relicense those external materials.
