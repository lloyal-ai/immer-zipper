Here’s a tight, practical spec for what the zipper should expose **now** so that **CalSession** can build a full history API later without touching the commit hot path.

---

# Zipper: Minimal History Enablers (Production v1.0)

## Goals (zipper-level)

* Keep `commit()` fast and unchanged.
* Provide just enough **read-only** surfaces and utilities so CalSession can:

  * take snapshots when it wants (with or without diffs),
  * enumerate and rewind by **monotonic commit id**,
  * attach telemetry/branch metadata cleanly,
  * compute diffs **on demand**.

## What you already have

* `snapshot()`, `restore(id)`, `snapshot_count()`, `oldest_snapshot_id()`, `newest_snapshot_id()` (ring=100).
* Internal `compute_deltas_from_previous()` and `compute_tree_diff(...)`.
* `CommitTelemetry last_commit_telemetry() const`.
* A monotonic `root_epoch_counter_` incremented in `commit()` (not exposed).

## The gaps to fill (zipper surface only)

### A) Stable identifiers & metadata

1. **Expose the monotonic commit id**

```cpp
uint64_t commit_id() const;   // returns the current root epoch (monotonic)
```

2. **Stamp snapshots with commit id and branch**

* Extend `struct Snapshot` to include:

```cpp
uint64_t commit_id;        // == commit_id() at the time of snapshot
std::string branch;        // current_branch_ at capture time
```

> Why: lets CalSession key history by commit id (audit, rewind, charts), and correlate to branch without peeking inside zipper internals.

### B) Cheap snapshot without diffs (keep diffs as a feature)

3. **Add a no-diff snapshot**

```cpp
uint64_t snapshot_without_diff() const; // same ring behavior; deltas empty
```

> Why: CalSession can enable **auto-snapshot** safely without paying diff traversal every step. The existing `snapshot()` remains the “with diffs” variant.

### C) Visibility/peeking without restore

4. **Snapshot metadata access (read-only)**

```cpp
struct SnapshotMeta {
  uint64_t snapshot_id;
  uint64_t commit_id;
  std::string_view branch;
  size_t focus_path_len;
  bool has_diff;          // deltas_from_previous non-empty
};

std::optional<SnapshotMeta> get_snapshot_meta(uint64_t snapshot_id) const;
std::vector<SnapshotMeta>   list_snapshots() const; // newest→oldest or oldest→newest
```

> Why: CalSession (and tools) can enumerate, index, and build UX without mutating state.

### D) On-demand diffs (public, pure)

5. **Public diff helpers (const; zero side effects)**

```cpp
// Compute a fresh diff between two snapshot roots (does not mutate ring).
immer::vector<Snapshot::Delta, HotPathMP>
diff_between(uint64_t snapshot_a, uint64_t snapshot_b) const;

// Optionally: expose the generic form for non-snapshot handles
immer::vector<Snapshot::Delta, HotPathMP>
diff_roots(const handle& a, const handle& b) const;
```

> Why: CalSession can compute diffs for CI/incident runs only when needed. Keeps feature available without auto-cost.

*(If you prefer to keep the zipper’s diff internals private, provide just `diff_between(a,b)` and leave `diff_roots` out.)*

### E) Focus-path utilities (pure)

6. **Export current focus path indices**

```cpp
absl::InlinedVector<size_t, 64> focus_path_indices() const;
```

> Why: lets CalSession store path snapshots alongside external telemetry, or validate paths out-of-band.

---

## Nice-to-haves (non-blocking)

* **Configurable ring size** (constructor arg or setter with clear semantics about eviction); otherwise keep 100.
* **Peek snapshot root** (read-only handle) for analytics tools:

```cpp
std::optional<handle> snapshot_root(uint64_t snapshot_id) const;
```

(You already expose `root()` for “now”; this would help for “then” without `restore()`.)

---

## Semantics & complexity (unchanged hot path)

* `commit()` remains exactly as-is; **no auto-snapshot inside commit**.
* `snapshot_without_diff()` cost: \~**O(d)** to copy indices + ring store.
* `snapshot()` cost: \~**O(changed\_subtree)** (keep for CI/debug).
* `restore(id)` cost: \~**O(d)** to replay focus path (as today).
* Memory: bounded by `ring_size × (d + k_parent_edits)` new nodes retained via structural sharing.

---

## Backward compatibility

* Don’t remove existing `snapshot()`/`restore()`/metadata.
* Add fields to `Snapshot` (commit\_id, branch) in a backward-compatible way.
* Keep `next_snapshot_id_` behavior; it remains independent from `commit_id()` (CalSession can choose which id to use as primary).

---

## How CalSession will use this (illustrative)

```cpp
// After commit:
auto id = zipper.commit_id();
if (cfg.auto_snapshot) zipper.snapshot_without_diff();

// For audit/analytics:
auto metas = zipper.list_snapshots();
for (auto& m : metas) {
  // join m.commit_id with kernel telemetry, branch, etc.
}

// On incident spike:
auto slow = pick_suspicious_commit_id();
auto sid  = /* map commit_id -> snapshot_id from metas */;
auto diff = zipper.diff_between(sid-1, sid);

// Rewind:
zipper.restore(sid);
```

---

## Why this is the right split

* Zipper exposes **stable ids, cheap capture, and pure utilities**.
* CalSession owns **policy** (when to snapshot, whether to keep diffs, undo/redo UX).
* No risk to the commit hot path; no state-machine in zipper.
* You retain full flexibility to grow history features later without changing zipper ABI again.

If you want, I can mark the exact lines to touch in your current `zipper.hpp` (fields to add in `Snapshot`, public method declarations, and minimal implementations for `snapshot_without_diff()`, `commit_id()`, and `get_snapshot_meta()`), but the above is the complete zipper-side spec your session layer needs.
