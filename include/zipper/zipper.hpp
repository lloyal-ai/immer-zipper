/**
 * immer-zipper v2.0
 * 
 * Core Zipper type - Single unified class with all capabilities
 * Based on spec: docs/spec/v2.md lines 270-333
 * 
 * Sprint 1: Navigation, Edit Operations, and Commit
 */

#pragma once

#include <immer/box.hpp>
#include <immer/vector.hpp>
#include <immer/flex_vector.hpp>
#include <immer/flex_vector_transient.hpp>
#include <immer/map.hpp>
#include <immer/heap/malloc_heap.hpp>
#include <immer/heap/heap_policy.hpp>
#include <immer/memory_policy.hpp>
#include <optional>
#include <string>
#include <chrono>
#include <array>
#include <algorithm>
#include <iostream>
#include <unordered_set>
#include <vector>
#include <cassert>
#include <absl/container/inlined_vector.h>
#include "core/breadcrumb.hpp"

namespace imz {

// Tunable constants (from plan section 9.1)
static constexpr size_t INLINE_DEPTH = 64;  // Adjust based on p95 depth

// Focus preservation types (Production v1.0)
enum class FocusPolicy { Nearest, Parent };

struct RemapResult { 
    std::optional<size_t> new_index;  // nullopt = Removed
    FocusPolicy policy_used; 
};

// Apply mode for bulk edit optimization
enum class ApplyMode : uint8_t { PerOp = 0, BulkTransient = 1 };

struct CommitOptions {
    FocusPolicy policy = FocusPolicy::Nearest;
    bool preserve_focus = true;
};

struct CommitTelemetry {
    // Core scaling metrics
    uint32_t depth_d = 0, k_parent_edits = 0, f_local = 0;
    uint32_t parent_children_before = 0, parent_children_after = 0;

    // Implementation validation
    bool edit_normalized = false;
    uint32_t focus_old_idx = 0, focus_new_idx = 0;
    FocusPolicy focus_policy = FocusPolicy::Nearest;
    bool focus_preserved = true;

    // Performance monitoring
    double t_commit_us = 0.0, t_path_rebuild_us = 0.0;
    double t_apply_parent_us = 0.0;  // Parent children vector apply phase timing
    ApplyMode apply_mode = ApplyMode::PerOp;  // Which apply path was used
    bool path_spilled = false, guard_clamped = false;

    // Versioning
    uint64_t root_epoch = 0;
};

class FocusPromoteToParent : public std::runtime_error {
public:
    FocusPromoteToParent() : std::runtime_error("Focus removed, promoted to parent") {}
};

// Forward declaration for internal working types (defined inside Zipper class)

// Memory policies - Sprint 0 measured 90ns vs 180ns (2x overhead)
// HotPath: Single-threaded internal operations
using HotPathMemoryPolicy = immer::memory_policy<
    immer::unsafe_free_list_heap_policy<immer::malloc_heap>,
    immer::unsafe_refcount_policy,  // No atomics (single-threaded)
    immer::no_lock_policy
    // NO gc_transience_policy - would leak with non-GC heap!
>;

// Shared: Thread-safe for publication via immer::atom
using SharedMemoryPolicy = immer::memory_policy<
    immer::free_list_heap_policy<immer::malloc_heap>,
    immer::refcount_policy,  // Thread-safe refcount
    immer::default_lock_policy
    // NO gc_transience_policy - same reason
>;

// Aliases for clarity
using HotPathMP = HotPathMemoryPolicy;
using PublishMP = SharedMemoryPolicy;

/**
 * Core Zipper type - Persistent tree navigation with structural sharing
 *
 * CONST-CORRECTNESS MODEL:
 * -------------------------
 * This zipper follows "logical const-correctness":
 * - Tree structure (root, focus, path) = logically immutable, defines equality
 * - History/telemetry (snapshots, perf metrics) = mutable side effects, doesn't affect equality
 *
 * Most navigation and query methods are marked `const` and return new zipper values
 * (leveraging immer's structural sharing for O(1) copies). The mutable members track
 * observability side-effects that don't change the zipper's logical state.
 *
 * THREAD-SAFETY MODEL:
 * ---------------------
 * **Single-Writer Pattern** (current implementation):
 * - This zipper uses HotPathMP memory policy with unsafe_refcount_policy (no atomic overhead)
 * - Only ONE thread may own and modify a zipper instance at a time
 * - Zipper copies are cheap (structural sharing), but NOT safe to share across threads
 * - The mutable snapshot ring and telemetry members are NOT thread-safe
 *
 * **To Share Snapshots Across Threads**:
 * The current implementation is NOT thread-safe for publication. If you need to share
 * zipper state across threads via immer::atom, you have two options:
 *
 * Option A (Current Architecture):
 * - Do NOT use immer::atom<Zipper<Node>> directly - this is UNSAFE
 * - Instead, extract and publish only the tree root: immer::atom<immer::box<Node, PublishMP>>
 * - Each thread creates its own Zipper from the published root
 * - The mutable snapshot ring stays thread-local (not shared)
 *
 * Option B (Future Enhancement):
 * - Template Zipper on memory policy: template<typename Node, typename MP = HotPathMP>
 * - Then use immer::atom<Zipper<Node, PublishMP>> for full zipper sharing
 * - This requires all containers (handle, children_type, branches) to use MP consistently
 *
 * **Why this matters**: immer::atom with unsafe_refcount_policy is NOT thread-safe:
 * "If memory policy used includes thread unsafe reference counting,
 *  no thread safety is assumed, and the atom becomes thread unsafe too!"
 * (Reference: https://sinusoid.es/immer/utilities.html)
 */
template<typename Node>
class Zipper {
public:
    // Types (spec lines 272-275)
    using node_type = Node;
    using handle = immer::box<Node, HotPathMP>;
    using children_type = immer::flex_vector<handle, HotPathMP>;  // O(log n) insert/erase
    using Path = absl::InlinedVector<Breadcrumb<handle>, 64>;  // Using Abseil InlinedVector
    
    // Constructor
    explicit Zipper(handle root)
        : root_(root)
        , focus_(root)
        , current_branch_("main")
        , snapshot_head_(0)
        , snapshot_tail_(0)
        , next_snapshot_id_(1) {
        // Initialize "main" branch in branches map
        Branch main_branch{
            .name = "main",
            .root = root,
            .parent_branch = {},  // Empty vector - main has no parent
            .created = std::chrono::steady_clock::now()
        };
        branches_ = branches_.set("main", main_branch);
    }
    
