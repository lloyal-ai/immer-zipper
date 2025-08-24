Below is a **build-ready release blueprint** you can follow to publish the library (I’ll call it `immer-zipper`, but if you really meant `immer-zimmer`, just swap the name—everything else stands).

---

# 1) What “Calibrate-ready” means (goal line)

A minimal, generic zipper lib that guarantees:

1. **Persistent tree + stable handles**

   * Structural sharing; handles compare by identity; safe across commits.
2. **Two-phase transient path**

   * **LeafPatch** (append/modify overlay; O(1) per op, no rebuild).
   * **SpineTxn** (navigation edits with transient children; single bottom-up rebuild on commit).
3. **No allocations on const navigation**

   * `up()/down()/left()/right()/focus()/children()` are `noexcept` and zero-malloc in steady state.
4. **Commit cost bounded by depth**

   * O(depth) single rebuild; demonstrated at depth ≈ 1 000.
5. **Determinism & thread model**

   * Read-only ops are thread-safe; transients are single-threaded; replay stability under fixed inputs.

Everything else (frontier DFAs, validators, L3, policies, telemetry) **lives outside** in CalSession/CalKernel.

---

# 2) Repository layout

```
immer-zipper/
├─ include/immer_zipper/
│  ├─ concepts.hpp          # NodeModel, HandleAccess, Traits concepts
│  ├─ traits.hpp            # default traits (allocators, hashing)
│  ├─ zipper_config.hpp     # compile-time knobs/macros
│  ├─ breadcrumb.hpp        # light breadcrumb/path types (optional)
│  ├─ zipper.hpp            # core immutable zipper
│  ├─ transients.hpp        # TransientZipper<Zipper> (LeafPatch + SpineTxn)
│  ├─ persistence.hpp       # convenience: make_node/make_handle etc.
│  ├─ snapshots.hpp         # shallow snapshot helpers (no policy)
│  └─ branching.hpp         # simple fork utilities (no L3/policy)
├─ cmake/
│  └─ … (toolchain, warnings, options)
├─ CMakeLists.txt
├─ LICENSE
├─ README.md
├─ CHANGELOG.md
├─ docs/
│  ├─ design.md             # invariants, complexity, memory model
│  ├─ api.md                # public API reference (copy from §5)
│  └─ perf.md               # bench methodology + envelopes
├─ tests/
│  ├─ test_smoke.cpp
│  ├─ test_invariants.cpp
│  ├─ test_deep_trees.cpp
│  ├─ test_complex_trees.cpp
│  └─ test_persistence_simple.cpp
├─ bench/
│  ├─ bench_transient.cpp   # same harness you’ve been using
│  └─ run_benchmarks.sh
└─ .github/workflows/ci.yml
```

---

# 3) CMake targets & options

**Targets**

* `immer-zipper::header_only` (default)
* `immer-zipper::bench` (OFF by default)

**Options**

* `IMZ_BUILD_TESTS` (ON for CI)
* `IMZ_BUILD_BENCH` (OFF)
* `IMZ_ENABLE_ASSERTS` (ON in Debug)
* `IMZ_NO_EXCEPTIONS` (optional; uses `assert`/`expected` style)
* `IMZ_WARN_PEDANTIC` (ON)
* `IMZ_ASAN_UBSAN_TSAN` (CI matrix toggles)

**Dependencies**

* `immer` (header-only), C++20
* No other runtime deps.

---

# 4) Public interfaces (stable)

## 4.1 Concepts (header: `concepts.hpp`)

```cpp
template<class Node>
concept NodeModel = requires(Node n) {
  typename Node::children_type;                      // persistent sequence of handles
  { n.children() } -> std::same_as<typename Node::children_type>;
  { n.with_children(n.children()) } -> std::same_as<Node>;
};

template<class Node>
struct HandleAccess {
  using handle = /* opaque handle type */;
  static const Node& deref(const handle&);           // no-throw, stable
  static bool        equal(const handle&, const handle&);
  static handle      make(const Node&);              // create handle from node
};
```

## 4.2 Traits (header: `traits.hpp`)

