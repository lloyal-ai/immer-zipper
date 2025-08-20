# Calibrate — Engineering Whitepaper

**A real-time agentic decoding kernel with Type-0 validation in the loop**

## 1. Introduction

Calibrate addresses the core failure mode of modern generation systems: **syntactically valid but semantically wrong** outputs. It embeds **Type-0 semantic validation** directly into sampling while sustaining hot-path budgets on CPUs/edge accelerators.

**Components**

* **CalSession** — persistent, immutable zipper over structured decode state (structural sharing, **time-travel**, **branching**, **episodic persistence**, **provenance**).
* **CalKernel** — agentic control loop proposing micro-candidates, running bounded validators, adjusting logits, and **committing one token** per step.

Grammar plugins make the system **grammar-agnostic** and supply frontier masks, proposal heuristics, and validators. **Type-0 validators** are **synchronous tools** designed for the hot path.

---

## 2. The Token/Semantic Bridge Problem

Parsers consume **strings**; validators require **meaning**; logits are distributions over **subword tokens**. Naively “parsing logits” fails: tokens don’t align with semantic units; validators need structured state; O(vocab) validation breaks p95.

**Design move:** treat decoding as **control**, not passive sampling.

---

## 3. Micro-Beam Control (Core Algorithm)

Per step:

1. **L0 frontier mask (μs):** compute **token-trie** of legal next tokens from current state.
2. **Top-K** from masked logits.
3. For each token $k \in K$:
   a. **Propose** H-token continuation $c_k$.
   b. **Fork** CalSession (value copy, no locks).
   c. **Apply** $c_k$; run validators within budgets:

   * **L1** (10s μs): cross-refs, symbol tables, time normalization, small caches
   * **L2** (≤150–300 μs): bounded subgraph checks, small catalogs, on-device RAG
     d. Convert outputs → **Δlogits\[k]** (or veto).
4. **Commit one token** (first token of winning proposal). Log **provenance**, repeat.

```
logits_t → L0(frontier mask) → masked logits
      └→ top-K
          └→ for each k:
               propose H tokens
               fork value session
               apply + L1/L2 validators (bounded)
               Δlogits[k]
      → sample/argmax(first token)
      → commit 1 token + provenance
      → next step
```

---

## 4. CalSession (State Kernel)

* Immutable zipper, **O(depth)** edits with structural sharing.
* **History/time-travel:** jump to prior states without reparsing.
* **Branching:** parallel futures and **compositional KPN** sub-pipelines; deterministic FIFO merge.
* **Episodic memory:** persist/restore sessions across runs.

**Microbenchmarks**

* Depth 10k: down \~**0.675 ms**; deep rebuild \~**2.94 ms**
* Value-mode edits: **≈3× faster** (1000 ops: 30,262 μs → 10,117 μs)
* Sibling navigation (1000): \~**0.203 ms**
* Structural sharing: **>95%** pointer identity on unmodified subtrees

---

## 5. Grammar Plugins & Validators

Plugins provide:

* **Frontier mask** (token-trie) from structured state.
* **Micro-proposal generator** (H=1…4).
* **Validators (Type-0)**: synchronous checks (semantic invariants, external state, bounded RAG).

**Examples**

* **Mermaid**: **acyclic graph** in-loop via bounded DFS on speculative nodes.
* **SQL**: enforce table/column existence against a small local schema.
* **Calendar**: enforce interval/attendee constraints.
* **JSON**: enforce cross-field relationships, not just shape.

**Budgets & degrade policy**

* Validators declare budgets; near budget, switch from veto to **soft penalty** to preserve p95.
* Validators should be pure w\.r.t. session state or use tiny bounded caches.

---

## 6. Forking Strategies

* **Parallel best-of-N:** candidate futures scored and committed.
* **Compositional KPN:** deterministic sub-pipelines (Markdown → code fence → Mermaid) with FIFO merges.
* **Pivoting:** time-travel then fork anew; cheap due to structural sharing.

---

## 7. Interaction with Speculative Decoding

Draft tokens serve as micro-proposals:

* Validate/penalize drafts with L1/L2; accept or adjust.
* If drafts diverge semantically, choose the **nearest valid** path.
* Works alongside speculative pipelines; no model changes required.