    // Navigation operations - Basic implementation for Sprint 0 testing
    Zipper down(size_t idx) const noexcept {
        
        const auto& node = focus_.get();
        if (idx >= node.children.size()) {
            return *this;  // Invalid index, return unchanged
        }
        
        Zipper result = *this;
        result.path_.push_back(Breadcrumb<handle>(focus_, idx));
        result.focus_ = node.children[idx];
        return result;
    }
    
    Zipper up() const noexcept {
        if (path_.empty()) {
            return *this;  // Already at root
        }
        
        Zipper result = *this;
        auto crumb = result.path_.back();
        result.path_.pop_back();
        result.focus_ = crumb.parent;
        return result;
    }
    
    Zipper left() const noexcept {
        if (path_.empty()) {
            return *this;  // At root, no siblings
        }
        
        auto crumb = path_.back();
        if (crumb.index == 0) {
            return *this;  // Already at leftmost
        }
        
        Zipper result = up();
        return result.down(crumb.index - 1);
    }
    
    Zipper right() const noexcept {
        if (path_.empty()) {
            return *this;  // At root, no siblings
        }
        
        auto crumb = path_.back();
        auto parent = crumb.parent;
        if (crumb.index >= parent.get().children.size() - 1) {
            return *this;  // Already at rightmost
        }
        
        Zipper result = up();
        return result.down(crumb.index + 1);
    }
    
    // Sprint 1: Overlay operations (builder pattern - return Zipper& for chaining)
    Zipper& begin_overlay() {
        if (!overlay_) {
            overlay_ = TransientOverlay{};
        }
        return *this;
    }
    
    bool has_overlay() const noexcept { return overlay_.has_value(); }
    
    Zipper& discard_overlay() {
        overlay_.reset();
        return *this;
    }
    
    Zipper& with_focus(const Node& n) {
        begin_overlay();
        overlay_->modified_focus = n;
        return *this;
    }
    
    Zipper& insert_child(size_t idx, handle h) {
        begin_overlay();
        #ifndef NDEBUG
        assert(idx <= focus_.get().children.size() && "Insert index must be <= size (end insert allowed)");
        #endif
        overlay_->child_edits = overlay_->child_edits.push_back({TransientOverlay::Edit::Insert, idx, h});
        return *this;
    }
    
    Zipper& remove_child(size_t idx) {
        begin_overlay();
        #ifndef NDEBUG
        assert(idx < focus_.get().children.size() && "Remove index must be < size (must reference existing element)");
        #endif
        overlay_->child_edits = overlay_->child_edits.push_back({TransientOverlay::Edit::Remove, idx, handle{}});
        return *this;
    }
    
    Zipper& append_child(handle h) {
        begin_overlay();
        overlay_->child_edits = overlay_->child_edits.push_back({TransientOverlay::Edit::Append, 0, h});
        return *this;
    }
    
    // Focus preservation commit (Production v1.0)
    Zipper& commit(const CommitOptions& opts = {});
    
    // Telemetry accessor
    const CommitTelemetry& last_commit_telemetry() const { return last_telemetry_; }
    
    // Sprint 3A: Basic Branching Operations
    Zipper branch(const std::string& name) const {
        // Create new branch via structural sharing - O(1) operation
        if (branches_.find(name) != nullptr) {
            // Branch already exists, return current zipper unchanged
            return *this;
        }
        
        Zipper new_branch = *this;
        Branch branch_info{
            .name = name,
            .root = root_,
            .parent_branch = {current_branch_},
            .created = std::chrono::steady_clock::now()
        };
        
        new_branch.branches_ = branches_.set(name, branch_info);
        new_branch.current_branch_ = name;
        return new_branch;
    }
    
    bool checkout(const std::string& name) {
        auto branch_ptr = branches_.find(name);
        if (!branch_ptr) {
            return false; // Branch doesn't exist
        }
        
        const Branch& branch_info = *branch_ptr;
        root_ = branch_info.root;
        current_branch_ = name;
        
        // Reset focus to root when switching branches for safety
        focus_ = root_;
        path_.clear();
        
        return true;
    }
    
    Zipper merge(const std::string& source_branch) const {
        auto source_ptr = branches_.find(source_branch);
        if (!source_ptr) {
            return *this; // Source branch doesn't exist, return unchanged
        }
        
        const Branch& source = *source_ptr;
        
        // Simple merge: create new zipper with source root but current branch metadata
        Zipper merged = *this;
        merged.root_ = source.root;
        merged.focus_ = source.root;
        merged.path_.clear(); // Reset to root after merge
        
        return merged;
    }
    
    // Branch metadata accessors
    std::string current_branch() const { return current_branch_; }
    bool has_branch(const std::string& name) const { return branches_.find(name) != nullptr; }
    size_t branch_count() const { return branches_.size(); }
    
    // History enablers - monotonic commit identification
    // Returns monotonic commit ID for current zipper instance. Incremented on each commit().
    // Note: Per-zipper-instance unique, unchanged by restore(). Use (branch, commit_id) for global uniqueness.
    uint64_t commit_id() const { return root_epoch_counter_; }
    
    // History enablers - focus path extraction
    // Returns current focus path as indices from root. Useful for external path validation/storage.
    absl::InlinedVector<size_t, 64> focus_path_indices() const {
        absl::InlinedVector<size_t, 64> indices;
        indices.reserve(path_.size());
        for (const auto& crumb : path_) {
            indices.push_back(crumb.index);
        }
        return indices;
    }
    
    // Sprint 3B: Snapshot Operations with Ring Buffer
    uint64_t snapshot() const {
        // Find next slot in ring buffer
        size_t next_head = (snapshot_head_ + 1) % SNAPSHOT_RING_SIZE;
        
        // If ring is full, advance tail (evict oldest)
        size_t new_tail = snapshot_tail_;
        if (next_head == snapshot_tail_ && snapshots_[snapshot_head_].has_value()) {
            new_tail = (snapshot_tail_ + 1) % SNAPSHOT_RING_SIZE;
        }
        
        // Create focus path from current path
        absl::InlinedVector<size_t, 64> focus_path;
        focus_path.reserve(path_.size());
        for (const auto& crumb : path_) {
            focus_path.push_back(crumb.index);
        }
        
        // Create snapshot with differential storage
        Snapshot new_snapshot{
            .id = next_snapshot_id_,
            .commit_id = root_epoch_counter_,
            .branch = current_branch_,
            .root = root_,
            .focus_path = std::move(focus_path),
            .deltas_from_previous = compute_deltas_from_previous()
        };

        // Store in ring buffer
        snapshots_[snapshot_head_] = std::move(new_snapshot);
        snapshot_head_ = next_head;
        snapshot_tail_ = new_tail;

        uint64_t snapshot_id = next_snapshot_id_;
        next_snapshot_id_++;
        
        return snapshot_id;
    }
    
