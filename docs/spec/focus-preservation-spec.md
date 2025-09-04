# Focus Preservation (Perf-Preserving) — CalSession/Immer-Zipper

> **Note**: This specification covers focus preservation only. For bulk edit optimization, transient usage, and other performance features, see [v2.md](v2.md).

## 0) Scope & goals

Preserve the **logical focus** (cursor) across `commit()` so that the returned zipper remains at “the same place” in the tree as before commit, without changing our asymptotics:

* **Nav:** O(1) per hop (Huet zipper property). ([gallium.inria.fr][1], [st.cs.uni-saarland.de][2], [Cambridge University Press & Assessment][3])
* **Commit:** O((d+k)·log f) where d = depth focus→root, k = edits at the focus’s parent, f = local fan-out (from `flex_vector`). ([sinusoid.es][4], [public.sinusoid.es][5])
* **Extra work for focus preservation:** +O(d) path rebuild (pure navigation), which does not change the overall class. ([gallium.inria.fr][1])

## 1) Definitions

* **Breadcrumb path**: stack of crumbs (parent handle + child index) from root to focus, held in `absl::InlinedVector` sized for our p95 depth (zero allocs on hot path). ([abseil.io][6], [ROS Documentation][7])
* **Overlay**: per-step edit log (insert/remove/replace/append) scoped to the **focused parent**; no I/O; normalized at commit.
* **Node-focus mode (v1.0)**: Focus preservation where the focus stays on the same node instance after commit. Breadcrumb indices remain unchanged since edits apply to the focused node's children, not the parent's children.
* **Child-focus mode (future)**: Focus preservation where the focus tracks a specific child position within its parent container, requiring index remapping when siblings are modified.
* **Logical focus**: In node-focus mode, the same node instance. In child-focus mode, the node that a user would consider "the same place," defined by the **post-edit index remap** at the focused parent plus unchanged ancestor indices.

## 2) Invariants

1. After `commit()`, the zipper’s focus and breadcrumb path refer to the **remapped logical location**.
2. If the focused child was **removed**, behavior follows a **policy** (see §6).
3. Replay determinism: identical inputs (logits tape + seeds + overlay) → identical path and focus after commit.

## 3) Complexity & budgets (unchanged)

* `flex_vector` child ops (`set/insert/erase`) are **O(log f)**; concatenate/slice/log-ops are logarithmic in size. ([sinusoid.es][4])
* Rebuilding the ancestor spine performs one such op per level → **O(d·log f)**; applying k parent-local edits adds **O(k·log f)**; total **O((d+k)·log f)**. ([public.sinusoid.es][5])
* Focus-path rebuild is bounded **O(d)** with O(1) per hop (zipper property). ([gallium.inria.fr][1])
* Optional transient batching is **O(1)** to enter/exit; keeps the same asymptotics, improves constants for many edits on one parent. ([Clojure][8])

## 4) Commit algorithm (with focus preservation)

**Inputs**: `root`, `path[0..d-1]` (crumbs), `focus`, `overlay` (edits for focus’s parent).
**Outputs**: `root'`, `path'`, `focus'` preserving logical location.

1. **No-op short-circuit**
   If `overlay.empty()` → return `(root, path, focus)` unchanged. O(1).

2. **Normalize edit order (determinism & index stability)**
   Sort the parent-local edits into:
   **removes (desc) → replaces (asc) → inserts (asc) → appends**.
   This prevents index drift when multiple edits touch the same parent. (Standard approach for persistent vectors.) ([public.sinusoid.es][5])

3. **Compute post-edit index remap**
   From the normalized sequence, compute a **pure function** `remap(old_index) -> new_index|Removed`. (This is O(k).)

4. **Apply edits at focused parent**
   Use persistent `flex_vector` ops to produce the new children array in **O(k·log f)**; materialize the updated parent node.

5. **Rebuild ancestor spine**
   Bubble the changed child handle up to the root: one `set` per ancestor → **O(d·log f)**.

6. **Derive the post-commit focus target**

   * **Node-focus mode (v1.0)**: Focus remains on the same node instance. Breadcrumb indices unchanged since edits apply to focused node's children.
   * **Child-focus mode (future)**: If the original focus child still exists: `target_index = remap(old_index)`. If **Removed**: apply policy (Nearest/Parent; §6) to choose a valid sibling or the parent as new focus.

