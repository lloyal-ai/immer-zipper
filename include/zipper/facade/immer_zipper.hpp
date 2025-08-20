#pragma once

// ============================================================================
// ImmerZipper: Unified Facade for All Zipper Patterns
// ============================================================================
// 
// This facade provides a single handle with all functionality:
// - Navigation and modification (via base Zipper)
// - Thread-safe concurrent access (via ConcurrentZipper)
// - Snapshots and time-travel (via SnapshotManager)
// - Batch operations (via TransientZipper)
// - Branching for counterfactuals (simplified branch tracking)
// - Persistence (via PersistentZipper when enabled)
//
// Usage:
//   using Z = zipper::ImmerZipper<MyNode>;
//   auto z = Z::from_root(make_root());
//   z = z.down(0).modify_focus([](auto n){ return n; }).snapshot("checkpoint");
//
// ============================================================================

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>
#include <optional>
#include <chrono>
#include <variant>
#include <mutex>
#include <memory>
#include <atomic>
#include <condition_variable>
#include <utility>

#include "../core/zipper_config.hpp"
#include "../core/zipper.hpp"
#include "../core/history.hpp"
#include "../modules/concurrency.hpp"
#include "../modules/snapshots.hpp"
#include "../modules/transients.hpp"
#include "../modules/branching.hpp"

#if ZIPPER_WITH_SERIALIZATION && ZIPPER_WITH_CEREAL
#include "../modules/serialization.hpp"
#endif

namespace zipper {

// Static assertion for thread safety when using concurrency
static_assert(ZIPPER_MEMORY_THREADSAFE,
    "ImmerZipper requires thread-safe memory policy. "
    "Set ZIPPER_MEMORY_THREADSAFE=1 or use a thread-safe memory policy.");

// Note: Subscription/observability is handled by RPP reactive layer
// ImmerZipper provides version() and wait_for_change() for integration

// Facade over existing building blocks
// Z defaults to Zipper with default state and traits
template<typename T, 
         typename Z = Zipper<T, std::monostate, NodeTraits<T>, std::monostate>>
class ImmerZipper {
public:
    using node_type = T;
    using zipper_type = Z;
    using handle = typename Z::handle;
    using state_type = typename Z::state_type;
    
private:
    // Shared state between all copies of the facade
    struct SharedState {
        // Core state - use unique_ptr so we can reassign ConcurrentZipper
        mutable std::unique_ptr<ConcurrentZipper<Z>> atomic;
        
        // History for undo/redo
        mutable History<Z> history;
        
        // Snapshot management
        mutable SnapshotManager<Z> snapshots;
        
        // Branch management
        mutable std::unordered_map<std::string, Z> branches;
        mutable std::string current_branch{"main"};
        
        // Single mutex for all state operations
        mutable std::mutex state_mutex;
        
        // Version counter for change detection
        mutable std::atomic<uint64_t> version{0};
        
        // Change notification for wait_for_change()
        mutable std::condition_variable state_changed;
        
        // Constructor
        explicit SharedState(Z z, size_t history_size = 100) 
            : history(history_size) {
            atomic = std::make_unique<ConcurrentZipper<Z>>(z);
            branches.emplace("main", z);
            history.push(z);
        }
        
        // Helper to reset atomic (needed for checkout/restore)
        void reset_atomic(const Z& z) {
            atomic = std::make_unique<ConcurrentZipper<Z>>(z);
            version.fetch_add(1, std::memory_order_relaxed);
            state_changed.notify_all();
        }
    };
    
    // Each ImmerZipper has its own navigation position
    Z current_zipper_;
    
    // Shared state for tree modifications, history, etc.
    std::shared_ptr<SharedState> state_;
    
public:
    // ---- Construction ----
    
    explicit ImmerZipper(Z z, size_t history_size = 100)
        : current_zipper_(z), state_(std::make_shared<SharedState>(std::move(z), history_size)) {}
    
