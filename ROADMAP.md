# immer-zipper Roadmap

## Future Features

### 🔄 Git-Style 3-Way Merge (Priority: HIGH)

**Status**: Planned
**Estimated Complexity**: Medium (Sprint 7)
**Use Case**: Speculative frame branching for multi-agent LLM systems

---

#### Problem Statement

When building multi-agent LLM systems with speculative execution, multiple agents may return decisions that need to be merged into a single coherent state. Current approaches use manual string concatenation or imperative accumulation, which:

1. **Loses structural information** - Flattening destroys relationships between changes
2. **Cannot detect conflicts** - No way to identify when agents modify overlapping state
3. **Arbitrary ordering** - No principled way to merge parallel modifications
4. **Redundant work** - Cannot reuse shared computation across speculative branches

#### The Core Insight

**Agent decisions aren't tree nodes - they're speculative branches on shared frame state.**

In multi-agent LLM inference, agents create **parallel speculations** on the same base state (like git branches), not hierarchical trees:

```
Base Frame State (at token 50):
────────────────────────────────
accumulatedText: "User: What's the plan?\n\nAssistant: "
kvCursor: 100
tokenCount: 50

┌─────────────────────────────────────────┐
│ Agent A (Planner)                       │
├─────────────────────────────────────────┤
│ Base → inject('<think>plan</think>')   │
│ Creates: Branch "planner"               │
└─────────────────────────────────────────┘
          │
          ├─────────────────────────────────┐
          │                                 │
┌─────────────────────────────┐   ┌───────────────────────────┐
│ Agent B (Verifier)          │   │ Agent C (Formatter)       │
├─────────────────────────────┤   ├───────────────────────────┤
│ A's state → inject('[OK]')  │   │ Base → inject('\n\n')     │
│ Creates: Branch "verifier"  │   │ Creates: Branch "format"  │
└─────────────────────────────┘   └───────────────────────────┘

Need to merge: planner + verifier + format → Single coherent state
```

This is **version control semantics**, not tree semantics.

#### Why Current Approaches Fail

**Attempt 1: Manual String Concatenation**

```cpp
// Collect all inject decisions
std::vector<std::string> segments;
for (const auto& decision : decisions) {
  if (decision.kind == 'inject') {
    segments.push_back(decision.content);
  }
}

// Concatenate
std::string merged = std::accumulate(segments.begin(), segments.end(), std::string{});
// Result: "<think>plan</think>[OK]\n\n"
```

**Problems**:
- Lost structure: Can't tell which agent contributed what
- Arbitrary order: What if both A and C inject at position 0?
- No conflict detection: If A and C both modify same location, concatenation produces garbage

**Attempt 2: Decision Trees with Flatten**

```cpp
// Build tree of decisions
DecisionTree tree;
tree.appendChild(planner_decision);  // Root
tree.down(0).appendChild(verifier_decision);  // Child

// Flatten via DFS
std::string merged = flattenTree(tree);
```