---

## 8. Complexity & Latency Budgets

* Per step complexity: **O(K·H)** proposals + **L1/L2** bounded checks.
* Typical budgets: **L0 μs**, **L1 10s μs**, **L2 ≤150–300 μs**.
* Determinism via fixed tiebreaks, stable plugin ordering, budget enforcement.
* Memory held in check via structural sharing under branching.

---

## 9. Comparison to the Field

| Dimension                        | Guidance / JSONFormer / GBNF | Post-hoc Rerankers | **Calibrate**                  |
| -------------------------------- | ---------------------------- | ------------------ | ------------------------------ |
| Grammar class                    | **Type-2** (CFG)             | N/A                | **Type-0** (arbitrary compute) |
| Semantics enforced in-loop       | ✗                            | ✗                  | **✓**                          |
| External state/tools in hot path | ✗                            | △                  | **✓** (bounded sync)           |
| Cross-field/graph invariants     | ✗                            | △                  | **✓**                          |
| Retry dependence                 | High                         | High               | **Low**                        |
| Time-travel & provenance         | No                           | No                 | **Yes**                        |
| Compositional grammars (KPN)     | Partial/hard                 | Partial            | **Yes**                        |
| With speculative decoding        | Indirect                     | Post-hoc           | **Native in-loop**             |

---

## 10. Adoption Plan

1. **Shadow:** observe, record provenance; no gating.
2. **Filter (L0):** frontier masks; immediate reliability gains.
3. **Full (L0+L1/L2):** micro-beam semantics with bounded validators.

**Observability:** per-token decisions, budgets, tie-breaks for audits and A/Bs.

---

## 11. Limitations & Future Work (expanded)

* **Validator budgets & catalogs:** L2 checks must remain bounded; large graphs/schemas require **indices, partial views, or sharded caches**. Provide profilers and auto-throttling (veto→penalty) to maintain p95.
* **Branch explosion:** Controlled by **small K/H**, grammar-derived frontier masks, early vetoes, and **beam capping**; expose knobs and telemetry to keep practical widths.
* **Failure modes & degradation:** When no branch passes within budget, fall back to **penalized best**, **L0-only mode**, or **emit-and-flag** with provenance; deterministic choice maintains service quality.
* **Integration complexity:** Requires hooking the decode loop; mitigate via **shadow→filter→full** rollout, minimal API surface (logit adapter + plugin interface), and a reference shim.
* **Tokenizer & language variance:** Frontier masks depend on tokenization; plugins must declare tokenizer compatibility; provide test fixtures per tokenizer.
* **Memory under heavy branching:** Structural sharing keeps growth modest, but long-lived wide beams can bloat; offer **snapshot compaction** and **branch GC** policies.
* **End-to-end benchmarks:** Full p95/p99 studies are in progress as CalKernel matures; early task-level pilots show drastic retry reductions on schema/plan tasks.

---

## 12. Pseudocode (per step)

```cpp
Token step(Logits logits, CalSession& S, Grammar& G, Budget B) {
  logits.apply_mask(G.frontier_mask(S));            // L0 (μs)
  auto K = top_k(logits);

  double best = -INF; Token best_tok = K[0];
  for (auto t : K) {
    auto prop = G.propose_extension(t, S, H=1..4);
    auto Sv   = S.fork_value();                     // no locks
    auto Sx   = Sv.apply(prop);

    auto s1 = L1_score(Sx, B.L1_μs);                // 10s μs
    if (timeout) continue_or_penalize();

    auto s2 = L2_score(Sx, B.L2_μs);                // ≤150–300 μs
    if (timeout) s2 = penalize_soft();

    double adj = α*s1 + β*s2;
    double score = logits[t] + adj;
    if (score > best) { best = score; best_tok = t; }
  }

  S = S.update([&](auto z){ return z.append(best_tok); }); // commit 1 token
  return best_tok;
}
```

---

## 13. Summary

Calibrate turns decoding into **guided control** by making semantics **first-class** in the hot path. The result is practical: **reliability without retry storms**, **privacy-preserving on-device** operation, **compositional grammars**, and **auditable provenance**—all backed by a state kernel fast enough for real-time work.