    static ImmerZipper from_root(handle root, size_t history_size = 100) {
        return ImmerZipper{Z{std::move(root)}, history_size};
    }
    
    // Copy operations work naturally with shared_ptr
    ImmerZipper(const ImmerZipper&) = default;
    ImmerZipper& operator=(const ImmerZipper&) = default;
    ImmerZipper(ImmerZipper&&) = default;
    ImmerZipper& operator=(ImmerZipper&&) = default;
    
    // ---- Navigation (persistent by default) ----
    
    ImmerZipper up() const {
        ImmerZipper result{*this};
        result.current_zipper_ = result.current_zipper_.up();
        return result;
    }
    
    ImmerZipper down(std::size_t i = 0) const {
        ImmerZipper result{*this};
        result.current_zipper_ = result.current_zipper_.down(i);
        return result;
    }
    
    ImmerZipper left() const {
        ImmerZipper result{*this};
        result.current_zipper_ = result.current_zipper_.left();
        return result;
    }
    
    ImmerZipper right() const {
        ImmerZipper result{*this};
        result.current_zipper_ = result.current_zipper_.right();
        return result;
    }
    
    ImmerZipper to_root() const {
        ImmerZipper result{*this};
        while (result.current_zipper_.depth() > 0) {
            result.current_zipper_ = result.current_zipper_.up();
        }
        return result;
    }
    
    // ---- History (undo/redo/time-travel) ----
    
    std::optional<ImmerZipper> undo() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        if (auto prev = state_->history.undo()) {
            state_->reset_atomic(*prev);
            state_->branches.erase(state_->current_branch);
            state_->branches.emplace(state_->current_branch, *prev);
            ImmerZipper result{*this};
            result.current_zipper_ = *prev;  // Update to undone state
            return result;
        }
        return std::nullopt;
    }
    