7. **Rebuild breadcrumbs (focus preservation)**
   **Timing: Start `t_path_rebuild_us` measurement.**
   * **Node-focus mode**: Walk from `root'` down using unchanged breadcrumb indices to reconstruct `path'` and `focus'`.
   * **Child-focus mode**: Walk from `root'` down using ancestor indices (unchanged) and `target_index` at focused parent level.
   * Cost **O(d)** with O(1) per hop. ([gallium.inria.fr][1])
   * **Exception handling**: If focus promotion to parent required, clear path and set focus to parent.

8. **Return** `(root', path', focus')` with timing telemetry.

> **Net complexity:** unchanged **O((d+k)·log f)** for commit, plus **O(d)** nav to rebuild the path (subsumed in practice). ([sinusoid.es][4], [public.sinusoid.es][5])

## 5) Data & storage

* Breadcrumbs live in `absl::InlinedVector<Crumb, INLINE_DEPTH>`; choose `INLINE_DEPTH` to cover ≥p95 depth to avoid allocations on hot path (document your chosen value). ([abseil.io][6])
* The commit creates **O(d)** new nodes (structural sharing); no other allocations are introduced by focus preservation.

## 6) Focus-removed policies

### Node-Focus Mode (v1.0 Current Implementation)

In node-focus mode, the focus stays on the same node instance after commit. Focus removal policies only apply when the focused node itself becomes invalid (rare edge case):

* **Parent (node-focus default):** Promote focus to parent node when focused node becomes invalid
* **Exception handling:** Throws `FocusPromoteToParent` exception, caught by commit to set `focus_preserved = false`

### Child-Focus Mode (Future Implementation)

In child-focus mode, policies apply when a focused child position is affected by sibling edits:

* **Nearest (default):** pick right sibling if available, else left; stay at the same parent.
* **Parent:** promote focus to the parent node.

Each policy yields a single deterministic `target_index` (or "parent") given the normalized edits. Record which policy was used in telemetry.

### Policy Selection

Current implementation uses node-focus mode exclusively. Child-focus mode will be available in future versions for applications requiring position-based focus tracking.

## 7) Determinism & telemetry (CAR)

### Focus-Specific Telemetry Fields

Emit the following focus preservation metrics on each commit:

* **Focus tracking**: `focus_old_idx`, `focus_new_idx`, `focus_policy`
* **Focus state**: `focus_preserved` (bool) - false only when promoted to parent
* **Path metrics**: `t_path_rebuild_us` (wall time for breadcrumb reconstruction)
* **Path overflow**: `path_spilled` (bool) - true if breadcrumb path exceeded inline capacity

### Core Commit Telemetry (see v2.md for complete list)

* `depth_d`, `k_parent_edits`, `f_local` (scaling validation)
* `edit_normalized` (bool), `t_commit_us` (wall time)
* `root_epoch` (versioning for replay consistency)

### Focus Preservation Validation

* **Node-focus mode**: `focus_old_idx == focus_new_idx` (breadcrumb indices unchanged)
* **Child-focus mode**: `focus_new_idx` reflects post-edit index remap
* **Parent promotion**: `focus_preserved == false` and `focus_policy == Parent`

These fields ensure reproducible replays and validate focus preservation correctness across both current and future focus modes. (Background on persistent vectors: [cs.purdue.edu][9], [infoscience.epfl.ch][10])

## 8) SLO & gating

* **SLOs:** keep p99 commit within profile budgets (e.g., ≤300 µs at high depth; typical ≤150 µs).
* **CI gates:** include microbenches for `(d,k,f)` sweeps; assert linearity vs `(d+k)` and no allocs during path rebuild.

## 9) Safety & edge cases

### Focus Preservation Safety Mechanisms

* **Path overflow detection**: `path_spilled` telemetry tracks when breadcrumb path exceeds `INLINE_DEPTH` (64)
* **Defensive index clamping**: `guard_clamped` telemetry tracks when indices require clamping (indicates potential bugs)
* **Exception handling**: `FocusPromoteToParent` exception for graceful parent promotion with telemetry tracking
* **Debug validation**: Comprehensive invariant checking in debug builds with detailed error reporting

### Node-Focus Mode Safety

* **Breadcrumb consistency**: Validate that path rebuild reaches the same logical node
* **Focus instance preservation**: Ensure focus node handle identity preserved across commit
* **Path capacity**: Monitor inline vector spillage to optimize `INLINE_DEPTH` setting

### Child-Focus Mode Safety (Future)