**Problems**:
- Forces hierarchical structure on parallel operations
- Parent-child relationship is artificial (verifier doesn't depend on planner structurally)
- Still can't handle parallel speculations at same level

#### The Git Solution: 3-Way Merge

Git solves this exact problem with 3-way merge:

```cpp
// Each agent creates a branch from base state
Zipper<FrameSnapshot> base(initialFrame);

// Agent A speculation
auto planner_branch = base.branch("planner");
planner_branch.begin_overlay()
  .with_focus({
    .accumulatedText = base.focus().accumulatedText + "<think>plan</think>",
    .tokenCount = base.focus().tokenCount + 3
  })
  .commit();

// Agent B speculation (from Agent A's state)
auto verifier_branch = planner_branch.branch("verifier");
verifier_branch.begin_overlay()
  .with_focus({
    .accumulatedText = planner_branch.focus().accumulatedText + "[OK]",
    .tokenCount = planner_branch.focus().tokenCount + 1
  })
  .commit();

// Agent C speculation (from base state - parallel to A!)
auto format_branch = base.branch("format");
format_branch.begin_overlay()
  .with_focus({
    .accumulatedText = base.focus().accumulatedText + "\n\n",
    .tokenCount = base.focus().tokenCount + 1
  })
  .commit();

// 3-way merge computes structural diff
auto merged = imz::three_way_merge(
  base,             // Common ancestor
  planner_branch,   // Our changes (planner → verifier sequence)
  format_branch     // Their changes (formatting)
);

// Merge algorithm:
// 1. Diff(base, planner_branch): Appended "<think>plan</think>[OK]" at end
// 2. Diff(base, format_branch): Appended "\n\n" at end
// 3. Both are non-conflicting appends
// 4. Result: Apply both
//
// merged.accumulatedText = "User: What's the plan?\n\nAssistant: <think>plan</think>[OK]\n\n"
```

**Key Properties**:
1. **Automatic conflict detection**: If both modify same region, merge reports conflict
2. **Structural awareness**: Knows WHAT changed (append vs insert vs replace)
3. **Non-destructive**: Original branches unchanged (via structural sharing)
4. **Efficient**: O(changed nodes) using immer's persistent vectors

#### Concrete Use Case: Parallel Agent Speculation

**Scenario**: Two agents trigger at **same boundary** (parallel, not nested)

```
Base Frame:
  accumulatedText: "Assistant: Let me think about this."
  kvCursor: 100

Boundary detected: </sentence>

Agent A (Think):
  Decision: inject('<think>analyzing...</think>')

Agent B (Format):
  Decision: inject('\n\n')

Question: How do we merge A + B without conflicts?
```

**With 3-Way Merge**:

```cpp
// Both branch from SAME base
auto base_z = createZipper(baseFrame);

// Agent A modifies
auto think_branch = base_z.branch("think");
think_branch.begin_overlay()
  .with_focus({
    ...think_branch.focus(),
    accumulatedText = think_branch.focus().accumulatedText + "<think>analyzing...</think>"
  })
  .commit();

// Agent B modifies (parallel branch from base)
auto format_branch = base_z.branch("format");
format_branch.begin_overlay()
  .with_focus({
    ...format_branch.focus(),
    accumulatedText = format_branch.focus().accumulatedText + "\n\n"
  })
  .commit();

// 3-way merge handles parallel modifications
auto merged = imz::three_way_merge(base_z, think_branch, format_branch);

// Result: "Assistant: Let me think about this.<think>analyzing...</think>\n\n"
// Both changes applied, no conflict!
```

**Conflict Detection Example**:

```cpp
Base:
  accumulatedText: "Hello world"

Agent A:
  Change: "Hello world" → "Hello beautiful world" (inserted at position 6)

Agent B:
  Change: "Hello world" → "Hi world" (replaced "Hello" at position 0-5)

auto merged = imz::three_way_merge(base, branch_a, branch_b);

// Merge algorithm detects:
// - A modified range [6-6] (insertion)
// - B modified range [0-5] (replacement)
// - Ranges don't overlap → auto-merge succeeds
// Result: "Hi beautiful world"
```

**True Conflict Example**:

```cpp
Base:
  accumulatedText: "Hello"

Agent A:
  Change: "Hello" → "Hello!" (appended at end)

Agent B:
  Change: "Hello" → "Hello?" (appended at end)

auto result = imz::three_way_merge(base, branch_a, branch_b);

// Merge detects conflict:
// - A modified position 5: inserted '!'
// - B modified position 5: inserted '?'
// - CONFLICT: Both modified same position
//
// Options:
// 1. Throw exception with conflict details
// 2. Return variant<MergedZipper, Conflict>
// 3. Use merge strategy (take ours/theirs/both)
```

#### Architectural Benefits

**1. Correctness**

- Detects when agents make conflicting modifications
- Automatic non-conflicting merge (e.g., appends at different positions)
- Preserves semantic intent via structural diff

**2. Performance**

- O(1) branch creation (structural sharing)
- O(changed nodes) merge (not O(total size))
- Zero-copy for unchanged subtrees

**3. Debuggability**

```cpp
// Can inspect what each agent changed
auto planner_diff = diff_between(base, planner_branch);
auto verifier_diff = diff_between(base, verifier_branch);

// Merge produces audit trail
auto merged = three_way_merge(base, planner_branch, verifier_branch);
auto merge_diff = diff_between(base, merged);

// Can verify: merge_diff = union(planner_diff, verifier_diff)
```

**4. Composability**

```cpp
// Merge multiple branches incrementally
auto merged = base;
for (const auto& agent_branch : agent_branches) {
  merged = three_way_merge(
    base,         // Common ancestor (always base)
    merged,       // Accumulated merges
    agent_branch  // This agent's contribution
  );
}
```

#### Proposed API

```cpp
namespace imz {

// Merge result (may contain conflicts)
enum class MergeStatus { Clean, Conflict };

struct MergeConflict {
  std::vector<size_t> path;      // Location in tree
  std::string field_name;        // Which field conflicted
  std::string base_value;
  std::string ours_value;
  std::string theirs_value;
};

struct MergeResult<Node> {
  MergeStatus status;
  Zipper<Node> merged;           // Best-effort merge (even if conflicts)
  std::vector<MergeConflict> conflicts;
};

// Core 3-way merge operation
template<typename Node>
MergeResult<Node> three_way_merge(
  const Zipper<Node>& base,      // Common ancestor
  const Zipper<Node>& ours,      // Our branch
  const Zipper<Node>& theirs,    // Their branch
  MergeStrategy strategy = MergeStrategy::AutoMerge
);

// Merge strategies
enum class MergeStrategy {
  AutoMerge,     // Merge non-conflicts, report conflicts
  TakeOurs,      // On conflict, prefer our changes
  TakeTheirs,    // On conflict, prefer their changes
  TakeBoth,      // On conflict, apply both (concatenate/union)
  Fail           // Throw on any conflict
};

// Helper: Check if merge would succeed
template<typename Node>
bool can_merge(
  const Zipper<Node>& base,
  const Zipper<Node>& ours,
  const Zipper<Node>& theirs
);

} // namespace imz
```

#### Implementation Strategy

**Phase 1: Structural Diff (Already Exists!)**

The zipper already has `compute_tree_diff()` (lines 1190-1248 in zipper.hpp):

```cpp
void compute_tree_diff(
  const handle& old_tree,
  const handle& new_tree,
  std::vector<size_t>& current_path,
  std::vector<typename Snapshot::Delta>& deltas
) const;
```

This is 90% of what we need!

**Phase 2: 3-Way Merge Algorithm**

```cpp
template<typename Node>
MergeResult<Node> three_way_merge(
  const Zipper<Node>& base,
  const Zipper<Node>& ours,
  const Zipper<Node>& theirs,
  MergeStrategy strategy
) {
  // Step 1: Compute diffs
  auto ours_diff = compute_tree_diff(base.root(), ours.root());
  auto theirs_diff = compute_tree_diff(base.root(), theirs.root());

  // Step 2: Detect conflicts
  std::vector<MergeConflict> conflicts;
  for (const auto& our_delta : ours_diff) {
    for (const auto& their_delta : theirs_diff) {
      if (our_delta.path == their_delta.path) {
        // Same location modified - potential conflict
        if (our_delta.new_value != their_delta.new_value) {
          conflicts.push_back({
            .path = our_delta.path,
            .base_value = get_value_at_path(base, our_delta.path),
            .ours_value = our_delta.new_value,
            .theirs_value = their_delta.new_value
          });
        }
      }
    }
  }

  // Step 3: Apply non-conflicting changes
  auto merged = base;

  // Apply our changes (non-conflicting)
  for (const auto& delta : ours_diff) {
    if (!is_conflicting(delta, conflicts)) {
      merged = apply_delta(merged, delta);
    }
  }

  // Apply their changes (non-conflicting)
  for (const auto& delta : theirs_diff) {
    if (!is_conflicting(delta, conflicts)) {
      merged = apply_delta(merged, delta);
    }
  }

  // Step 4: Apply conflict resolution strategy
  for (const auto& conflict : conflicts) {
    switch (strategy) {
      case MergeStrategy::TakeOurs:
        merged = apply_value_at_path(merged, conflict.path, conflict.ours_value);
        break;
      case MergeStrategy::TakeTheirs:
        merged = apply_value_at_path(merged, conflict.path, conflict.theirs_value);
        break;
      case MergeStrategy::Fail:
        throw MergeConflictException(conflicts);
      // ... other strategies
    }
  }

  return {
    .status = conflicts.empty() ? MergeStatus::Clean : MergeStatus::Conflict,
    .merged = merged,
    .conflicts = conflicts
  };
}
```

**Phase 3: Field-Level Diffing**

For fine-grained merging (e.g., string fields), implement field-level diff:

```cpp
// Example: Merging string fields
struct FrameSnapshot {
  std::string accumulatedText;
  size_t kvCursor;
  size_t tokenCount;

  // ... immer-zipper boilerplate
};

// String-specific merge
std::string merge_strings(
  const std::string& base,
  const std::string& ours,
  const std::string& theirs
) {
  // Classic diff3 algorithm
  // Example: Both appended to end → concatenate both
  // Example: One inserted, one appended → apply both
  // Example: Both replaced same substring → conflict
}
```

#### Performance Characteristics

**Expected Complexity**:
- **Diff computation**: O(changed nodes) per branch
- **Conflict detection**: O(d₁ · d₂) where d₁, d₂ = delta counts
- **Merge application**: O(changed nodes)
- **Total**: O(changed nodes) for typical cases

**Optimization Opportunities**:
- Early termination if trees are structurally identical (immer sharing)
- Parallel diff computation for multiple branches
- Incremental merging (merge N branches in O(N · changed nodes))

#### Success Metrics

**Correctness**:
- ✅ Detects all structural conflicts
- ✅ Auto-merges non-conflicting parallel modifications
- ✅ Preserves structural sharing (95%+)

**Performance**:
- ✅ O(changed nodes) for typical merges
- ✅ <50μs for 3-branch merge with 10 changes each
- ✅ Scales linearly with number of branches

**Usability**:
- ✅ Clear API matching git semantics
- ✅ Comprehensive conflict reporting
- ✅ Multiple merge strategies for different use cases

#### Integration with Calibrate Agent System

**Before (Manual Flatten)**:

```typescript
// Sandbox.ts - Current approach
async mergeResumedDecisions(decisions: Decision[]): Promise<Decision> {
  const injectDecisions = decisions.filter(d => d.kind === 'inject');

  return {
    kind: 'inject',
    content: injectDecisions.map(d => d.content).join('\n\n')  // Manual concat
  };
}
```

**After (3-Way Merge via Nitro Bridge)**:

```typescript
// Sandbox.ts - With 3-way merge
async mergeResumedDecisions(decisions: Decision[]): Promise<Decision> {
  // Create base frame zipper
  const baseFrame = NitroModules.createFrameZipper(this.currentFrame);

  // Each decision creates a branch
  const branches = decisions.map(decision => {
    const branch = baseFrame.branch(decision.agentName);

    branch.beginOverlay()
      .withAccumulatedText(
        baseFrame.accumulatedText() + decision.content
      )
      .commit();

    return branch;
  });

  // 3-way merge all branches
  const merged = branches.reduce(
    (acc, branch) => NitroModules.threeWayMerge(
      baseFrame,  // Common ancestor
      acc,        // Accumulated merges
      branch      // This agent's contribution
    ),
    baseFrame
  );

  // Check for conflicts
  if (merged.hasConflicts()) {
    this.logger.error("Agent merge conflicts detected", {
      conflicts: merged.getConflicts()
    });
    // Apply resolution strategy
  }

  return {
    kind: 'inject',
    content: merged.accumulatedText()
  };
}
```

#### References

- [Git 3-Way Merge](https://en.wikipedia.org/wiki/Merge_(version_control)#Three-way_merge)
- [diff3 Algorithm](https://www.gnu.org/software/diffutils/manual/html_node/diff3-Merging.html)
- [Structural Sharing in Persistent Data Structures](https://sinusoid.es/immer/introduction.html)
- [Calibrate Agent Decision Trees](../../@calibrate/calibrate-ndk/docs/parallel-nested-agent-decision-tree.md)

---

## Conclusion

Git-style 3-way merge transforms agent speculation from **imperative accumulation** to **declarative version control**. Each agent creates a branch, the system merges them structurally, conflicts are detected automatically, and the result preserves architectural intent.

This is the missing piece for multi-agent LLM composition without KV cache pollution.

**Status**: Ready for implementation in Sprint 7
**Priority**: HIGH (blocks production multi-agent workflows)
**Complexity**: Medium (builds on existing diff infrastructure)