    std::optional<ImmerZipper> redo() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        if (auto next = state_->history.redo()) {
            state_->reset_atomic(*next);
            state_->branches.erase(state_->current_branch);
            state_->branches.emplace(state_->current_branch, *next);
            ImmerZipper result{*this};
            result.current_zipper_ = *next;  // Update to redone state
            return result;
        }
        return std::nullopt;
    }
    
    std::optional<ImmerZipper> goto_state(size_t index) const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        if (auto state = state_->history.jump_to(index)) {
            state_->reset_atomic(*state);
            state_->branches.erase(state_->current_branch);
            state_->branches.emplace(state_->current_branch, *state);
            ImmerZipper result{*this};
            result.current_zipper_ = *state;  // Update to target state
            return result;
        }
        return std::nullopt;
    }
    
    size_t history_size() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return state_->history.size();
    }
    
    size_t history_index() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        // Return human-readable 1-based index (0-based internal + 1)
        return state_->history.index() + 1;
    }
    
    bool can_undo() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return state_->history.can_undo();
    }
    
    bool can_redo() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return state_->history.can_redo();
    }
    
    // ---- Queries ----
    
    // Safe handle access (preserves structural sharing)
    handle focus_handle() const {
        return current_zipper_.focus_handle();
    }
    
    // Value copy for safety when needed
    node_type focus_value() const {
        return current_zipper_.focus();  // returns by value
    }
    
    // REMOVED: Dangerous reference-returning focus()
    // const node_type& focus() const;  // Would cause dangling reference
    
    handle root() const {
        return current_zipper_.root();
    }
    
    std::size_t depth() const {
        return current_zipper_.depth();
    }
    
    bool can_up() const {
        return current_zipper_.depth() > 0;
    }
    
    bool can_down() const {
        auto h = current_zipper_.focus_handle();
        return !h->children().empty();
    }
    
    bool can_left() const {
        auto left_result = current_zipper_.left();
        return left_result.focus_handle() != current_zipper_.focus_handle();
    }
    
    bool can_right() const {
        auto right_result = current_zipper_.right();
        return right_result.focus_handle() != current_zipper_.focus_handle();
    }
    
    // ---- Edits (persistent by default) ----
    
    template<typename Fn>
    ImmerZipper modify_focus(Fn&& f) const {
        // Start from current navigation position
        return apply_checked_([&, this](Z) { 
            return current_zipper_.modify_focus(std::forward<Fn>(f)); 
        });
    }
    
    ImmerZipper replace_focus(const node_type& new_node) const {
        // Start from current navigation position
        return apply_checked_([&, this](Z) { 
            return current_zipper_.replace_focus(new_node); 
        });
    }
    
    // Structural modifications always record in history (even if they might fail)
    ImmerZipper insert_child(std::size_t idx, handle h) const {
        return apply_([&, this](Z) { 
            return current_zipper_.insert_child(idx, h); 
        });
    }
    
    ImmerZipper insert_child(handle h) const {
        return apply_([&, this](Z) { 
            return current_zipper_.insert_child(h); 
        });
    }
    
    ImmerZipper remove_child(std::size_t idx) const {
        return apply_([&, this](Z) { 
            return current_zipper_.remove_child(idx); 
        });
    }
    
    // Convenience method for batch child operations
    template<typename Fn>
    ImmerZipper modify_children(Fn&& fn) const {
        return apply_([&](Z z) {
            auto focus_node = z.focus();
            auto new_children = fn(focus_node.children());
            return z.replace_focus(focus_node.with_children(new_children));
        });
    }
    
    // Batch edit at current focus using transients internally
    template<typename BatchFn>
    ImmerZipper batch_modify(BatchFn&& fn) const {
        return apply_([&](Z z) {
            zipper::TransientZipper<Z> tz{z};
            tz.begin_transaction();
            
            // User function operates on transient zipper
            // Note: TransientZipper has limited navigation, mostly modifications
            fn(tz);
            
            return tz.commit();
        });
    }
    
    // Simplified batch operation for modifying all nodes matching a predicate
    template<typename Pred, typename Fn>
    ImmerZipper modify_all(Pred&& predicate, Fn&& transform) const {
        return apply_([&](Z z) {
            zipper::TransientZipper<Z> tz{z};
            tz.begin_transaction();
            
            // Modify all nodes matching predicate
            tz.modify([&](const node_type& n) {
                if (predicate(n)) {
                    return transform(n);
                }
                return n;
            });
            
            return tz.commit();
        });
    }
    
    // ---- Branching (counterfactuals) ----
    
    void create_branch(const std::string& name) const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        auto current = state_->atomic->read();
        state_->branches.emplace(name, current.value);
    }
    
    bool checkout(const std::string& name) const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        if (auto it = state_->branches.find(name); it != state_->branches.end()) {
            state_->reset_atomic(it->second);
            state_->current_branch = name;
            return true;
        }
        return false;
    }
    
    std::vector<std::string> list_branches() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        std::vector<std::string> result;
        result.reserve(state_->branches.size());
        for (const auto& [name, _] : state_->branches) {
            result.push_back(name);
        }
        return result;
    }
    
    bool delete_branch(const std::string& name) const {
        if (name == "main" || name == state_->current_branch) {
            return false; // Can't delete main or current branch
        }
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return state_->branches.erase(name) > 0;
    }
    
    // Generate candidates from current Z, score them, adopt best
    template<typename Gen, typename Score>
    ImmerZipper best_of(Gen&& gen, Score&& score) const {
        // Work on immutable values to avoid mutating shared state
        auto base = fork_value();
        std::vector<Z> candidates = gen(base);
        
        // Include current state as a candidate
        candidates.insert(candidates.begin(), base);
        
        const Z* best = &candidates.front();
        double best_score = score(*best);
        
        for (const auto& candidate : candidates) {
            double s = score(candidate);
            if (s > best_score) {
                best = &candidate;
                best_score = s;
            }
        }
        
        // Atomically commit winner
        return apply_([&](Z) { return *best; });
    }
    
    // ---- Snapshots / Time-travel ----
    
    std::string snapshot(const std::string& description = "") const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        auto current = state_->atomic->read();
        return state_->snapshots.create_snapshot(current.value, description);
    }
    
    std::string incremental_snapshot(const std::string& description = "") const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        auto current = state_->atomic->read();
        return state_->snapshots.create_incremental(current.value, description);
    }
    
    bool restore(const std::string& snapshot_id) const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        if (auto restored = state_->snapshots.restore(snapshot_id)) {
            state_->reset_atomic(*restored);
            state_->branches.erase(state_->current_branch);
            state_->branches.emplace(state_->current_branch, *restored);
            return true;
        }
        return false;
    }
    
    std::vector<typename SnapshotManager<Z>::SnapshotMeta> list_snapshots() const {
        return state_->snapshots.list_snapshots();
    }
    
    std::optional<typename SnapshotManager<Z>::SnapshotDiff> diff_snapshots(
        const std::string& from_id,
        const std::string& to_id
    ) const {
        return state_->snapshots.diff(from_id, to_id);
    }
    
    // ---- Persistence (always available by default) ----
    