* **Out-of-range indices**: guard and convert to `Removed` → policy applies.
* **Empty parent post-edits**: `Nearest` becomes "no right/left"; fall back to `Parent`.
* **Index remap validation**: Verify that remapped indices fall within valid range

### General Safety

* **Concurrent edits:** overlay is single-parent by contract; reject multi-parent overlays in the hot path.
* **Atomic updates**: State changes are atomic - either full success or no change on exception

## 10) Test plan (minimal but decisive)

### Node-Focus Mode Tests (v1.0)

* **Path invariant**: Random tree + random path + random normalized edits → after commit, `path'` replay down from `root'` lands exactly on `focus'`
* **Focus preservation**: Verify `focus_preserved = true` in normal cases, `= false` only on parent promotion
* **Breadcrumb stability**: Confirm `focus_old_idx == focus_new_idx` (indices unchanged in node-focus mode)  
* **Exception handling**: Test `FocusPromoteToParent` exception scenarios with proper telemetry
* **Path capacity**: Test deep trees to verify inline vector behavior and `path_spilled` detection

### Child-Focus Mode Tests (Future Implementation)

* **Removed cases**: Enumerate small parents; verify `Nearest`/`Parent` choices deterministically
* **Index remapping**: Test that `focus_new_idx` correctly reflects post-edit child position
* **Policy application**: Verify deterministic policy selection with consistent telemetry

### Common Test Scenarios

* **Asymptotics**: Sweep `(d,k,f)`; check linear fit of focus preservation time vs `d` (path rebuild cost)
* **Replay determinism**: Fixed seed/profile yields identical `path'/focus'` and focus telemetry
* **Timing validation**: Verify `t_path_rebuild_us` measurement accuracy and overhead bounds
* **Telemetry completeness**: All focus-specific telemetry fields populated correctly

### Focus Preservation Gate Tests

* **Structural sharing preservation**: Focus preservation must not impact commit sharing performance
* **No allocation hotpath**: Path rebuild within inline capacity should not allocate
* **Exception safety**: Partial commit failures leave zipper in valid state

---

### Why this preserves performance

* We keep the **zipper** for nav (O(1)/hop), so rebuilding a d-deep path is **O(d)** and allocation-free under inline breadcrumbs. ([gallium.inria.fr][1], [abseil.io][6])
* All structural changes stay in the `flex_vector` commit path—**logarithmic in fan-out** as per immer/RRB theory—so the complexity class of writes stays **O((d+k)·log f)**. ([sinusoid.es][4], [public.sinusoid.es][5])


[1]: https://gallium.inria.fr/~huet/PUBLIC/zip.pdf?utm_source=chatgpt.com "FUNCTIONAL PEARLS The Zipper - Inria"
[2]: https://www.st.cs.uni-saarland.de/edu/seminare/2005/advanced-fp/docs/huet-zipper.pdf?utm_source=chatgpt.com "FUNCTIONAL PEARL The Zipper - uni-saarland.de"
[3]: https://www.cambridge.org/core/journals/journal-of-functional-programming/article/zipper/0C058890B8A9B588F26E6D68CF0CE204?utm_source=chatgpt.com "The Zipper | Journal of Functional Programming | Cambridge Core"
[4]: https://sinusoid.es/immer/containers.html?utm_source=chatgpt.com "Containers — immer 0.0.0 documentation - sinusoid"
[5]: https://public.sinusoid.es/misc/immer/immer-icfp17.pdf?utm_source=chatgpt.com "Persistence for the Masses: RRB-Vectors in a Systems Language - sinusoid"
[6]: https://abseil.io/docs/cpp/guides/container?utm_source=chatgpt.com "Abseil Containers"
[7]: https://docs.ros.org/en/melodic/api/abseil_cpp/html/classabsl_1_1InlinedVector.html?utm_source=chatgpt.com "abseil_cpp: absl::InlinedVector< T, N, A > Class Template Reference"
[8]: https://clojure.org/reference/transients?utm_source=chatgpt.com "Clojure - Transient Data Structures"
[9]: https://www.cs.purdue.edu/homes/rompf/papers/stucki-icfp15.pdf?utm_source=chatgpt.com "RRB Vector: A Practical General Purpose Immutable Sequence"
[10]: https://infoscience.epfl.ch/record/169879/files/RMTrees.pdf?utm_source=chatgpt.com "RRB-Trees: Efﬁcient Immutable Vecto - Infoscience"
