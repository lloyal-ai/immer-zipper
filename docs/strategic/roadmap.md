# Calibrate — Developer Alignment, Strategy & Roadmap

*A real-time agentic decoding kernel with Type-0 validation in the loop*

---

## 0) TL;DR (for quick alignment)

* **We are shipping Calibrate**: a **real-time agentic decoding kernel** that puts **Type-0** semantic validation **in the decode loop**, powered by a persistent, time-traveling **CalSession** (zipper) and a micro-beam **CalKernel** controller.
* **RemuxCPP is decommissioned**. Its streaming and composition ideas informed Calibrate, but **CalKernel now owns the hot path**; grammars plug in via a compact plugin API.
* **Critical path**: finalize **CalSession** ergonomics & perf; build **CalKernel shim** for one inference runtime; deliver **Grammar Plugin SDK**; implement **L0/L1/L2** validator cascade; ship **shadow→filter→full** integration and **end-to-end benchmarks**.
* **Why this matters**: We eliminate semantic retry storms (the real p95/p99 killer), enable reliable **on-device** generation, and provide auditability/provenance for safety.

---

## 1) Why we’re doing this (the story)

**Industry pain**: Structured outputs fail *semantically* (cross-field consistency, external state, tool effects). Current options are CFG/GBNF (Type-2, syntax-only) or post-hoc reranking—both cause **retry loops**:

$$
\mathbb{E}[T] \approx T_\text{decode} + p_\text{semantic-fail}\cdot C_\text{retry}
$$

This blows up p95/p99 latency (often **300–500%** inflation). The situation is worse at the **edge**, where we can’t afford server-side retries or upsized models.

**Our insight**: Don’t “parse logits.” **Control them.** Use a **persistent, immutable state kernel** (CalSession) plus a **bounded micro-beam** controller (CalKernel) that proposes a few short continuations, runs **Type-0 validators** in budget, **adjusts logits / vetoes**, and **commits one token** with provenance. Semantics become **first-class** *inside* decoding.

---

## 2) What changed vs. RemuxCPP

| Aspect                | RemuxCPP (old)               | **Calibrate (now)**                                                                         |
| --------------------- | ---------------------------- | ------------------------------------------------------------------------------------------- |
| Ownership of hot path | Parser-centric Rx pipeline   | **Kernel-centric decode control (CalKernel)**                                               |
| State mgmt            | Zipper used internally       | **CalSession** is the **state substrate** (immutable, time-travel, branching, persistence)  |
| Grammar power         | Mostly CFG with strategies   | **Grammar plugins** providing L0 frontier masks, micro-proposals, and **Type-0 validators** |
| Composition           | KPN operators in parser      | **Forking strategies**: parallel best-of-N & **compositional (KPN)** inside the kernel      |
| Integration           | Post-model operator chain    | **In-loop** micro-beam with **single-token commit**                                         |
| Vision                | Constrained streaming parser | **Agentic decoding kernel** with audit, provenance, and on-device suitability               |

---

## 3) Design tenets

1. **Type-0 in the loop**: validators can run arbitrary *bounded* compute (pure by default; small, synchronous “hot-path tools”).
2. **Hot-path budgets first**: L0 (μs), L1 (10s μs), L2 (≤150–300 μs). Deterministic degrade: **veto → soft penalty** → L0-only.
3. **Single-token commit**: propose H=1–4 speculative tokens, score, **commit exactly one**, repeat.
4. **Persistent state**: **CalSession** provides structural sharing, time-travel, cheap branching, snapshots, provenance.
5. **Grammar-agnostic by plugins**: frontier masks, micro-proposals, validators; tokenization declared per plugin.
6. **Observability & provenance**: every commit is explainable (what candidates, what validators, budgets, tie-break).
7. **Risk-managed rollout**: **Shadow → Filter (L0) → Full (L0+L1/L2)**.
8. **Compatibility**: works alongside speculative decoding; no weight changes required.

---

## 4) Current state (as of now)

**CalSession (IZSession → CalSession)**