#if ZIPPER_WITH_SERIALIZATION && ZIPPER_WITH_CEREAL
    void save(const std::string& path, const std::string& session = "session") const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        auto current = state_->atomic->read();
        zipper::PersistentZipper<Z> pz{current.value, session};
        pz.save(path);
    }
    
    bool load(const std::string& path, const std::string& session = "session") {
        try {
            auto pz = zipper::PersistentZipper<Z>::load(path);
            std::lock_guard<std::mutex> lock(state_->state_mutex);
            state_->reset_atomic(pz.get_zipper());
            state_->branches.erase(state_->current_branch);
            state_->branches.emplace(state_->current_branch, pz.get_zipper());
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }
#else
    void save(const std::string& path, const std::string& session = "session") const {
        (void)path; (void)session;
        static_assert(ZIPPER_WITH_SERIALIZATION && ZIPPER_WITH_CEREAL,
            "Serialization requires ZIPPER_WITH_SERIALIZATION and ZIPPER_WITH_CEREAL");
    }
    
    bool load(const std::string& path, const std::string& session = "session") {
        (void)path; (void)session;
        static_assert(ZIPPER_WITH_SERIALIZATION && ZIPPER_WITH_CEREAL,
            "Serialization requires ZIPPER_WITH_SERIALIZATION and ZIPPER_WITH_CEREAL");
        return false;
    }
#endif
    
    // ---- Accessors ----
    
    Z current() const { 
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        auto result = state_->atomic->read();
        return result.value;
    }
    
    std::string current_branch() const { 
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return state_->current_branch; 
    }
    
    // ---- Isolation Methods ----
    
    // Get immutable value for pure computation
    Z fork_value() const {
        return current_zipper_;  // copy of current zipper at its navigation position
    }
    
    // Create independent session (new SharedState)
    ImmerZipper fork_session() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        auto result = state_->atomic->read();
        auto z = result.value;
        size_t hist_size = state_->history.capacity();
        return ImmerZipper{z, hist_size};  // fresh SharedState
    }
    
    // Explicit shared handle (documents intent)
    ImmerZipper share() const {
        return *this;  // same SharedState, clear semantics
    }
    
    // ---- Advanced Operations ----
    
    // Direct atomic update for custom operations
    template<typename Op>
    ImmerZipper update(Op&& operation) const {
        return apply_([&](Z z) {
            return operation(std::move(z));
        });
    }
    
    // Wait for changes with optional timeout
    template<typename Duration>
    std::optional<Z> wait_for_change(
        uint64_t last_version,
        Duration timeout
    ) const {
        std::unique_lock<std::mutex> lock(state_->state_mutex);
        
        // Predicate-based wait (no polling)
        bool changed = state_->state_changed.wait_for(
            lock, timeout,
            [&]{ return state_->version.load() != last_version; }
        );
        
        if (!changed) return std::nullopt;
        
        auto result = state_->atomic->read();
        return result.value;
    }
    
    // Get current version for change detection
    uint64_t version() const {
        return state_->version.load();
    }
    
    // Note: subscribe() removed - use RPP reactive layer for subscriptions
    // ImmerZipper provides version() for polling and wait_for_change() for blocking
    
