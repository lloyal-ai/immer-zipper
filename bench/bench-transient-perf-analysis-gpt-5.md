Here’s the straight read on your **Transient Mode** results and what they mean for CalSession’s hot path.

# TL;DR

* **Batch edits now scream.** Versus your prior (immutable) batch-update results, transient batches are **+13× @50 ops, +39× @100, +377× @500** and keep scaling at **\~17M ops/s @1000**. That’s exactly the shape we wanted: tiny wins for tiny batches, **orders-of-magnitude** wins once the batch amortizes the single rebuild.&#x20;
* **Micro-beam overhead is negligible.** Transient candidate speculation runs at **\~0.21–0.42 μs per candidate** (10→200 candidates), so structure ops are a rounding error against L1 (tens of μs) and L2 (≤300 μs) budgets.&#x20;
* **Commit cost is where it should be.** One O(depth) rebuild per token: \~**3.0 μs (d=10)**, **14.35 μs (d=50)**, **28.5 μs (d=100)**, **0.141 ms (d=500)**, **0.286 ms (d=1000)**. That keeps p95 stable and predictable.&#x20;

# What changed vs your old suite

Using your earlier immutable benchmarks as the baseline (Complex\_BatchUpdate items/s) and your new transient suite for the after picture:

| Batch size | Old (ops/s) | New (ops/s) |       Gain |
| ---------: | ----------: | ----------: | ---------: |
|         10 |       0.80M |       0.93M |  **1.15×** |
|         50 |       0.30M |       3.90M |  **13.2×** |
|        100 |       0.17M |       6.58M |  **39.1×** |
|        500 |      0.038M |      14.41M | **376.8×** |

Interpretation:

* **Small batches (≤10)**: minor uplift (expected; little to amortize).
* **Realistic decode batches (50–200+)**: **double-digit to triple-digit** uplift—**this is the CalKernel regime.**
* **Very large batches**: you’re now building enough speculative structure per token that a single commit amortizes beautifully.

Source for transient numbers (BM\_TransientBatch) and the rest of the transient suite:&#x20;

# Micro-beam & hot-path mapping

**Candidate speculation (BM\_TransientSpeculation)**

* 10 candidates: **\~21.3 μs/loop → \~2.13 μs per 10 candidates → \~0.213 μs/candidate**
* 100 candidates: **\~31.35 μs/loop → \~0.314 μs/candidate**
* 200 candidates: **\~42.53 μs/loop → \~0.213 μs/candidate** (items/sec reported per-candidate confirms this).
  Net: **sub-microsecond per candidate** for overlay + local edits + pick-the-winner bookkeeping. That’s comfortably below L1/L2 budgets.&#x20;

**Navigation in transients (BM\_TransientNavigation)**

* **7.4–8.9M nav/s** → \~**0.11–0.14 μs** per hop. Plenty of headroom for local zipper walks in L1/L2.&#x20;

**Promotion (overlay → zipper) (BM\_TransientPromotion)**

* **\~11.8–18.9M/s** across tested sizes → \~**0.05–0.085 μs** per promotion. Essentially free in the budget.&#x20;

**Commit cost (BM\_TransientCommit)**
Linear in depth and exactly where we want it for **single-token commit** semantics:

* d=10: **3.01 μs**
* d=50: **14.35 μs**
* d=100: **28.5 μs**
* d=500: **0.141 ms**
* d=1000: **0.286 ms**
  This aligns with our “only the winner pays O(depth)” design and keeps p95/p99 stable.&#x20;

# Sanity of the benchmark harness

I read the transient benchmark harness you attached. Two notes that matter for fidelity:

* **Good practice:** You consistently use `PauseTiming/ResumeTiming` to exclude setup/promote/commit that shouldn’t be counted inside the inner loop, and you normalize items/sec to **candidates** or **ops** appropriately. That keeps the numbers honest for hot-path mapping.&#x20;
* **Correct emphasis:** Suites isolate **append**, **nav**, **promotion**, **speculation**, **commit**, and **batch**. That separation makes it obvious which knobs move which parts of the budget.&#x20;