* ✅ Immutable zipper with **O(depth)** edits, structural sharing.
* ✅ History/time-travel/branching/snapshots/serialization.
* ✅ Thread-safe session facade (shared mutable session handle) with **fork\_value()** and **fork\_session()** isolation.
* ✅ **Batch/value-mode** helpers (3× faster for tight loops).
* ✅ Benchmarks & performance guide; no subscriptions (reactivity is caller-side).
* ⚠️ End-to-end decode integration pending (CalKernel).

**Grammar/validators**

* ✅ Concept & API sketch for Type-0 validators with budgets and policies.
* ⚠️ Formal **Plugin SDK** not finalized; need L0 tries, proposer API, validator interfaces, test harness.

**CalKernel**

* ⚠️ Algorithm & pseudocode complete (micro-beam).
* ⚠️ Runtime shim (logit adapter) not implemented.
* ⚠️ Provenance/logging module requires final schema.

**Docs & positioning**

* ✅ Business brief + engineering whitepaper (final narrative).
* ⚠️ Developer reference, plugin SDK docs, sample plugins, and migration guide.

---

## 5) Gaps to close (from current → whitepaper promise)

1. **Kernel integration**: implement **CalKernel** shim for one inference stack (target: llama.cpp-style or vLLM-style logit hook).
2. **Plugin SDK**: hardened interfaces for L0 masks, H-token proposers, L1/L2 validators; tokenizer compatibility.
3. **Budgeted execution**: enforcement + downgrade policy (veto→penalty), deadline timers, and metrics.
4. **Provenance**: structured per-token logs (candidates, scores, validator results, budgets, tie-breaks).
5. **Forking strategies**: parallel best-of-N + compositional KPN inside kernel (FIFO merges, deterministic order).
6. **Memory policy**: branch GC, snapshot compaction, and caps for wide beams.
7. **End-to-end benchmarks**: p50/p95/p99 latency vs. baselines on representative tasks (JSON, Mermaid, SQL schema, Calendar, tool-use).
8. **Sample plugins**: JSON (cross-field semantics), Mermaid (acyclic), SQL (schema binding), Calendar (ICS constraints).
9. **Adoption path**: shadow→filter→full mode flags, CLI/SDK toggles, alerting on budget violations.
10. **Compatibility tests**: speculative decoding interop, tokenizer variance, multilingual smoke tests.

---

## 6) Target architecture (developer mental model)

```
           ┌──────────────────────────────────────────────────────────┐
           │                     Inference Runtime                     │
           │   ... logits_t ──►  CalKernel  ──►  commit token t+1 ... │
           └──────────────────────────────────────────────────────────┘
                                      │
                               proposes H tokens
                                      │
                              ┌───────────────┐
                              │ Grammar Plugin│
                              │  L0 mask      │  (μs)
                              │  H-proposals  │
                              │  Validators   │  (L1 10s μs, L2 ≤300 μs)
                              └───────────────┘
                                      │
                       forks value copy of CalSession (no locks)
                                      │
                     apply proposal → validate → Δlogits / veto
                                      │
                          best first-token wins (deterministic)
                                      │
                           commit 1 token + provenance
```

---

## 7) Public APIs (stable surface to aim for)

### 7.1 CalSession (C++)

```cpp
// Construction & isolation
auto s = CalSession::from_root(root);
auto v = s.fork_value();        // immutable value copy
auto s2 = s.fork_session();     // independent session

// Navigation & edits (return new session handle; shared mutable state)
s = s.down(0).modify_focus([](const Node& n){ ... }).up();

// Snapshots / time-travel / branches
auto snap = s.snapshot("checkpoint");
s = s.undo().value_or(s);
s.create_branch("plan-A");
s.checkout("plan-A");

// Persistence & provenance accessors
s.save("session.bin");

// Perf helpers
s = value_mode(s, [](auto z){ return z.down(0).modify_focus(...).right()...; });
```

### 7.2 Grammar Plugin SDK (C++ pseudo)