private:
    // Helper to check if two zippers are effectively the same
    bool is_same_state(const Z& z1, const Z& z2) const {
        // Fast path: same handle and depth
        if (z1.focus_handle() == z2.focus_handle() && 
            z1.depth() == z2.depth()) {
            return true;
        }
        
        // Structural equality check if available
        if constexpr (NodeTraits<node_type>::has_structural_equality) {
            return z1.depth() == z2.depth() &&
                   NodeTraits<node_type>::structurally_equal(
                       z1.focus(), z2.focus());
        }
        
        return false;
    }
    
    // Apply with no-op filtering to avoid history spam
    template<class Op>
    ImmerZipper apply_checked_(Op&& op) const {
        ImmerZipper result{*this};
        
        {
            std::lock_guard<std::mutex> lock(result.state_->state_mutex);
            
            // Get current state
            Z old_z = result.state_->atomic->read().value;
            
            // Apply operation (which uses current_zipper_)
            Z new_z = std::invoke(op, old_z);
            
            // Check if state actually changed
            if (is_same_state(old_z, new_z)) {
                // No-op: don't update history or version
                return result;
            }
            
            // Update atomic state
            result.state_->atomic->update([&](Z) {
                return new_z;
            });
            
            // Update result's current_zipper_ to reflect the new tree
            result.current_zipper_ = new_z;
            
            // Update shared state only if changed
            result.state_->branches.erase(result.state_->current_branch);
            result.state_->branches.emplace(result.state_->current_branch, new_z);
            result.state_->history.push(new_z);
            result.state_->version.fetch_add(1, std::memory_order_relaxed);
        }
        
        // Notify after unlock
        result.state_->state_changed.notify_all();
        return result;
    }
    
    // One-step atomic transform that keeps branch head in sync and optionally updates history
    // Template for performance (avoids std::function overhead)
    // IMPORTANT: Op must be pure w.r.t. the facade (no reentrant facade calls)
    // WARNING: Calling any facade method from within Op will cause deadlock!
    template<class Op>
    ImmerZipper apply_(Op&& op, bool record_history = true) const {
        ImmerZipper result{*this};
        
        {
            std::lock_guard<std::mutex> lock(result.state_->state_mutex);
            
            // Get current state
            Z old_z = result.state_->atomic->read().value;
            
            // Apply operation (which uses current_zipper_)
            Z new_z = std::invoke(op, old_z);
            
            // Update atomic state
            result.state_->atomic->update([&](Z) {
                return new_z;
            });
            
            // Update result's current_zipper_ to reflect the new tree
            result.current_zipper_ = new_z;
            
            // Update shared state
            result.state_->branches.erase(result.state_->current_branch);
            result.state_->branches.emplace(result.state_->current_branch, new_z);
            
            // Only update history and version if requested (not for navigation)
            if (record_history) {
                result.state_->history.push(new_z);
                result.state_->version.fetch_add(1, std::memory_order_relaxed);
            }
        }
        
        // Notify after unlock
        result.state_->state_changed.notify_all();
        return result;
    }
    
};

// Type aliases for convenience
template<typename Node>
using IZ = ImmerZipper<Node>;

// Session alias emphasizes shared mutable session semantics
template<typename Node>
using IZSession = ImmerZipper<Node>;

// Static assertion to ensure thread-safe memory policy
static_assert(ZIPPER_MEMORY_THREADSAFE,
    "ImmerZipper uses ConcurrentZipper internally; "
    "set ZIPPER_MEMORY_THREADSAFE=1 or provide a threadsafe memory policy.");

} // namespace zipper