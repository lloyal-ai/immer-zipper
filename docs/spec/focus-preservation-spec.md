Here’s a clean, immer-native, and performance-aware **Focus Preservation v1.0 (spec)** that aligns with our Sprint-0 evidence and your push-backs. I’ve anchored every load-bearing claim in the official immer docs.

# Focus Preservation v1.0 (spec)

## 0) Scope and goals

* **In-scope (Sprint 2)**: preserve logical focus across edits (insert/remove/replace/append/move) performed inside an overlay; resolve the new focus (index and path) at `commit()`, rebuild the spine to the root, and return a new immutable root.
* **Out of scope (later sprints)**: cross-branch focus mapping, time-travel rebase, serialization of overlays, multi-root transforms.

**Why immer-native**
Focus is preserved by replaying edits against persistent vectors of children; we rely on structural sharing and O(log N) updates of `flex_vector`/`vector`, and immutability of `box<T>` wrapping recursive nodes. These are the intended usage patterns of the library: immutable values with structural sharing and value semantics, and all mutations expressed as “return new value” operations. ([Sinusoides][1])

---

## 1) Dependencies & invariants

### 1.1 Memory policy (hot path vs boundary)

* **Internal operations** (overlay, index remaps, spine rebuild): `HotPathMemoryPolicy = memory_policy<unsafe_free_list_heap_policy<malloc_heap>, unsafe_refcount_policy, no_lock_policy, no_transience_policy>`. Justification: default policy uses **thread-safe** refcounting; we measured \~2× overhead vs unsafe in tight loops. The docs confirm the default uses thread-safe refcounting and that an **unsafe\_refcount\_policy** exists for single-threaded hot paths. ([Sinusoides][2])
* **Publication boundary** (e.g., `publish_root`, background readers): wrap the boxed root in `immer::atom<box<Node, SharedMP>>` to get thread-safe publication semantics while keeping internal hot loops fast. The docs define `atom<T>` as a thread-safe box with the caveat that using a thread-unsafe refcount policy inside makes the atom itself unsafe. ([Sinusoides][3])

> Note: assignment (`operator=`) on variables is the only mutating operation and **is not thread-safe**; all container methods are `const` and are thread-safe to share. This informs our boundary design (publish/replace whole roots). ([Sinusoides][1])

### 1.2 Container choices

* **Children**: `immer::flex_vector<handle, HotPathMP>` for O(log N) insert/erase and cheap concatenation; convertible from `vector` in O(1) when needed. The docs show `flex_vector(vector)` is O(1). ([Sinusoides][4])
* **Node**: `struct Node { ...; flex_vector<box<Node>> children; }` with recursion enabled by `box<T>`; `box<T>::update` returns a new box by applying a pure function. ([Sinusoides][4])
* **Path**: **Sprint-1/2** keeps `InlinedVector<Breadcrumb,64>` (zero allocations ≤64); we may migrate to `immer::vector<size_t>` later when path sharing/branching pressure appears.

---

## 2) Types (public surface; names illustrative)

```cpp
template<typename Node>
class Zipper {
public:
  using node_type    = Node;
  using handle       = immer::box<Node, HotPathMP>;
  using children_t   = immer::flex_vector<handle, HotPathMP>;

  // Navigation (already present)
  Zipper down(size_t i) const;
  Zipper up() const;
  Zipper left() const;
  Zipper right() const;

  // Overlay lifecycle
  Zipper begin_overlay() const;          // no-op if already begun
  bool   has_overlay() const;
  Zipper discard_overlay() const;
  Zipper commit() const;                 // applies edits, remaps focus, rebuilds to root

  // Edits (single Zipper identity during speculation)
  Zipper with_focus(handle h) const;     // replace focus node
  Zipper insert_child(size_t idx, handle h) const;
  Zipper remove_child(size_t idx) const;
  Zipper append_child(handle h) const;
  Zipper move_child(size_t from, size_t to) const;

  // Accessors
  const Node& focus() const;
  const handle& root() const;
  size_t depth() const;
};
```

---

## 3) Overlay model

### 3.1 Representation