```cpp
struct FrontierMask {
  // Given CalSession value & tokenizer, return allowed next-token trie
  Trie build(const CalSessionValue& sv, const Tokenizer& tok);
};

struct Proposer {
  // Given masked logits & session value, propose up to H tokens (1..4)
  SmallVec<Proposal,H_MAX> propose(const MaskedLogits&, const CalSessionValue&);
};

struct Validator {
  // Bounded checks returning either veto or score contribution
  Result validate(const CalSessionValue& sv_after, Budget b, Deadline d);
  // Result: {veto:bool, penalty:double, details:...}
};

struct GrammarPlugin {
  FrontierMask  l0;
  Proposer      proposer;
  std::vector<std::unique_ptr<Validator>> l1, l2;
  TokenizerId tokenizer_id;
};
```

### 7.3 CalKernel shim (C++ pseudo)

```cpp
struct KernelConfig {
  int top_k = 8;
  int H = 2;              // proposal horizon
  Budget budget{ /* L0 μs, L1 μs, L2 μs */ };
  DegradePolicy policy;   // veto→penalty thresholds
};

class CalKernel {
 public:
  CalKernel(CalSession&, GrammarPlugin&, KernelConfig);

  // called per step by runtime
  Token step(Logits& logits_t) {
    auto mask = plugin_.l0.build(s_.fork_value(), tok_);
    logits_t.apply_mask(mask);
    auto top = top_k(logits_t, cfg_.top_k);

    Best best;
    for (auto t : top) {
      auto props = plugin_.proposer.propose(logits_t, s_.fork_value());
      for (auto& p : props) {
        auto sv = s_.fork_value();          // no locks
        auto sx = sv.apply(p);
        auto r1 = score(plugin_.l1, sx, cfg_.budget.L1);
        auto r2 = score(plugin_.l2, sx, cfg_.budget.L2);
        auto adj = combine(r1, r2, cfg_.policy);
        best.consider(t, adj, p);
      }
    }
    s_ = s_.update([&](auto z){ return z.append(best.first_token()); });
    provenance_.record(...);
    return best.first_token();
  }

 private:
  CalSession& s_;
  GrammarPlugin& plugin_;
  Tokenizer tok_;
  KernelConfig cfg_;
  ProvenanceLog provenance_;
};
```

---

## 8) Performance & reliability targets (acceptance criteria)

* **Per-step overhead (on edge-class CPU)**

  * L0 frontier mask: **≤ 10 μs**
  * L1 aggregate: **≤ 80 μs** (p95)
  * L2 aggregate: **≤ 300 μs** (p95), ≤ 500 μs (p99) with degrade policy engaged
  * Top-K ≤ 8, H ≤ 4 (configurable)

* **End-to-end wins (representative tasks)**

  * JSON with cross-field semantics: **near-zero retries**, p95 improves **2–3×** vs CFG + post-hoc
  * Mermaid (acyclic): **0 semantic retries** after warmup, deterministic success
  * SQL (schema binding): ≥ **95%** first-pass adherence without retries
  * Calendar (conflict-free): ≥ **90%** first-pass success, consistent tool use

* **Memory under branching**

  * Structural sharing yields **>95%** pointer identity on unmodified subtrees
  * Branch GC keeps session memory bounded under long-running beams

* **Provenance**

  * 100% per-token decisions captured, reproducible tie-breaks

---

## 9) Rollout plan & milestones (critical path)

### Phase A — **Kernel Foundations** (Weeks 0–4)

**Deliverables**

* CalKernel **reference shim** for one runtime (llama.cpp-style or vLLM-style custom forward hook)
* Budget enforcement + degrade policy (veto→penalty)
* Provenance logger (binary + JSON export)
* CalSession compaction (branch GC, snapshot compaction)

**Exit criteria**

* Unit tests for budgets, tie-break determinism
* Microbenchmarks: L0/L1/L2 timings on target hardware

### Phase B — **Plugin SDK & Samples** (Weeks 3–7)

**Deliverables**

* Grammar Plugin SDK (L0/L1/L2 interfaces + tokenizer adapters)
* Sample plugins: **JSON**, **Mermaid**, **SQL**, **Calendar**
* Plugin test harness (golden cases + fuzz seeds)

**Exit criteria**

* p95/p99 validation timings within budget on samples
* Compatibility tests for at least 2 tokenizers