    // History enablers - O(d) snapshot without diff computation  
    // Creates snapshot with empty deltas for cheap auto-snapshots. Use for frequent captures.
    uint64_t snapshot_without_diff() const {
        // Find next slot in ring buffer
        size_t next_head = (snapshot_head_ + 1) % SNAPSHOT_RING_SIZE;
        
        // If ring is full, advance tail (evict oldest)
        size_t new_tail = snapshot_tail_;
        if (next_head == snapshot_tail_ && snapshots_[snapshot_head_].has_value()) {
            new_tail = (snapshot_tail_ + 1) % SNAPSHOT_RING_SIZE;
        }
        
        // Create focus path from current path
        absl::InlinedVector<size_t, 64> focus_path;
        focus_path.reserve(path_.size());
        for (const auto& crumb : path_) {
            focus_path.push_back(crumb.index);
        }
        
        // Create snapshot without differential storage (O(d) vs O(changed_subtree))
        Snapshot new_snapshot{
            .id = next_snapshot_id_,
            .commit_id = root_epoch_counter_,
            .branch = current_branch_,
            .root = root_,
            .focus_path = std::move(focus_path),
            .deltas_from_previous = {}  // Empty - no diff computation
        };

        // Store in ring buffer
        snapshots_[snapshot_head_] = std::move(new_snapshot);
        snapshot_head_ = next_head;
        snapshot_tail_ = new_tail;

        uint64_t snapshot_id = next_snapshot_id_;
        next_snapshot_id_++;
        
        return snapshot_id;
    }
    
    // Restore zipper to snapshot state. Mutates tree and focus, preserves commit_id().
    // Returns false if snapshot_id not found (may have been evicted from ring buffer).
    bool restore(uint64_t snapshot_id) {
        // Find snapshot in ring buffer
        for (size_t i = snapshot_tail_; i != snapshot_head_; i = (i + 1) % SNAPSHOT_RING_SIZE) {
            const auto& snap_opt = snapshots_[i];
            if (snap_opt && snap_opt->id == snapshot_id) {
                const Snapshot& snapshot = *snap_opt;
                
                // Restore root and rebuild path to focus
                root_ = snapshot.root;
                
                // Rebuild path from focus_path indices
                path_.clear();
                handle current = root_;
                
                for (size_t idx : snapshot.focus_path) {
                    if (idx >= current.get().children.size()) {
                        // Invalid path, reset to root
                        path_.clear();
                        focus_ = root_;
                        return false;
                    }
                    
                    path_.push_back(Breadcrumb<handle>(current, idx));
                    current = current.get().children[idx];
                }
                
                focus_ = current;
                return true;
            }
        }
        
        return false; // Snapshot not found (evicted or never existed)
    }
    
    // Snapshot ring buffer metadata
    size_t snapshot_count() const {
        size_t count = 0;
        for (size_t i = snapshot_tail_; i != snapshot_head_; i = (i + 1) % SNAPSHOT_RING_SIZE) {
            if (snapshots_[i].has_value()) {
                count++;
            }
        }
        return count;
    }
    
    uint64_t oldest_snapshot_id() const {
        for (size_t i = snapshot_tail_; i != snapshot_head_; i = (i + 1) % SNAPSHOT_RING_SIZE) {
            if (snapshots_[i].has_value()) {
                return snapshots_[i]->id;
            }
        }
        return 0; // No snapshots
    }
    
    uint64_t newest_snapshot_id() const {
        if (snapshot_head_ == snapshot_tail_) {
            return 0; // No snapshots
        }
        
        size_t prev_head = (snapshot_head_ + SNAPSHOT_RING_SIZE - 1) % SNAPSHOT_RING_SIZE;
        if (snapshots_[prev_head].has_value()) {
            return snapshots_[prev_head]->id;
        }
        return 0;
    }
    
    // History enablers - snapshot metadata access
    enum class Order { Asc, Desc };
    
    struct SnapshotMeta {
        uint64_t snapshot_id;
        uint64_t commit_id;
        std::string_view branch;
        size_t focus_path_len;
        bool has_diff;
    };
    
    std::optional<SnapshotMeta> get_snapshot_meta(uint64_t snapshot_id) const {
        for (size_t i = snapshot_tail_; i != snapshot_head_; i = (i + 1) % SNAPSHOT_RING_SIZE) {
            const auto& snap_opt = snapshots_[i];
            if (snap_opt && snap_opt->id == snapshot_id) {
                const Snapshot& snap = *snap_opt;
                return SnapshotMeta{
                    .snapshot_id = snap.id,
                    .commit_id = snap.commit_id,
                    .branch = snap.branch,
                    .focus_path_len = snap.focus_path.size(),
                    .has_diff = !snap.deltas_from_previous.empty()
                };
            }
        }
        return std::nullopt;
    }
    
    // List all snapshots with metadata. Order::Asc = chronological, Order::Desc = newest first.
    // Stable ordering contract maintained across ring buffer wrapping.
    std::vector<SnapshotMeta> list_snapshots(Order order = Order::Asc) const {
        std::vector<SnapshotMeta> result;
        // Iterate through ring buffer (tail to head = chronological order)
        for (size_t i = snapshot_tail_; i != snapshot_head_; i = (i + 1) % SNAPSHOT_RING_SIZE) {
            const auto& snap_opt = snapshots_[i];
            if (snap_opt.has_value()) {
                const Snapshot& snap = *snap_opt;
                result.push_back(SnapshotMeta{
                    .snapshot_id = snap.id,
                    .commit_id = snap.commit_id,
                    .branch = snap.branch,
                    .focus_path_len = snap.focus_path.size(),
                    .has_diff = !snap.deltas_from_previous.empty()
                });
            }
        }
        
        // Reverse for descending order (newest first)
        if (order == Order::Desc) {
            std::reverse(result.begin(), result.end());
        }
        
        return result;
    }
    