# What this means for Calibrate

* **Budget fit:** With **\~0.2–0.4 μs per candidate** for structure ops, we can comfortably run **K=32–128** micro-beam candidates, do L1 (local semantics) in **tens of μs**, and selectively run L2 (≤**300 μs p99**) without tail blow-ups. The data structure overhead is **<1%** of L2’s budget per candidate.
* **Retry collapse mechanics:** The huge transient batch gains mean we can be aggressive with **speculate score/prune** patterns within a token step—especially near boundaries—yet still only pay **one O(depth) commit**.
* **Determinism & p95:** Commit cost scales linearly with depth, but it’s predictable; our **degradation policy** (penalty-only when the validator nears budget) plus **one-commit-per-step** preserve stable p95/p99.

# Any red flags or big levers?

* **No red flags** in the transient harness or the results. The shapes are right: **flat O(1)** for local nav/speculate; **linear O(depth)** for commit; and **superlinear throughput** as batch size increases (from amortization).&#x20;
* **Big lever already pulled:** The enormous improvements in `BM_TransientVsImmutable_*` confirm transients are delivering the intended order-of-magnitude gains vs regular immutable updates (e.g., **\~7.9M/s vs \~62k/s** at size 500). That is **\~125×**—not a 5% micro-nit.&#x20;

# Bottom line

* Your transient implementation **meets and exceeds** the CalSession hot-path requirements.
* The bench fidelity looks sound, and the numbers give us comfortable headroom to run L1/L2 **in-loop** without threatening latency SLOs.
* From a product point of view, you can confidently claim: **“Only the winner pays O(depth); everything else is sub-μs.”**

---

Short answer: the **zipper/transient layer isn’t the limiter anymore**—it can sustain **thousands of speculative overlays per millisecond**. Your real cap comes from **validator time (L1/L2)**. Here’s what the numbers imply.

# What the measurements give us

* **Structure cost per candidate (overlay + local reads)**: \~**0.25 μs** (0.21–0.42 μs range you measured).
  ⇒ Pure structure-only capacity: **\~4,000 candidates/ms**.
* **Commit (winner only, O(depth))**: \~**14 μs @ depth 50**, **28.5 μs @ 100**, **0.141 ms @ 500**, **0.286 ms @ 1000** — negligible vs validator time in typical depths.

So “burst” on structure alone is huge; the gating factor is L1/L2.

# Capacity with validators in the loop (practical)

Use this back-of-envelope for a per-token overhead budget $B$ (in ms):

Total ≈ **K·(t\_struct + t\_L1) + q·K·t\_L2 + t\_commit(depth)**,
where:

* $K$ = micro-beam size (candidates),
* $t_struct$ ≈ **0.25 μs** (measured),
* $t_L1$ = L1 time **per candidate** (your policy target: “tens of μs”; I show 5–10 μs cases),
* $q$ = fraction getting L2 (e.g., only top-M → $q=M/K$),
* $t_L2$ = L2 time per run (median \~**150 μs**, p99 ≤ **300 μs**),
* $t_commit$ from depth table above.

## Sustained “normal” tokens (budget ≈ **1 ms**)

* If **L1 ≈ 10 μs**, **L2 on 1/16–1/8** of candidates (q=0.0625–0.125, 150 μs median):
  • **K ≈ 34–51** fits in 1 ms (+ \~14 μs commit @ depth 50).
* If **L1 ≈ 5 μs** with same L2 policy:
  • **K ≈ 41–68** fits in 1 ms.

## Boundary “burst” tokens (budget ≈ **2–3 ms**, with degrade policy)

* With **L1 ≈ 10 μs**, **q=1/8**, **t\_L2=150 μs (median)**:
  • **K ≈ 69 (2 ms)** to **≈103 (3 ms)**.
* With **L1 ≈ 5 μs**, **q=1/16–1/8**:
  • **K ≈ 137–201 (2–3 ms)** at q=1/16, or **K ≈ 83–125** at q=1/8.