```cpp
struct TransientOverlay {
  struct Edit {
    enum class Op { Insert, Remove, Replace, Append, Move };
    size_t idx, idx2;   // idx2 used by Move
    handle val;         // for Insert/Replace/Append
  };

  // Edits are captured in order and replayed on commit
  immer::flex_vector<Edit, HotPathMP> edits;

  // Focus index bookkeeping
  size_t original_focus_idx;  // index at overlay start
  size_t current_focus_idx;   // remapped after each edit

  // Optional staged focus node replacement
  std::optional<handle> staged_focus;

  // (Optional) batch append cache (can be dropped if premature)
  immer::flex_vector<handle, HotPathMP> batched_appends;
};
```

**Why `flex_vector` for edits?** It is the native persistent sequence with O(log N) inserts/erasures and efficient concatenation, suitable for complex edit logs without reinventing structures. ([Sinusoides][4])

### 3.2 Edit API (no intermediate Zipper allocations)

* Each editor method appends an `Edit` and updates `current_focus_idx` via **local remap** (Section 4), returning a *new Zipper with the same overlay identity* (persistent Zipper, but path/overlay are shared structurally).
* No in-place mutation of the underlying persistent containers; all transformations produce new values, as intended by immer’s design. ([Sinusoides][1])

---

## 4) Focus remapping algorithm

### 4.1 Local remap on each edit (overlay-time)

Let `fi` be `current_focus_idx` before the edit.

* **Insert(i)**
  If `i <= fi`, then `fi' = fi + 1`; else `fi' = fi`.
* **Append**
  No change if appending after focus (`fi' = fi`).
* **Remove(i)**
  If `i < fi`, then `fi' = fi − 1`;
  If `i == fi`, focus now points to the “next logical” item:
  `fi' = min(fi, new_size−1)` and mark “focus\_touched=true”.
* **Replace(i)**
  If `i == fi`, focus stays at `fi' = fi` but we mark `focus_touched=true` (content changed).
* **Move(from,to)**
  Remove remap then insert remap in a single step:

  * Compute `fi1` after removing at `from`
  * Compute `fi2` after inserting at `to'` (where `to'` is `to` adjusted if `from < to`)
  * Set `fi' = fi2`.

We apply this incrementally for each appended edit and keep `current_focus_idx` up to date. These rules are standard index arithmetic over persistent vectors; we rely on immer’s O(log N) semantics only at **commit** time when we actually rewrite children. ([Sinusoides][4])

### 4.2 Commit-time authoritative remap

At `commit()` we deterministically replay the log on the **focus parent’s** children to compute:

1. **new children**; 2) **new focus index**; 3) **new focus handle** (if focus moved or was replaced).

All transformations are expressed as:

* `children = children.insert(i, h)`
* `children = children.erase(i)`
* `children = children.set(i, h)`
* `children = children.push_back(h)`

These are precisely the persistent operations immer provides with logarithmic cost and structural sharing. ([Sinusoides][4])

---

## 5) Commit algorithm

### 5.1 Outline

1. **Resolve focus parent**: from `path_` and `focus_`.
2. **Apply edits** to the parent’s `children_t` in order, producing `children'` and final `focus_idx'`.
3. **Produce new focus handle**:

   * If `staged_focus` present → `focus' = *staged_focus`
   * Else if focus survived → `focus' = children'[focus_idx']`
   * Else (removed & no successor) → focus becomes parent (explicit policy).
4. **Rebuild spine to root**: Walk path upward, replacing the changed child at each ancestor using `.set(index, child)` to produce new parents. This is **O(depth)** and leverages structural sharing precisely as immer intends persistent updates to be expressed. ([Sinusoides][1])
5. **Return** new `Zipper` with `root'` and focus resolved; clear overlay.

### 5.2 Complexity & sharing

* Each child-level edit is **O(log N)** (vector trie path copy), sharing the rest of the structure. The spine rebuild is **O(depth)** (one set per ancestor). Immer’s design explicitly calls out that operations return new values and reuse unchanged structure (“structural sharing”). ([Sinusoides][1])

### 5.3 (Optional) transient fast-path

For **large batches** on a single parent (many edits), we may:

* Convert `children` → `flex_vector_transient`, perform a batch, then `.persistent()` back. Conversions are O(1) and designed for “do many ops, then persist” patterns; the design doc shows transient round-trip as O(1) and beneficial only for multiple mutations. ([Sinusoides][1])
  Policy: only enable when `edits.size() >= TRANSIENT_THRESHOLD` to avoid premature optimization.

---

## 6) Boundary publication (optional CI gate)

When we publish a new root to other threads:

* Store/replace inside `immer::atom<box<Node, SharedMP>>` and use `atom.update(fn)` or `store` to swap roots atomically. The docs define `atom` semantics and note the purity requirement for its `update` function. ([Sinusoides][3])
* CI **publish-root** gate (optional): ensure `atom` publication overhead is within X% of hot-path + refcount fence (configurable), because default refcounting is atomic and heavier; the docs confirm default refcounting is atomic (**thread-safe**). ([Sinusoides][2])

---

## 7) Edge-cases & policies

* **Focus removed**: if the last child was removed and there’s no successor, fallback to `parent` (policy `OnRemoved::Parent`), else to nearest surviving sibling (policy `OnRemoved::Nearest`). Keep as enum for tests.
* **Multiple edits around focus**: master remap rules (4.1) are applied edit-by-edit; commit replays to be authoritative.
* **Moves creating no-ops**: moving an item to the same slot is a no-op (coalesced out).
* **Index out of range**: edits become **total functions** → quietly ignored (logged as skipped) to enable batch application without exceptions.

---

## 8) Test plan (Sprint-2)

1. **Determinism**: same edit log → same new focus/path/root identity; include path-identity assertions via `identity()` helpers where available. ([Sinusoides][4])
2. **Structural sharing**: count nodes shared before/after single insert/remove near focus; ensure large majority shared (sanity check). (Supports the structural sharing guarantee.) ([Sinusoides][1])
3. **Complexity**: micro-bench `insert/erase/set` against `flex_vector` sizes (10, 100, 1k, 10k) to validate o(log N) trend. ([Sinusoides][4])
4. **Transient threshold**: for ≥K edits on one parent, ensure transient path is faster than persistent path by configurable margin (docs: use transients when doing “batches of updates”). ([Sinusoides][1])
5. **Removal policy**: verify `OnRemoved::Parent` vs `Nearest` behaviors with exhaustive small-N cases.
6. **Thread-safety boundary**: publish via `atom` and hammer readers/writers; docs: atom is thread-safe if using thread-safe refcount policy. ([Sinusoides][3])

---

## 9) CI gates

* **Complexity trend**: GBench regressions on focus-parent edits (insert/erase/move) at sizes \[10,100,1k,10k]; fail if slope deviates from o(log N) envelope.
* **HotPath vs Shared overhead**: assert **relative** overhead of SharedMP (publication) vs HotPathMP stays within agreed budget (not an absolute ceiling). Docs: default refcount is atomic; unsafe exists for single-threaded hot loops. ([Sinusoides][2])
* **Determinism**: fixed-seed edit logs produce identical root identities & focus indices across runs.

---

## 10) Worked example (commit on parent with mixed edits)

Given parent children `[A,B,C,D]`, `focus_idx=2 (C)` and edits:

1. `Insert(1, X)`
2. `Remove(2)`    // removes original B if applied after 1, else C before 1
3. `Move(3→1)`
4. `Replace(2, Y)`

We apply 4.1 remap rules as we append edits; `commit()` then replays on the parent’s `flex_vector` (O(log N) each) and rebuilds ancestors to the root (O(depth)) using `.set()`. All steps produce new values and preserve sharing of untouched structure, exactly the immer style. ([Sinusoides][1])

---

### Why this is “immer-first” and not premature optimization

* We use **immer containers and APIs everywhere** (`box`, `flex_vector`, transients) and lean on persistent semantics and structural sharing as primary mechanisms. ([Sinusoides][4])
* We keep performance-critical **policy** decisions where they belong (HotPath vs Shared) instead of bespoke container rewrites; the docs explicitly separate policy knobs like refcount and heaps. ([Sinusoides][2])
* We reserve transients for bona-fide batches in one parent, as recommended by the maintainers (O(1) conversions, use only if doing many changes). ([Sinusoides][1])

If you want, I can drop this into the repo as `docs/spec/focus-preservation-v1.md` and add a minimal GBench + GoogleTest suite scaffolding that mirrors the CI gates above.

[1]: https://sinusoid.es/immer/design.html "Design — immer 0.0.0 documentation"
[2]: https://sinusoid.es/immer/memory.html "Memory management — immer 0.0.0 documentation"
[3]: https://sinusoid.es/immer/utilities.html "Utilities — immer 0.0.0 documentation"
[4]: https://sinusoid.es/immer/containers.html "Containers — immer 0.0.0 documentation"