    // History enablers - peek at snapshot root without mutating current state
    // Returns handle to root at snapshot time, or nullopt if snapshot not found.
    // Semantic superpower for L1/CalMap: inspect historical state without restore().
    std::optional<handle> snapshot_root(uint64_t snapshot_id) const {
        for (size_t i = snapshot_tail_; i != snapshot_head_; i = (i + 1) % SNAPSHOT_RING_SIZE) {
            const auto& snap_opt = snapshots_[i];
            if (snap_opt && snap_opt->id == snapshot_id) {
                return snap_opt->root;
            }
        }
        return std::nullopt;
    }
    
    // Snapshots - differential with structural sharing (spec lines 316-328)
    struct Snapshot {
        uint64_t id;
        uint64_t commit_id;        // Monotonic commit ID at snapshot time
        std::string branch;        // Branch name at snapshot time
        handle root;
        absl::InlinedVector<size_t, 64> focus_path;  // Indices from root

        // Differential storage
        struct Delta {
            enum Op { NodeChanged, ChildInserted, ChildRemoved } op;
            std::vector<size_t> path;  // Path to change
            handle old_value;  // For rollback
            handle new_value;  // For forward
        };
        immer::vector<Delta, HotPathMP> deltas_from_previous;
    };

    // History enablers - on-demand diff utilities  
    // Computes fresh diff between two snapshots. Returns empty vector if either snapshot not found.
    // Pure function with no side effects. Use for incident analysis and forensics.
    immer::vector<typename Snapshot::Delta, HotPathMP>
    diff_between(uint64_t snapshot_a, uint64_t snapshot_b) const {
        // Find both snapshots
        const Snapshot* snap_a = nullptr;
        const Snapshot* snap_b = nullptr;
        
        for (size_t i = snapshot_tail_; i != snapshot_head_; i = (i + 1) % SNAPSHOT_RING_SIZE) {
            const auto& snap_opt = snapshots_[i];
            if (snap_opt.has_value()) {
                if (snap_opt->id == snapshot_a) snap_a = &(*snap_opt);
                if (snap_opt->id == snapshot_b) snap_b = &(*snap_opt);
            }
        }
        
        // If either snapshot not found, return empty diff
        if (!snap_a || !snap_b) {
            return immer::vector<typename Snapshot::Delta, HotPathMP>{};
        }
        
        // Compute fresh diff between the two snapshot roots
        std::vector<typename Snapshot::Delta> deltas;
        std::vector<size_t> path;
        compute_tree_diff(snap_a->root, snap_b->root, path, deltas);
        
        return immer::vector<typename Snapshot::Delta, HotPathMP>(deltas.begin(), deltas.end());
    }
    
    // Accessors
    const Node& focus() const { return focus_.get(); }
    const handle& root() const { return root_; }
    size_t depth() const { return path_.size(); }  // For testing
    
private:
    // Core state - always present (spec lines 277-281)
    handle root_;           // Current root (may differ from original for branches)
    handle focus_;          // Current focus node
    Path path_;  // Zero-alloc for depth < 64
    
    // Transient overlay - present during speculation (spec lines 283-303)
    struct TransientOverlay {
        // Edit tracking
        struct Edit {
            enum Op { Insert, Remove, Replace, Append } op;
            size_t index;
            handle value;
        };
        
        // Staged changes
        std::optional<Node> modified_focus;
        immer::flex_vector<Edit, HotPathMP> child_edits;  // Edit log O(log n) operations
        
        // Performance optimization: batch appends (Sprint 2)
        immer::vector<handle, HotPathMP> pending_appends;
    };
    std::optional<TransientOverlay> overlay_;
    
    // Branching - cheap via structural sharing (spec lines 305-314)  
    struct Branch {
        std::string name;
        handle root;
        std::vector<std::string> parent_branch;  // For merge finding
        std::chrono::steady_clock::time_point created;
        
        // Required for immer::map operations
        bool operator==(const Branch& other) const {
            return name == other.name && root == other.root;
        }
    };
    using BranchMap = immer::map<std::string, Branch,
                                  std::hash<std::string>,
                                  std::equal_to<std::string>,
                                  HotPathMP>;
    BranchMap branches_;
    std::string current_branch_;
    
    // Ring buffer for time-travel (spec lines 330-333)
    static constexpr size_t SNAPSHOT_RING_SIZE = 100;
    mutable std::array<std::optional<Snapshot>, SNAPSHOT_RING_SIZE> snapshots_;
    mutable size_t snapshot_head_;
    mutable size_t snapshot_tail_;
    mutable uint64_t next_snapshot_id_;

    // Focus preservation state
    mutable CommitTelemetry last_telemetry_;
    mutable uint64_t root_epoch_counter_ = 0;
    
    // Telemetry tracking for bulk edit optimization
    mutable double last_apply_time_ = 0.0;
    mutable ApplyMode last_apply_mode_ = ApplyMode::PerOp;
    
    // Internal working types for focus preservation
    struct EditBuckets {
        std::vector<typename TransientOverlay::Edit> removes;   // sorted desc by index
        std::vector<typename TransientOverlay::Edit> replaces;  // stable insertion order
        std::vector<typename TransientOverlay::Edit> inserts;   // stable insertion order  
        std::vector<typename TransientOverlay::Edit> appends;   // as-is
    };
    
    // Focus preservation helper methods
    EditBuckets bucketize_edits(const std::vector<typename TransientOverlay::Edit>& edits) const;
    RemapResult compute_remap(size_t i0, const EditBuckets& buckets, FocusPolicy policy) const;
    std::pair<size_t, bool> resolve_policy_index(const RemapResult& rr, size_t size_prime, size_t i0, FocusPolicy policy) const;
    std::pair<Path, handle> rebuild_path_to_focus(handle new_root, const Path& old_path, 
                                                 std::optional<size_t> override_last = std::nullopt) const;
    children_type apply_bucketized_edits(children_type kids, const EditBuckets& buckets) const;
    
    // Sprint 3B: Differential snapshot computation
    immer::vector<typename Snapshot::Delta, HotPathMP> compute_deltas_from_previous() const;
    bool trees_equal(const handle& a, const handle& b) const;
    void compute_tree_diff(const handle& old_tree, const handle& new_tree, 
                          std::vector<size_t>& current_path,
                          std::vector<typename Snapshot::Delta>& deltas) const;
    
