# Calibrate — Product Brief

**A real-time agentic decoding kernel for reliable, on-device AI**

## Executive Summary

As AI moves to **edge devices** for privacy and latency, small models must achieve reliability once reserved for cloud systems. The edge AI market—**projected by multiple analysts to exceed \$50B by 2030**—depends on closing this gap. The blocker isn’t compute; it’s **semantic failure** during generation (contradictions, invalid tool calls, broken cross-refs). Teams compensate with retries, inflating latency and cost:

$$
\mathbb{E}[T] \approx T_{\text{decode}} + p_{\text{semantic-fail}}\cdot C_{\text{retry}}
$$

**Calibrate** is a **real-time agentic decoding kernel** that puts **Type-0 semantic validation in the decode loop**. It eliminates most semantic retries by testing speculative micro-candidates against a **persistent, time-traveling state**, and committing exactly one token per step—with provenance.

**Result:** lower p95/p99 latency, fewer failure spirals, and **reliable on-device generation** without upsizing the model.

---

## The “Impossible Problem,” Solved

Standard approaches try to “parse logits,” but parsers want **strings** and validators want **meaning**—and O(vocab) work is a non-starter. Calibrate reframes decoding as **control**:

1. **L0 frontier mask (μs):** grammar plugin builds a **token-trie** of legal next tokens.
2. **Micro-proposals (H=1…4 tokens):** for each top-K token.
3. **Bounded Type-0 validators:** fork a value-copy of state (no locks), apply proposal, run **L1/L2** checks (10s μs to ≤300 μs).
4. **Logit adjustment & commit:** translate validator signals into small **logit biases** on the **first token** only; **commit one token**, repeat.

Hot-path work stays **O(K·H)**, semantics become part of sampling—not an afterthought.

---

## Why Type-0 in the Loop Wins

| Capability                          | CFG/GBNF (Type-2) | Post-hoc Rerank    | **Calibrate (Type-0, in-loop)** |
| ----------------------------------- | ----------------- | ------------------ | ------------------------------- |
| Cross-field consistency             | ✗                 | △ (after the fact) | **✓ (in-loop)**                 |
| External state (schemas, calendars) | ✗                 | △                  | **✓ (bounded sync tools)**      |
| Graph invariants (no cycles)        | ✗                 | ✗                  | **✓ (small subgraph checks)**   |
| Tool-result usage enforcement       | ✗                 | △                  | **✓ (logit bias/veto)**         |
| Retry storms                        | Common            | Common             | **Minimized**                   |
| Time-travel / provenance            | N/A               | N/A                | **Native**                      |
| Compositional grammars (KPN)        | Partial           | Partial            | **Native**                      |
| Works with speculative decoding     | Indirect          | Yes (post-hoc)     | **Yes (in-loop)**               |

**Bottom line:** We prevent semantic errors **during** generation, shrinking the retry term in the latency equation.

---

## Quantified Impact

* In production assistants, **semantic failures often trigger 2–5 retries**, inflating **p95 latency by 300–500%**.
* Calibrate’s in-loop validation sharply reduces semantic failure rate (pilots show near-zero retries on schema-constrained outputs and significant drops on plan-adherence tasks).
* On-device experiences (private, low-latency) become viable without larger models.

**CalSession microbenchmarks (current implementation):**

* Navigate depth **10k**: \~**0.675 ms**; deep rebuild (single edit) depth **10k**: \~**2.94 ms**
* Value-mode multi-edits: **≈3× faster** (1000 ops: 30,262 μs → 10,117 μs)
* Sibling navigation (1000): \~**0.203 ms**
* Structural sharing: **>95%** pointer identity on unmodified subtrees

**Validator budgets**

* **L0:** μs
* **L1:** 10s μs
* **L2:** ≤**150–300 μs**, with degrade policy (veto → soft penalty) to preserve p95.

---

## Architecture Snapshot

* **CalSession (persistent zipper):** immutable, structurally shared state with **time-travel**, **branching**, **episodic persistence**, and **provenance**.
* **CalKernel (decode-time control):** micro-beam proposals, validator cascade, **single-token commits**.
* **Grammar plugins:** grammar-agnostic; frontier masks, micro-proposals, and **Type-0 validators** (a class of **synchronous hot-path tools**).

**Forking strategies**

* **Parallel best-of-N** (candidate futures)
* **Compositional (KPN)** for deterministic child pipelines (e.g., Markdown → code fence → Mermaid), merged via FIFO

---

## Competitive Moat

* **Type-0 semantics in-loop** (not post-hoc): fundamentally more expressive than CFG tools.
* **Persistent zipper kernel** with **time-travel & cheap branching**—hard to replicate without deep architectural changes.
* **Micro-beam control** (Δlogits on first token) delivers semantic steering with bounded latency.
* **Deterministic provenance** (per-token decisions, budgets, tie-breaks) for auditability and safety.

---

## Integration Path (Risk-Managed)

1. **Shadow mode:** observe decisions, log provenance; **zero gating risk**.
2. **Filter mode (L0 only):** frontier mask enables immediate reliability gains with negligible overhead.
3. **Full mode (L0+L1/L2):** bounded micro-beam semantics; deterministic fallbacks.

**Compatibility:** Works with speculative decoding; no model weight changes; grammar-agnostic via plugins.

---

## Where It Lands First

* **On-device assistants:** private, low-latency, reliable structured output without server retries.
* **Tool-heavy agents:** enforce “result-aware” generation.
* **Long-form workflows:** cheap rollback & counterfactuals for robust plan execution.
* **Safety-critical formatting:** strict JSON/TOML/XML with **semantic** invariants guaranteed in-loop.
