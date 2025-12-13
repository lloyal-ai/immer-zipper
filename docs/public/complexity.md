# TL;DR

**Locality-bound persistent zipper** — **O(1)** per nav hop; **O((d+k)·log f)** per commit (d = focus→root depth, k = edits on the focused parent, f = local fan-out).
With bounded f and bounded d (your boundaries), that’s effectively **O(1)** for reads and **O(log N)**–ish for writes in balanced trees (since d≈log\_f N). Memory on commit is **O(d)** via structural sharing; nav is allocation-free.


N = total nodes, f = local fan-out (children per node), d = depth from focus → root, k = edits staged on the focused parent, m = number of navigation steps in a walk.

# Zipper Operation Complexity (Big-O)

| Area                     | Operation                                          |                   Time |             Space (ephemeral) | Notes                                                                                                                                                                                                 |
| ------------------------ | -------------------------------------------------- | ---------------------: | ----------------------------: | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **Navigation**           | `up()`, `down(i)`, `left()`, `right()`             |      **O(1)** per step |                          O(1) | Read-only pointer/offset hop; random access to child is O(1). A walk of m steps is **O(m)** and essentially independent of N.                                                                         |
|                          | `seek_first/last_sibling`                          |                   O(1) |                          O(1) | Uses index + parent size.                                                                                                                                                                             |
|                          | Path/breadcrumb read (depth, index, ancestors\[k]) |                   O(1) |                          O(1) | Stored in `lloyal::InlinedVector` (no allocs on hot path).                                                                                                                                              |
| **Overlay (pre-commit)** | `begin_overlay()` / `discard_overlay()`            |                   O(1) |                          O(1) | Starts/clears a tiny edit log + optional modified focus.                                                                                                                                              |
|                          | `append/insert/remove/replace` (log only)          |               **O(1)** |                          O(k) | You’re just recording edits; no structural change yet.                                                                                                                                                |
| **Commit (CalCommit)**    | `commit()` with k parent-local edits               | **O((d + k) · log f)** | **O(d)** new persistent nodes | Applies normalized edits on the focused parent (each flex\_vector op is O(log f)), then rebuilds the ancestor spine to root (one flex\_vector update per level). Structural sharing makes space O(d). |
|                          | `commit()` with k = 0 (no edits)                   |                   O(1) |                          O(1) | No rebuild when the overlay is empty (should short-circuit).                                                                                                                                          |
| **Focus preservation**   | Rebuild breadcrumb/path to same logical node       |               **O(d)** |                          O(1) | Pure nav recomputation after the spine is rebuilt. If disabled and you snap to root, also O(1) but worse UX.                                                                                          |
| **Transient batching**   | persistent ↔ transient enter/exit                  |                   O(1) |                          O(1) | Use only when batching many edits on the **same parent**; per edit remains O(log f), but constants drop.                                                                                              |
| **Snapshots / versions** | Take snapshot of root                              |                   O(1) |                          O(1) | Pointer capture; costs materialize later on commit via the usual O(d).                                                                                                                                |
| **Queries**              | `size(children)`, `child(i)`, `is_root/leaf`       |                   O(1) |                          O(1) | Backed by parent handle + index.                                                                                                                                                                      |

# How this matches the benches (sanity)

* **Navigation:** flat across Small/Medium/Large payloads → **amortized O(1)** per hop; total walk cost scales with m, not N.
* **Parent-local updates:** overlay ops are \~constant; the jump at commit follows the expected **log-fan-out** factor and linear in (d + k), with p99 still well inside your μs budgets.

# Practical guidance

* Keep validators to **bounded walks** (small m) and parent-local edits (small k).
* If k is large on one parent, flip to transient for that parent only.
* Prefer earlier boundaries to cap d during long units (reduces both time and space on commit).
* Record (d, k, f) in telemetry; regressions should show up as slope changes vs `(d + k)` or step-wise shifts when f changes.
