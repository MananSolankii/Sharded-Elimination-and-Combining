# Paper-to-code mapping

Source: Singh, Metaxakis, and Fatourou, *Sharded Elimination and Combining for Highly-Efficient Concurrent Stacks*, arXiv:2601.04523v1, 8 January 2026; DOI 10.1145/3774934.3786458. The supplied PDF was inspected, including rendered Algorithms 1 and 2. The official repository's README was also checked for provenance and artifact structure; its implementation source was not copied.

| Paper concept | Implementation |
| --- | --- |
| Shared `stackTop` | `SecStack::top_` |
| Aggregator's working batch | `Aggregator::batch` |
| `pushCount` / `popCount` | `Batch::pushes` / `Batch::pops` |
| Frozen counts | `Batch::frozen_pushes` / `Batch::frozen_pops` |
| `eliminationArray` | `Batch::exchange` |
| Freezer test-and-set | `Batch::freezer.compare_exchange_strong` |
| FreezeBatch | `freeze_or_wait` |
| PushToStack | `combine_pushes` |
| PopFromStack | `combine_pops` |
| GetValue | Removed-prefix traversal in `pop` |
| Completion signal | `Batch::applied` |
| Peek | Protected load of `top_` and immutable value |
| Section 4 retirement points | Freezer for balanced batches; combiner for unbalanced batches; pop for consumed nodes |

## Implementation details needed beyond literal pseudocode

The supplied v1 pseudocode contains inconsistencies with the surrounding description. This implementation follows the described stack behavior:

- Group size is `ceil(thread_count / aggregator_count)`, and shard index is `tid / group_size`. The printed `agg[tid/K]` would not in general implement the grouping described in Section 3.2 if K denotes the number of aggregators.
- Push combining includes the first unmatched node in the chain. In the rendered Algorithm 1, `top` starts null and the loop increments before linking; a literal translation would omit the first node, including the singleton case.
- Pop combining starts from one consistent top snapshot, traverses exactly the unmatched-pop count (or until null), and restarts that traversal after every failed CAS. The rendered Algorithm 2's counter/traversal cannot be copied literally for these boundary cases.
- Result retrieval checks null after traversal, including offset zero on an empty stack.
- An eliminated push must precede its matching pop in the sequential interpretation. Appendix B.5 contains a reversed-order sentence, whereas B.7 states push followed by pop. The test checker uses the stack specification.

These are implementation interpretations of the supplied version, not claims that the authors' official executable code has these bugs.

## Progress and validation

Section 5 explicitly describes SEC as blocking. This implementation preserves waits for freezer, publisher, and combiner threads. It does not claim lock-free or wait-free progress.

All algorithm and epoch atomics use the default sequentially consistent ordering. The earlier prototype used some weaker orders; those are not carried into this standalone implementation. Changing these orders requires a separate memory-model analysis.

Bounded history checking verifies observed executions against a sequential stack, rather than treating the paper's proof as a proof of this C++ translation. Node-reuse failures, weak-memory behavior, and rare schedules still require continued validation on target systems.
