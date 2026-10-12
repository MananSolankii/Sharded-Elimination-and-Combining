# Object lifetime and epoch reclamation

`EpochDomain` is a small independent implementation, not DEBRA. Each thread ID has a cache-aligned announcement slot and an owner-only retired-object vector. It is intentionally conservative and uses sequentially consistent atomics throughout.

## Enter, retire, collect

1. Before reading any stack or batch pointer, a guard reads the global epoch, announces it, and validates that the global epoch has not changed. If it changed, the guard repeats. No shared object is dereferenced during this loop.
2. An object is retired only after it is no longer reachable by new operations. Retirement records the current global epoch and a type-correct deleter in the caller's vector.
3. Leaving an operation marks the slot inactive. Every 64 operations, that slot's owner advances the epoch, scans announcements, and deletes its own retired entries older than both the new epoch boundary and every active announcement.
4. A completed worker's unreclaimed tail stays in its slot until reuse, explicit quiescent collection, or stack destruction. Collectors do not mutate another worker's vector.

If a collector observes an active reader from the retirement epoch or earlier, that reader prevents deletion. If a reader announces too late to be observed by the scan, the epoch-validation loop and sequentially consistent ordering prevent it from entering with a stale announcement and then reading an already-unlinked object. This reasoning depends on protecting the complete operation and retaining the current atomic ordering.

## Retirement ownership

- A balanced batch is retired exactly once by its freezer after the replacement batch is published.
- An unbalanced batch is retired exactly once by its combiner after completion is published.
- A removed or eliminated node is retired exactly once by the pop receiving its value.
- Current batches and the live main-stack chain are deleted directly during quiescent destruction.

A batch's exchange slots are non-owning pointers. Deleting a batch does not delete its nodes. The operation guard also protects late batch announcements and traversals through nodes already retired by another pop. Reclamation prevents reuse of such nodes while those readers remain active, addressing the reuse-dependent ABA hazard in top-pointer CAS operations under this lifetime protocol.

## Constraints

One caller owns each ID at a time; nesting and overlapping reuse are unsupported. A worker may migrate/reuse an ID only with external synchronization, such as joining the old worker. All workers must be stopped and joined before `reclaim_quiescent()` or destruction. The active-slot check in quiescent collection does not itself prevent a new concurrent operation from starting.

A stalled active operation may prevent reclamation indefinitely. The implementation does not claim a fixed memory bound under stalled workers. Epoch counters are 64-bit and assumed not to wrap during a stack's lifetime. Allocation failure during announced operations terminates rather than attempting unsupported cancellation. Copying values does not throw for supported value types.

The tests include active-reader pinning and sanitizer stress with actual runtime reclamation. They do not replace a formal C++ memory-model proof or exhaustive concurrency verification.