    // Validation helpers (debug only)
    #ifndef NDEBUG
    void validate_overlay_invariants() const;
    void validate_post_commit_invariants(const CommitTelemetry& telemetry) const;
    #endif
    
    // Legacy Sprint 1 helpers (will be replaced)
    using EditLog = immer::flex_vector<typename TransientOverlay::Edit, HotPathMP>;
    static children_type apply_edits(children_type kids, const EditLog& edits);
    handle rebuild_ancestors(handle new_focus) const;
};

// Focus preservation commit implementation (Production v1.0)
template<typename Node>
Zipper<Node>& Zipper<Node>::commit(const CommitOptions& opts) {
    auto start_time = std::chrono::high_resolution_clock::now();
    CommitTelemetry telemetry = {};
    
    // Fast path: no overlay
    if (!overlay_) {
        telemetry.t_commit_us = 0.0;
        last_telemetry_ = telemetry;
        return *this;
    }
    
    // Fast path: focus-only modification (no child edits)
    if (overlay_->child_edits.empty()) {
        auto t0 = std::chrono::high_resolution_clock::now();
        CommitTelemetry telemetry{};

        if (overlay_->modified_focus) {
            auto new_focus = focus_.update([&](const Node& f) {
                return *overlay_->modified_focus;
            });

            // Bubble to root if depth > 0; O(d · log f). O(1) when at root.
            handle new_root = path_.empty()
                ? new_focus
                : rebuild_ancestors(new_focus);

            // Update state
            focus_ = new_focus;
            root_  = new_root;
            telemetry.depth_d = static_cast<uint32_t>(path_.size());
            telemetry.parent_children_before =
            telemetry.parent_children_after  = static_cast<uint32_t>(new_focus.get().children.size());
            telemetry.f_local = telemetry.parent_children_after;
            telemetry.root_epoch = ++root_epoch_counter_;
            telemetry.focus_old_idx = path_.empty() ? 0u : static_cast<uint32_t>(path_.back().index);
            telemetry.focus_new_idx = telemetry.focus_old_idx;
            telemetry.focus_policy  = FocusPolicy::Nearest;
            telemetry.focus_preserved = true;
            telemetry.t_path_rebuild_us = 0.0; // we didn't time it separately here
        }

        overlay_.reset();

        auto t1 = std::chrono::high_resolution_clock::now();
        telemetry.t_commit_us =
            std::chrono::duration<double, std::micro>(t1 - t0).count();
        last_telemetry_ = telemetry;

        // Keep branch map in sync (you currently do this only in the slow path)
        if (auto* cur = branches_.find(current_branch_)) {
            Branch b = *cur;
            b.root = root_;
            branches_ = branches_.set(current_branch_, b);
        }
        return *this;
    }
    
    // Pre-conditions (DEBUG only)
    #ifndef NDEBUG
    validate_overlay_invariants();
    #endif
    
    // Capture telemetry baseline
    telemetry.depth_d = static_cast<uint32_t>(path_.size());
    telemetry.focus_old_idx = path_.empty() ? 0 : static_cast<uint32_t>(path_.back().index);
    telemetry.parent_children_before = static_cast<uint32_t>(focus_.get().children.size());
    telemetry.root_epoch = ++root_epoch_counter_;
    
    // Step 1: Normalize edits (O(k))  
    // Convert flex_vector to std::vector for processing
    std::vector<typename TransientOverlay::Edit> edits_vec;
    edits_vec.reserve(overlay_->child_edits.size());
    for (const auto& edit : overlay_->child_edits) {
        edits_vec.push_back(edit);
    }
    auto buckets = bucketize_edits(edits_vec);
    telemetry.edit_normalized = true;
    
    // Set k_parent_edits after bucketization to include all processed edits
    telemetry.k_parent_edits = static_cast<uint32_t>(
        buckets.removes.size() + buckets.replaces.size() + 
        buckets.inserts.size() + buckets.appends.size()
    );
    
    // Step 2: Compute remap (O(k))
    size_t original_focus_idx = path_.empty() ? 0 : path_.back().index;
    auto remap = compute_remap(original_focus_idx, buckets, opts.policy);
    
    // Step 3: Apply edits to focused parent (O(k·log f))
    auto new_kids = apply_bucketized_edits(focus_.get().children, buckets);
    telemetry.parent_children_after = static_cast<uint32_t>(new_kids.size());
    telemetry.f_local = telemetry.parent_children_after;
    
    // Transfer bulk edit telemetry from apply phase
    telemetry.t_apply_parent_us = last_apply_time_;
    telemetry.apply_mode = last_apply_mode_;
    
    auto new_focus_parent = focus_.update([&](const Node& f) {
        Node nf = overlay_->modified_focus ? *overlay_->modified_focus : f;
        nf.children = std::move(new_kids);
        return nf;
    });
    
    // Step 4: Rebuild ancestor spine (O(d·log f))
    auto new_root = rebuild_ancestors(new_focus_parent);
    
    // Step 5: Resolve policy and rebuild path (O(d))
    auto path_rebuild_start = std::chrono::high_resolution_clock::now();
    
    #ifndef NDEBUG
    // Node-focus invariant: last breadcrumb index selects focus_ within its parent
    if (!path_.empty()) {
        const auto& parent = path_.back().parent;
        assert(path_.back().index < parent.get().children.size() && 
               "Last breadcrumb must select focus_ within parent before rebuild");
    }
    #endif
    
    try {
        // NODE-FOCUS SEMANTICS (v1.0):
        // - focus_ is the node whose children we edited  
        // - path_.back().index selects focus_ within its parent
        // - Overlay edits apply to focus_.children, not parent.children
        // - Therefore: breadcrumb indices remain unchanged after commit
        auto [new_path, new_focus] = rebuild_path_to_focus(new_root, path_, /*override_last=*/std::nullopt);
        
        // Check if focus node's children were all removed - handle focus policy
        if (!overlay_->child_edits.empty() && new_focus.get().children.empty()) {
            // All children removed - apply focus policy (may throw FocusPromoteToParent)
            auto [target_idx, was_clamped] = resolve_policy_index({}, 0, 0, opts.policy);
            telemetry.guard_clamped = was_clamped;
            (void)target_idx;  // Unused but required for policy validation
        }
        
        // Check for path spill
        telemetry.path_spilled = (new_path.capacity() > INLINE_DEPTH);
        
        // Update state atomically
        root_ = new_root;
        path_ = std::move(new_path);
        focus_ = new_focus;
        
        // For node-focus v1.0: focus stays on same node, same breadcrumb index
        telemetry.focus_new_idx = static_cast<uint32_t>(path_.empty() ? 0 : path_.back().index);
        telemetry.focus_policy = opts.policy;  
        telemetry.focus_preserved = true;  // Always true for node-focus mode
        
    } catch (const FocusPromoteToParent&) {
        // Promote to parent: clear path, focus becomes old parent
        root_ = new_root;
        path_.clear();
        focus_ = new_focus_parent;
        
        telemetry.focus_new_idx = 0;  // Now at parent
        telemetry.focus_policy = FocusPolicy::Parent;
        telemetry.focus_preserved = false;  // Promoted to parent
    }
    
    auto path_rebuild_end = std::chrono::high_resolution_clock::now();
    telemetry.t_path_rebuild_us = std::chrono::duration<double, std::micro>(
        path_rebuild_end - path_rebuild_start).count();
    
    overlay_.reset();
    
    auto end_time = std::chrono::high_resolution_clock::now();
    telemetry.t_commit_us = std::chrono::duration<double, std::micro>(
        end_time - start_time).count();
    
    // Post-conditions (DEBUG only)
    #ifndef NDEBUG
    validate_post_commit_invariants(telemetry);
    #endif
    
    last_telemetry_ = telemetry;
    
    // Update current branch's root in branches map after commit
    auto current_branch_ptr = branches_.find(current_branch_);
    if (current_branch_ptr) {
        Branch updated_branch = *current_branch_ptr;
        updated_branch.root = root_;
        branches_ = branches_.set(current_branch_, updated_branch);
    }
    
    return *this;
}

// Apply edit log to children vector - O(k log n)
template<typename Node>
auto Zipper<Node>::apply_edits(children_type kids, const EditLog& edits) -> children_type {
    for (const auto& e : edits) {
        switch (e.op) {
            case TransientOverlay::Edit::Insert:
                kids = kids.insert(e.index, e.value);  // O(log n)
                break;
            case TransientOverlay::Edit::Remove:
                kids = kids.erase(e.index);  // O(log n)
                break;
            case TransientOverlay::Edit::Replace:
                kids = kids.set(e.index, e.value);  // O(log n)
                break;
            case TransientOverlay::Edit::Append:
                kids = kids.push_back(e.value);  // O(log n)
                break;
        }
    }
    return kids;  // New vector with structural sharing
}

// Rebuild ancestors from focus to root - O(depth)
template<typename Node>
auto Zipper<Node>::rebuild_ancestors(handle new_focus) const -> handle {
    auto cur = new_focus;
    
    // Walk path from leaf to root (safe reverse iteration)
    const size_t path_size = path_.size();
    if (path_size == 0) return cur;  // No ancestors to rebuild
    
    for (size_t i = 0; i < path_size; ++i) {
        size_t d = path_size - 1 - i;  // Reverse index safely
        const auto& crumb = path_[d];
        
        #ifndef NDEBUG
        // Debug guardrail as suggested
        assert(d < path_size && "Path index out of bounds");
        #endif
        
        // Rebuild parent using box::update() for immutable transformation
        auto rebuilt_parent = crumb.parent.update([&](const Node& p) {
            Node np = p;
            // Use persistent set operation (structural sharing preserved)
            auto kids = np.children.set(crumb.index, cur);
            np.children = std::move(kids);
            return np;
        });
        
        cur = std::move(rebuilt_parent);
    }
    
    return cur;  // New root with only spine rebuilt
}

// Focus preservation core algorithms (Production v1.0)

// Stable O(k) edit normalization with bucketing
template<typename Node>
auto Zipper<Node>::bucketize_edits(const std::vector<typename TransientOverlay::Edit>& edits) const -> EditBuckets {
    EditBuckets buckets;
    
    // Pre-allocate to avoid reallocations during bucketing
    buckets.removes.reserve(edits.size());
    buckets.replaces.reserve(edits.size());
    buckets.inserts.reserve(edits.size());
    buckets.appends.reserve(edits.size());
    
    // Bucket by operation type (preserves insertion order within buckets)
    for (const auto& e : edits) {
        switch (e.op) {
            case TransientOverlay::Edit::Remove:  
                buckets.removes.push_back(e);  
                break;
            case TransientOverlay::Edit::Replace: 
                buckets.replaces.push_back(e); 
                break;
            case TransientOverlay::Edit::Insert:  
                buckets.inserts.push_back(e);  
                break;
            case TransientOverlay::Edit::Append:  
                buckets.appends.push_back(e);  
                break;
        }
    }
    
    // Sort removes descending to prevent index drift
    std::sort(buckets.removes.begin(), buckets.removes.end(),
              [](const auto& a, const auto& b) { return a.index > b.index; });

    // Sort inserts ascending for bulk path (stable to preserve order among equals)
    // Bulk transient builder streams inserts "before i" - requires ascending order
    std::stable_sort(buckets.inserts.begin(), buckets.inserts.end(),
                     [](const auto& a, const auto& b) { return a.index < b.index; });

    return buckets;
}

// Closed-form O(k) remap computation
template<typename Node>
RemapResult Zipper<Node>::compute_remap(size_t i0, const EditBuckets& buckets, FocusPolicy policy) const {
    int64_t delta = 0; 
    size_t at_i0 = 0; 
    bool removed = false;
    
    // Process removes: shift left if before i0, mark removed if at i0
    for (const auto& e : buckets.removes) { 
        if (e.index < i0) --delta; 
        if (e.index == i0) removed = true; 
    }
    
    // Process inserts: shift right if before i0, count those at i0
    // Insert(j) semantics: insert BEFORE position j
    for (const auto& e : buckets.inserts) { 
        if (e.index < i0) ++delta; 
        else if (e.index == i0) ++at_i0; 
    }
    
    // Replaces and appends don't shift indices
    
    if (removed) {
        return {std::nullopt, policy};  // Policy resolution deferred
    }
    
    // Compute new index in int64_t for safe arithmetic, then range-check
    int64_t i1_raw = static_cast<int64_t>(i0) + delta + at_i0;
    size_t i1 = static_cast<size_t>(std::max(int64_t{0}, i1_raw));
    return {i1, policy};
}

// One-pass policy resolution
// Returns: {index, was_clamped}
template<typename Node>
std::pair<size_t, bool> Zipper<Node>::resolve_policy_index(const RemapResult& rr, size_t size_prime,
                                          size_t i0, FocusPolicy policy) const {
    // If not removed, use computed index with defensive clamping
    if (rr.new_index) {
        size_t idx = *rr.new_index;
        if (idx >= size_prime) {
            // Defensive clamp - should not happen with correct math
            idx = size_prime > 0 ? size_prime - 1 : 0;
            return {idx, true};  // Return index and clamping flag
        }
        return {idx, false};  // No clamping needed
    }

    // Handle removed focus based on policy
    if (policy == FocusPolicy::Nearest) {
        if (i0 < size_prime) return {i0, false};              // right neighbor exists
        if (size_prime > 0) return {size_prime - 1, false};   // fallback to left
        throw FocusPromoteToParent{};                         // empty parent → promote
    } else {
        throw FocusPromoteToParent{};                         // Parent policy
    }
}

// Zero-allocation path rebuild - single O(d) walk
template<typename Node>
std::pair<typename Zipper<Node>::Path, typename Zipper<Node>::handle> 
Zipper<Node>::rebuild_path_to_focus(handle new_root, const Path& old_path, 
                                   std::optional<size_t> override_last) const {
    const size_t d = old_path.size();
    Path new_path; 
    new_path.resize(d);  // Pre-size to avoid allocations
    
    handle h = new_root;
    for (size_t lvl = 0; lvl < d; ++lvl) {
        // ✅ Keep original path; only override if explicitly requested (future child-focus mode)
        size_t idx = old_path[lvl].index;
        if (override_last && lvl == d - 1) {
            idx = *override_last;  // Only for explicit child-focus mode
        }
        
        #ifndef NDEBUG
        // Debug guardrail: ensure index is valid
        if (idx >= h.get().children.size()) {
            std::cerr << "DEBUG: Path rebuild index error:" << std::endl;
            std::cerr << "  lvl=" << lvl << ", d=" << d << ", idx=" << idx << std::endl;
            std::cerr << "  children.size()=" << h.get().children.size() << std::endl;
            std::cerr << "  override_last=" << (override_last ? std::to_string(*override_last) : "nullopt") << std::endl;
            assert(false && "Child index out of bounds during path rebuild");
        }
        #endif
        
        new_path[lvl] = {h, idx};
        h = h.get().children[idx];  // O(1) child access
    }
    
    return {std::move(new_path), h};
}

// Bulk edit detection heuristic
inline bool should_use_bulk(size_t k, size_t f_local) {
    return (k >= 32) || (k * 8 >= f_local); // k ≥ 32 OR k ≥ 0.125·f
}

// Bulk edit function using immer transients (canonical pattern)
//
// PRECONDITION: b.inserts must be sorted in ascending order by index (stable among equals)
// WHY: Immer's transient builder pattern streams operations then calls persistent().
//      We stream "copy kids[i] then insert all ins[j] where ins[j].index==i", which
//      requires inserts to be ascending so we can iterate both arrays simultaneously.
// REFERENCE: https://public.sinusoid.es/immer/transients.html
template<typename Children, typename EditBuckets>
Children apply_bucketized_edits_bulk(const Children& kids, const EditBuckets& b) {
    using value_type = typename Children::value_type;
    const size_t n = kids.size();

    // Mark removals
    std::vector<uint8_t> removed(n, 0);
    for (const auto& e : b.removes) {
        // builder invariants guarantee e.index < n
        removed[e.index] = 1;
    }

    // Map replaces by original index (conflicts already prevented)
    std::vector<uint8_t> has_rep(n, 0);
    std::vector<value_type> rep;
    rep.resize(n);
    for (const auto& e : b.replaces) {
        has_rep[e.index] = 1;
        rep[e.index] = e.value;
    }

    // Inserts sorted ascending by bucketize_edits() to satisfy streaming precondition
    const auto& ins = b.inserts;
    size_t ins_i = 0;

    // Transient builder (canonical immer pattern)
    auto tr = Children{}.transient();
    // Optional: reserve approximate final size if your transient supports it:
    // tr.reserve(n - b.removes.size() + ins.size() + b.appends.size());

    // Stream: for each original slot i
    for (size_t i = 0; i < n; ++i) {
        // Inject all inserts "before i"
        while (ins_i < ins.size() && ins[ins_i].index == i) {
            tr.push_back(ins[ins_i].value);
            ++ins_i;
        }

        // Skip removed; otherwise emit replacement or original
        if (!removed[i]) {
            if (has_rep[i]) {
                tr.push_back(rep[i]);
            } else {
                tr.push_back(kids[i]);
            }
        }
    }

    // Any inserts at position == n (end)
    while (ins_i < ins.size()) {
        // must all have index == n by normalization/sanity
        tr.push_back(ins[ins_i].value);
        ++ins_i;
    }

    // Appends (semantically identical to insert at size' after removes/replaces/inserts)
    for (const auto& e : b.appends) {
        tr.push_back(e.value);
    }

    return tr.persistent(); // O(1) flip back to immutable
}

// Apply bucketed edits to children vector
template<typename Node>
auto Zipper<Node>::apply_bucketized_edits(children_type kids, const EditBuckets& buckets) const -> children_type {
    const size_t f_local = kids.size();
    const size_t k = buckets.removes.size() + buckets.replaces.size()
                   + buckets.inserts.size() + buckets.appends.size();

    const bool bulk = should_use_bulk(k, f_local);

    // Start phase timer
    const auto t0 = std::chrono::high_resolution_clock::now();

    children_type out;
    if (bulk) {
        out = apply_bucketized_edits_bulk(kids, buckets);
        // Update telemetry in commit() - we need access to last_telemetry_
    } else {
        // Existing per-op bucketed path: removes(desc) → replaces(stable) → inserts(stable) → appends
        out = kids;
        for (const auto& e : buckets.removes)  out = out.erase(e.index);
        for (const auto& e : buckets.replaces) out = out.set(e.index, e.value);
        for (const auto& e : buckets.inserts)  out = out.insert(e.index, e.value);
        for (const auto& e : buckets.appends)  out = out.push_back(e.value);
        // Update telemetry in commit() - we need access to last_telemetry_
    }

    // End phase timer (store in a member for commit() to read)
    const auto t1 = std::chrono::high_resolution_clock::now();
    last_apply_time_ =
        std::chrono::duration<double, std::micro>(t1 - t0).count();
    last_apply_mode_ =
        bulk ? ApplyMode::BulkTransient : ApplyMode::PerOp;

    return out;
}

// Sprint 3B: Differential snapshot implementation
template<typename Node>
immer::vector<typename Zipper<Node>::Snapshot::Delta, HotPathMP> 
Zipper<Node>::compute_deltas_from_previous() const {
    std::vector<typename Snapshot::Delta> deltas;
    
    // If this is the first snapshot, or no previous snapshot exists
    if (snapshot_head_ == snapshot_tail_) {
        // No deltas - this will be the baseline
        return immer::vector<typename Snapshot::Delta, HotPathMP>(deltas.begin(), deltas.end());
    }
    
    // Find the most recent snapshot
    size_t prev_slot = (snapshot_head_ + SNAPSHOT_RING_SIZE - 1) % SNAPSHOT_RING_SIZE;
    if (snapshots_[prev_slot].has_value()) {
        const Snapshot& prev = *snapshots_[prev_slot];
        
        // Compare current tree with previous tree
        std::vector<size_t> path;
        compute_tree_diff(prev.root, root_, path, deltas);
    }
    
    return immer::vector<typename Snapshot::Delta, HotPathMP>(deltas.begin(), deltas.end());
}

template<typename Node>
bool Zipper<Node>::trees_equal(const handle& a, const handle& b) const {
    // Structural sharing check first - if same handle, definitely equal
    if (a == b) return true;
    
    const Node& node_a = a.get();
    const Node& node_b = b.get();
    
    // Check if nodes themselves are equal (this depends on Node having operator==)
    return node_a == node_b;
}

template<typename Node>
void Zipper<Node>::compute_tree_diff(const handle& old_tree, const handle& new_tree,
                                    std::vector<size_t>& current_path,
                                    std::vector<typename Snapshot::Delta>& deltas) const {
    // If trees are structurally identical (via immer sharing), no diff needed
    if (old_tree == new_tree) return;
    
    const Node& old_node = old_tree.get();
    const Node& new_node = new_tree.get();
    
    // Check if node content changed (requires Node to have operator!=)
    if (!(old_node == new_node)) {
        deltas.push_back({
            .op = Snapshot::Delta::NodeChanged,
            .path = current_path,
            .old_value = old_tree,
            .new_value = new_tree
        });
    }
    
    // Compare children
    const auto& old_children = old_node.children;
    const auto& new_children = new_node.children;
    
    size_t old_size = old_children.size();
    size_t new_size = new_children.size();
    size_t common_size = std::min(old_size, new_size);
    
    // Compare existing children recursively
    for (size_t i = 0; i < common_size; ++i) {
        current_path.push_back(i);
        compute_tree_diff(old_children[i], new_children[i], current_path, deltas);
        current_path.pop_back();
    }
    
    // Handle inserted children
    for (size_t i = common_size; i < new_size; ++i) {
        std::vector<size_t> child_path = current_path;
        child_path.push_back(i);
        deltas.push_back({
            .op = Snapshot::Delta::ChildInserted,
            .path = child_path,
            .old_value = handle{}, // Empty for insertions
            .new_value = new_children[i]
        });
    }
    
    // Handle removed children  
    for (size_t i = new_size; i < old_size; ++i) {
        std::vector<size_t> child_path = current_path;
        child_path.push_back(i);
        deltas.push_back({
            .op = Snapshot::Delta::ChildRemoved,
            .path = child_path,
            .old_value = old_children[i],
            .new_value = handle{} // Empty for removals
        });
    }
}

// Debug validation helpers
#ifndef NDEBUG
template<typename Node>
void Zipper<Node>::validate_overlay_invariants() const {
    if (!overlay_) return;
    
    // Check for conflicting operations
    std::unordered_set<size_t> removed_indices;
    std::unordered_set<size_t> replaced_indices;
    
    for (const auto& edit : overlay_->child_edits) {
        switch (edit.op) {
            case TransientOverlay::Edit::Remove:
                assert(removed_indices.find(edit.index) == removed_indices.end() && 
                       "Duplicate Remove operation");
                removed_indices.insert(edit.index);
                break;
            case TransientOverlay::Edit::Replace:
                assert(replaced_indices.find(edit.index) == replaced_indices.end() && 
                       "Duplicate Replace operation");
                replaced_indices.insert(edit.index);
                break;
            default:
                break;
        }
    }
    
    // No {Remove(i), Replace(i)} conflicts
    for (size_t idx : removed_indices) {
        assert(replaced_indices.find(idx) == replaced_indices.end() && 
               "Conflicting Remove and Replace operations at same index");
    }
    
    // Operation-specific index validation aligned with documented semantics
    size_t parent_size = focus_.get().children.size();
    for (const auto& edit : overlay_->child_edits) {
        switch (edit.op) {
            case TransientOverlay::Edit::Insert:
                assert(edit.index <= parent_size && "Insert allows index <= size (end insert)");
                break;
            case TransientOverlay::Edit::Remove:
            case TransientOverlay::Edit::Replace:
                assert(edit.index < parent_size && "Remove/Replace requires existing element");
                break;
            case TransientOverlay::Edit::Append:
                // No index validation needed
                break;
        }
    }
}

template<typename Node>
void Zipper<Node>::validate_post_commit_invariants(const CommitTelemetry& telemetry) const {
    // Path invariant: replay indices should land on focus
    if (!path_.empty()) {
        handle h = root_;
        for (const auto& crumb : path_) {
            assert(crumb.index < h.get().children.size() && "Invalid breadcrumb index");
            h = h.get().children[crumb.index];
        }
        // Note: Can't easily compare handles without equality operator
    }
    
    // Log unexpected conditions (only in debug builds)
    if (telemetry.guard_clamped) {
        std::cerr << "WARNING: Focus index required clamping - possible bug in remap calculation\n";
    }
    
    if (telemetry.path_spilled) {
        std::cerr << "INFO: Path exceeded inline capacity at depth " << telemetry.depth_d << "\n";
    }
}
#endif

} // namespace imz