```cpp
struct default_traits {
  using allocator = std::allocator<std::byte>;
  static constexpr bool enable_hash = true;
  // …extend: small-buffer sizes, inline children cap, etc.
};
```

## 4.3 Zipper (header: `zipper.hpp`)

```cpp
template<class Node, class Traits = default_traits>
class Zipper {
public:
  using node_type     = Node;
  using traits_type   = Traits;
  using handle        = typename HandleAccess<Node>::handle;
  using children_type = typename Node::children_type;

  // construction
  explicit Zipper(handle root) noexcept;

  // read
  const node_type&  focus()     const noexcept;      // no malloc
  handle            focus_handle() const noexcept;
  children_type     children()  const noexcept;      // persistent view
  size_t            depth()     const noexcept;
  Zipper            root()      const noexcept;

  // navigation (const, no-alloc)
  Zipper down(size_t idx) const noexcept;            // bounds-checked in Debug
  Zipper up()            const noexcept;             // no-op at root
  Zipper left()          const noexcept;             // stay if none
  Zipper right()         const noexcept;

  // structural edit (returns new zipper; O(depth) rebuild)
  Zipper with_focus(const node_type& n) const;       // strong exception safety

  // equality by position + identity
  friend bool operator==(const Zipper&, const Zipper&) = default;
};
```

## 4.4 Transients (header: `transients.hpp`)

```cpp
template<class Zipper>
class TransientZipper {
public:
  using zipper_type   = Zipper;
  using node_type     = typename Zipper::node_type;
  using handle        = typename Zipper::handle;
  using children_type = typename NodeModel<node_type>::children_type;

  enum class Mode { LeafPatch, SpineTxn };

  explicit TransientZipper(const Zipper& z,
                           Mode mode = Mode::LeafPatch) noexcept;

  // transaction
  TransientZipper& begin_transaction();    // throws if nested (unless NO_EXCEPTIONS → assert)
  Zipper           commit();               // single bottom-up rebuild (winner only)
  TransientZipper& rollback();             // discard staged mutations

  // navigation → auto-promotes to SpineTxn when required
  TransientZipper& down(size_t idx = 0);
  TransientZipper& up();
  TransientZipper& left();
  TransientZipper& right();

  // modifications (both modes)
  TransientZipper& modify(std::function<node_type(const node_type&)>); // focus transform
  TransientZipper& append_child(const handle& child);
  TransientZipper& insert_child(const handle& child, std::optional<size_t> idx = std::nullopt);
  TransientZipper& remove_child(size_t idx);

  // bulk helpers (SpineTxn)
  TransientZipper& map_children(std::function<handle(const handle&)>);
  TransientZipper& filter_children(std::function<bool(const handle&)>);

  // read
  node_type     focus()    const;
  children_type children() const;

  // state
  bool in_transaction() const noexcept;
  bool is_modified()    const noexcept;
  Mode current_mode()   const noexcept;

  // peek underlying zipper w/o commit
  Zipper peek() const noexcept;
};

// helper
template<class Z> TransientZipper<Z> make_transient(const Z& z);
```

> **Note:** All navigation on `Zipper` is `noexcept` and must not allocate. Transient mutations may allocate within Immer’s transient vectors; only **winner commit** rebuilds the persistent path.

---

# 5) Invariants & complexity (documented in `docs/design.md`)

* **Navigation:** O(1) time, 0 allocations (steady state).
* **Focus read:** O(1), 0 allocations.
* **Children read:** O(1) to get persistent sequence view (copy-on-write semantics of underlying container).
* **LeafPatch ops:** O(1) append/modify, no rebuild until commit.
* **SpineTxn ops:** child edits use transient vectors; commit is a single bottom-up pass.
* **Commit:** O(depth) node materialization; shared children not copied.
* **Handle stability:** A handle to a committed node remains valid across unrelated commits (structural sharing). Replaced nodes get new handles.

---

# 6) CI gates (hard “Calibrate-ready” checks)

1. **No allocations in const nav**

   * Instrument with a malloc counter or use a custom allocator; assert zero for navigation microbench.
2. **Deterministic replay**

   * Fuzz random edits / navigate / commit across seeds; verify root hash + focus path identity stable.