### Phase C — **Integration Modes & E2E Benchmarks** (Weeks 6–10)

**Deliverables**

* Shadow → Filter (L0) → Full mode toggles
* Telemetry: per-token budgets, veto/penalty counts, branch widths
* End-to-end benchmarks vs. baselines (CFG tools, post-hoc rerank)

**Exit criteria**

* Documented p50/p95/p99 improvements on representative tasks
* Simple integration guide for chosen runtime (drop-in shim)

### Phase D — **Forking Strategies & KPN Composition** (Weeks 9–12)

**Deliverables**

* **Parallel best-of-N** for candidate futures
* **Compositional KPN** sub-pipelines (FIFO merge, deterministic order)
* Memory & performance guards for wide branching

**Exit criteria**

* Deterministic merges documented; bounded memory under stress
* Benchmarks showing benefit on Markdown→CodeFence→Mermaid pipeline

---

## 10) Risks & mitigations

* **Validator cost creep**

  * *Mitigate*: hard budgets, degrade policy, on-device indices/caches, profiler + lints for plugins.

* **Branch explosion (K·H grows)**

  * *Mitigate*: small K/H defaults, early L0 pruning, beam caps, telemetry-driven tuning.

* **Tokenizer variance**

  * *Mitigate*: plugin declares tokenizer compatibility; per-tokenizer tests; normalization utilities.

* **Integration complexity**

  * *Mitigate*: start with **Shadow** mode (zero risk), provide shim + examples, incremental rollout.

* **Memory growth under beams**

  * *Mitigate*: structural sharing, branch GC, snapshot compaction, width caps.

* **Speculative decode interplay**

  * *Mitigate*: consume drafts as micro-proposals; validate/penalize drafts; fall back to standard decode if drafts diverge.

---

## 11) Testing strategy

* **Kernel unit tests**: budgets, deadlines, tie-breaks, determinism under concurrency.
* **Session property tests**: time-travel invariants, pointer identity (>95% unmodified), branch GC.
* **Plugin harness**: conformance suites for JSON/Mermaid/SQL/Calendar; fuzzing for frontier masks & proposers.
* **E2E**: p95/p99 latency & retry counts against baselines; speculative decode interop A/B.
* **Chaos tests**: forced budget overruns → verify graceful degrade & provenance.

---

## 12) Documentation plan

* **Developer Guide**: Kernel integration (shim), mode toggles, provenance schema.
* **Plugin SDK Guide**: L0/L1/L2 interfaces, budgets, examples, tokenizer notes.
* **Performance Guide**: tuning K/H, validator budgets, branch caps, value-mode/batch helpers.
* **Adoption Playbook**: shadow→filter→full, metrics to watch, rollback.
* **Reference Examples**: JSON form filler, Mermaid validator, SQL binder, Calendar scheduler.

---

## 13) Naming & terms (final)

* **Calibrate** — the project
* **CalSession** — persistent zipper session (state kernel)
* **CalKernel** — decode-time control loop (micro-beam)
* **Grammar Plugin** — L0 frontier mask + proposer + Type-0 validators
* **Modes** — Shadow / Filter (L0) / Full (L0+L1/L2)

---

## 14) Go/No-Go gates

* **A→B**: Kernel shim stable; per-step budgets enforced; provenance correct.
* **B→C**: Plugin SDK frozen; sample plugins within budgets; tokenizer tests pass.
* **C→D**: E2E benchmarks demonstrate retry elimination and p95 wins; integration docs complete.

---

## 15) The finish line (what “whitepaper-ready” means)

* CalKernel shim shipping with **Shadow/Filter/Full** modes.
* Plugin SDK with **JSON, Mermaid, SQL, Calendar** examples.
* Proven **p95/p99 latency** improvements and **retry elimination** on those tasks.
* Deterministic **provenance** and **auditable** per-token decisions.
* Working demos for **on-device** targets showcasing reliability **without upsizing the model**.

---

### Closing

This roadmap connects our current CalSession strength to a fully realized **agentic decoding kernel** that delivers what our whitepapers promise: **Type-0 semantic control in the hot path**, practical on edge hardware, with the adoption path and measurements that production teams demand.