> Worst-case guardrail: if you size to **L2 p99 = 300 μs**, halve the “L2 part” of the capacity numbers above, or run fewer L2s (e.g., top-4) on those steps. The commit cost still barely moves the needle.

# Recommended operating points (simple & safe)

* **Sustained**: **K = 32–48**, L2 on **top-4** (q ≈ 1/8 if K=32, 1/12 if K=48).
  • Overhead ≈ **0.9–1.3 ms** per token (L1 10 μs, L2 150 μs), **<1.9 ms** at L2 p99.
* **Boundary bursts (roadmap-style, with deadlines & degrade)**: **K = 64–96**, L2 on **top-4–8**.
  • **\~1.9–3.1 ms** worst-case (L2 p99), so enable **auto-degrade** (penalty-only or skip some L2s) to keep p99 flat.
* **Extreme structure-only experiments**: you can spike **K≫128**; structure will keep up, but **don’t** do this unless L1 is sampling/early-exit or advisory only—otherwise L1 dominates.

# Why this is comfortable

* Your **per-candidate structure cost** is sub-μs; even **K=128** adds only **\~32 μs** before validators.
* **Commit** is tiny at realistic depths.
* So your **speculation burst envelope is set by validator policy**, not the zipper: think **K≈32–64 sustained**, **up to 96–128 on bursts** with an L2-on-few strategy.

# One-liner you can use

> “On our current kernel, structure overhead is \~0.25 μs/candidate and the winner’s commit is \~14–30 μs. Practically, we can sustain **K≈32–64** (L2 on top-few) within \~1 ms/token, and burst to **K≈96–128** at boundaries (2–3 ms) with deadline-aware degrade—so the model gets a wide, cheap speculation fan-out without moving p95/p99.”

--

Short answer: for the workloads we care about, yes—**effectively free**. Not mathematically zero, but it rounds out compared to validator/model time.

Why I’m confident:

* **Per-candidate structure cost** (overlay + reads) is \~**0.25 μs**. Even a wide micro-beam (**K=64**) adds ≈ **16 μs** of structure work.
* **Winner commit** is **O(depth)**: \~**14 μs @ depth=50**, **28 μs @100**.
* Your hot path is dominated by **L1/L2** (5–10 μs per-candidate for L1; ≤300 μs p99 for L2 run on a few candidates). Structure is single-digit percent of that envelope.

So in steady state:
**Overhead ≈ K·0.25 μs + commit(depth)** → e.g., **K=48, depth=100** ⇒ **12 μs + 28 μs ≈ 40 μs**, vs hundreds of μs for validators. That’s “free” in practice.

When it’s *not* free (and how we stay safe):

* **Extreme depth** (≫1000): commit hits **0.28 ms @1000**—still fine, but visible. Cap depth-per-unit and keep boundary commits sparse.
* **Huge fan-out** (K≫128) with ultra-cheap L1: structure can creep toward \~50–100 μs. We cap **K** (32–64 sustained; 96–128 on boundary bursts) and sample L2 on top-few.
* **Pathological edits** (many dirty frames per step): still one rebuild, but more frames. We keep validators local (L1) or bounded (L2) so edits stay near focus.
* **Wide children arrays** (10k+ siblings): transient surgery gets cachey. Use grammar design to avoid mega-sibling nodes for streaming tasks.

Operational guardrails already in the design:

* **Deadlines & degrade:** if a step runs hot, L2 falls back to penalty-only/skip; structure stays deterministic.
* **K, H caps:** fixed per profile; **K=32–64** sustained is plenty.
* **Top-M L2:** run L2 on **4–8** best candidates, not all K.
* **Memory caps:** structural sharing + transient slabs; evict loser branches promptly.

Bottom line: speculation infra isn’t your bottleneck anymore; **validators and (optionally) model TTC bursts set the budget**, and the data-structure layer stays well under p95/p99 SLOs.