3. **Commit depth envelope**

   * Depth sweep (10, 100, 1 000); assert ≤ 20 μs, ≤ 80 μs, ≤ 300 μs (tune for your target rig).
4. **Sharing ratio**

   * Random edit workload; sharing ≥ 95%.
5. **Transients promotion**

   * Coverage tests that navigate → single promotion to SpineTxn; no redundant promotions.
6. **Thread model**

   * TSAN clean on read-only concurrent zippers; transients flagged as single-thread (doc + TSAN tests).
7. **Sanitizers**

   * ASAN/UBSAN/TSAN clean builds across GCC/Clang/AppleClang.

Include a green badge policy: **all gates must pass** on PR to tag a release as “Calibrate-ready”.

---

# 7) SemVer & ABI policy

* **SemVer**: start at `v0.1.0`. Breaking API changes bump **minor** (while <1.0), then **major** afterwards.
* **ABI**: header-only; no binary ABI promises. Document that `sizeof` of types may change between minors <1.0.
* **Deprecation**: `IMZ_DEPRECATED` macro for one minor before removal.

---

# 8) Packaging

* **CMake**: export targets `immer-zipper::header_only`.
* **vcpkg / Conan** recipes (optional but recommended).
* **License**: MIT or Apache-2.0 (align with `immer`).
* **Namespace**: `imz::` or `zipper::` (choose, freeze).

---

# 9) Examples (tiny but compelling)

1. **JSON builder**: walk, append keys/values with a TransientZipper; commit once.
2. **Mermaid DAG stitch**: append edges in LeafPatch; navigate to nodes in SpineTxn; single commit.
3. **Undo/redo**: keep vector of root handles (snapshots), show O(1) timetravel.

Each example should fit in \~60–120 lines and compile in CI.

---

# 10) Benchmarks & envelopes

Ship the `bench/` harness you already have with:

* Navigate p50/p95, sibling hops vs arity.
* LeafPatch overlay cost per append/modify.
* Commit cost vs depth (10 → 1 000).
* Sharing ratio over random workloads.

Publish baseline numbers in `docs/perf.md` and keep a small “perf contract” table.

---

# 11) Documentation stubs you can copy/paste

**README.md**

* What it is / isn’t
* 5-line example (create zipper, transient edit, commit)
* Performance highlights and envelopes
* Build & install
* Link to `docs/api.md`, `docs/design.md`, `docs/perf.md`

**docs/api.md**

* The public API blocks from §4, with short narrative notes
* Thread-safety and exception behavior notes

**docs/design.md**

* Invariants (navigation, commit, sharing)
* Two-phase transient rationale (LeafPatch vs SpineTxn)
* Handle semantics & equality
* Memory model (transients vs persistent)

**docs/perf.md**

* Methodology, machine, compiler flags
* Envelopes, what to watch for (e.g., depth spikes)
* How to run `bench/run_benchmarks.sh`

---

# 12) “Keep it generic” guardrails

* No references to **CalSession**, **L0/L1/L2**, **validators**, **policies**, or **telemetry** in code or headers.
* Only generic primitives (zipper, transients, snapshots, branching helpers).
* Keep **callbacks out**—this is a pure data-structure library.

---

# 13) Migration path for CalSession

Once the vendor is tagged:

* CalSession consumes only **public headers**.
* Any gap you later discover (e.g., a better `children()` diff helper) lands **in CalSession** unless it is undeniably reusable for any zipper consumer—then consider a minor release of `immer-zipper`.

---

# 14) Quick start punch list (if you want the exact steps)

1. Create repo + skeleton above.
2. Drop your current `zipper.hpp`, `transients.hpp`, traits/concepts into `include/…`, ensure namespace & headers clean.
3. Wire CMake + tests you already have; add malloc-counter test for nav.
4. Run ASAN/UBSAN/TSAN in CI on GCC/Clang/AppleClang.
5. Publish baseline benches into `docs/perf.md`.
6. Tag `v0.1.0` with “Calibrate-ready” badge once CI gates pass.

---

If you want, I can also draft **README.md**, **docs/api.md**, and **CMakeLists.txt** skeletons tuned to what you’ve already implemented—just say the word and I’ll output them here so you can paste them into the repo.
