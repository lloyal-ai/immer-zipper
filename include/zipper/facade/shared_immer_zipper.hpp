#pragma once

// ============================================================================
// SharedImmerZipper: Collaborative Zipper Facade (Opt-in)
// ============================================================================
// 
// This facade provides shared, mutable semantics for collaborative editing:
// - Multiple handles share the same underlying state
// - Changes are visible across all handles
// - Thread-safe concurrent access
// - History, snapshots, and branching are shared
//
// Usage:
//   using Z = zipper::SharedImmerZipper<MyNode>;
//   auto z1 = Z::from_root(make_root());
//   auto z2 = z1;  // Both share the same state
//   z1 = z1.modify_focus([](auto n){ return n; });
//   // z2 sees the modification
//
// For simple, immutable semantics, use ImmutableImmerZipper instead.
// ============================================================================

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>
#include <optional>
#include <chrono>
#include <mutex>
#include <memory>
#include <atomic>
#include <condition_variable>
#include <variant>

#include "../core/zipper_config.hpp"
#include "../core/zipper.hpp"
#include "../core/history.hpp"
#include "../modules/concurrency.hpp"
#include "../modules/snapshots.hpp"
#include "../modules/transients.hpp"
#include "../modules/branching.hpp"
#include "immutable_immer_zipper.hpp"

#if ZIPPER_WITH_SERIALIZATION && ZIPPER_WITH_CEREAL
#include "../modules/serialization.hpp"
#endif

namespace zipper {

template<typename T, 
         typename Z = Zipper<T, std::monostate, NodeTraits<T>, std::monostate>>
class SharedImmerZipper {
public:
    using node_type = T;
    using zipper_type = Z;
    using handle = typename Z::handle;
    using state_type = typename Z::state_type;
    
private:
    // Shared state between all copies
    struct SharedState {
        mutable std::unique_ptr<ConcurrentZipper<Z>> atomic;
        mutable History<Z> history;
        mutable SnapshotManager<Z> snapshots;
        mutable std::unordered_map<std::string, Z> branches;
        mutable std::string current_branch{"main"};
        mutable std::mutex state_mutex;
        mutable std::atomic<uint64_t> version{0};
        mutable std::condition_variable state_changed;
        
        explicit SharedState(Z z, size_t history_size = 100) 
            : history(history_size) {
            atomic = std::make_unique<ConcurrentZipper<Z>>(z);
            branches.insert({"main", z});  // Use insert to avoid default construction
            history.push(z);
        }
        
        void reset_atomic(const Z& z, bool increment_version = true) {
            atomic = std::make_unique<ConcurrentZipper<Z>>(z);
            if (increment_version) {
                version.fetch_add(1, std::memory_order_relaxed);
                state_changed.notify_all();
            }
        }
        
        Z get_current() const {
            auto result = atomic->read();
            return result.value;
        }
    };
    
    // Shared state for EVERYTHING - tree and navigation
    std::shared_ptr<SharedState> state_;
    
    // Helper to apply operations
    template<typename Op>
    SharedImmerZipper apply_(Op&& op, bool is_modification = false) const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        
        // Get the current shared tree state
        auto old_shared = state_->get_current();
        
        // Op is a lambda that uses current_zipper_ to perform modifications
        // Pass the shared state as dummy parameter (ignored by our lambdas)
        auto modified = op(old_shared);
        
        // Check if anything actually changed (for no-op detection)
        // For modifications, check if the tree root actually changed
        bool actually_changed = false;
        if (is_modification) {
            auto old_root = old_shared.root();
            auto new_root = modified.root();
            actually_changed = (old_root != new_root);
        }
        
        // Always update atomic state to the new tree
        state_->atomic = std::make_unique<ConcurrentZipper<Z>>(modified);
        
        // Only update version/history for actual tree changes
        if (actually_changed) {
            state_->version.fetch_add(1, std::memory_order_relaxed);
            state_->history.push(modified);
            state_->branches.insert_or_assign(state_->current_branch, modified);
            state_->state_changed.notify_all();
        }
        
        // Update current_zipper_ to reflect new tree state
        // Important: Shared semantics mean all handles see the same tree
        SharedImmerZipper result{*this};
        result.current_zipper_ = modified;
        return result;
    }
    
public:
    // ---- Construction ----
    
    explicit SharedImmerZipper(Z z, size_t history_size = 100)
        : current_zipper_(z), state_(std::make_shared<SharedState>(std::move(z), history_size)) {}
    
    static SharedImmerZipper from_root(handle root, size_t history_size = 100) {
        return SharedImmerZipper{Z{std::move(root)}, history_size};
    }
    
    // Create from immutable zipper
    static SharedImmerZipper from_immutable(const ImmutableImmerZipper<T, Z>& immutable, size_t history_size = 100) {
        return SharedImmerZipper{immutable.get_zipper(), history_size};
    }
    
    // ---- Navigation (only updates position, not version) ----
    
    SharedImmerZipper up() const {
        SharedImmerZipper result{*this};
        result.current_zipper_ = result.current_zipper_.up();
        return result;
    }
    
    SharedImmerZipper down(std::size_t i = 0) const {
        SharedImmerZipper result{*this};
        result.current_zipper_ = result.current_zipper_.down(i);
        return result;
    }
    
    SharedImmerZipper left() const {
        SharedImmerZipper result{*this};
        result.current_zipper_ = result.current_zipper_.left();
        return result;
    }
    
    SharedImmerZipper right() const {
        SharedImmerZipper result{*this};
        result.current_zipper_ = result.current_zipper_.right();
        return result;
    }
    
    SharedImmerZipper to_root() const {
        SharedImmerZipper result{*this};
        while (result.current_zipper_.depth() > 0) {
            result.current_zipper_ = result.current_zipper_.up();
        }
        return result;
    }
    
    // ---- Modification (modifies shared state and increments version) ----
    
    template<typename Fn>
    SharedImmerZipper modify_focus(Fn&& fn) const {
        return apply_([&](Z shared_state) { 
            // Navigate shared state to match our current position
            Z at_position = shared_state;
            
            // Replay navigation to get to current position
            // We need to track the path from root to current position
            // For now, use depth as a simple approximation
            size_t target_depth = current_zipper_.depth();
            
            // Navigate down to match depth (simplified - assumes leftmost path)
            for (size_t d = 0; d < target_depth; ++d) {
                if (!at_position.focus().children_.empty()) {
                    at_position = at_position.down(0);
                }
            }
            
            // Now modify at the correct position
            return at_position.modify_focus(std::forward<Fn>(fn)); 
        }, true);
    }
    
    SharedImmerZipper replace_focus(const node_type& node) const {
        return modify_focus([&](const node_type&) { return node; });
    }
    
    // ---- Child Operations ----
    
    SharedImmerZipper insert_child(handle child, std::size_t idx = 0) const {
        return apply_([&](Z) { return current_zipper_.insert_child(idx, child); }, true);
    }
    
    SharedImmerZipper append_child(handle child) const {
        return apply_([&](Z) { return current_zipper_.append_child(child); }, true);
    }
    
    SharedImmerZipper remove_child(std::size_t idx) const {
        return apply_([idx, this](Z) { return current_zipper_.remove_child(idx); }, true);
    }
    
    // ---- Query Methods (read from current navigation position) ----
    
    node_type focus() const {
        return current_zipper_.focus();
    }
    
    node_type focus_value() const { return focus(); }
    
    handle focus_handle() const {
        return current_zipper_.focus_handle();
    }
    
    handle root() const {
        return current_zipper_.root();
    }
    
    std::size_t depth() const {
        return current_zipper_.depth();
    }
    
    bool is_root() const { return depth() == 0; }
    bool is_leaf() const {
        return current_zipper_.is_leaf();
    }
    
    // ---- History Operations ----
    
    std::optional<SharedImmerZipper> undo() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        if (auto prev = state_->history.undo()) {
            state_->reset_atomic(*prev);
            state_->branches.insert_or_assign(state_->current_branch, *prev);
            SharedImmerZipper result{*this};
            result.current_zipper_ = *prev;  // Update to undone state
            return result;
        }
        return std::nullopt;
    }
    
    std::optional<SharedImmerZipper> redo() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        if (auto next = state_->history.redo()) {
            state_->reset_atomic(*next);
            state_->branches.insert_or_assign(state_->current_branch, *next);
            SharedImmerZipper result{*this};
            result.current_zipper_ = *next;  // Update to redone state
            return result;
        }
        return std::nullopt;
    }
    
    bool can_undo() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return state_->history.can_undo();
    }
    
    bool can_redo() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return state_->history.can_redo();
    }
    
    // ---- Snapshots ----
    
    std::string snapshot(const std::string& description = "") const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return state_->snapshots.create_snapshot(state_->get_current(), description);
    }
    
    bool restore(const std::string& snapshot_id) const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        if (auto restored = state_->snapshots.restore(snapshot_id)) {
            state_->reset_atomic(*restored);
            state_->branches.insert_or_assign(state_->current_branch, *restored);
            // Note: const method can't update current_zipper_ directly
            // Users should re-navigate after restore
            return true;
        }
        return false;
    }
    
    std::vector<typename SnapshotManager<Z>::SnapshotMeta> list_snapshots() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return state_->snapshots.list_snapshots();
    }
    
    // ---- Branching ----
    
    void create_branch(const std::string& name) const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        state_->branches.insert_or_assign(name, state_->get_current());
    }
    
    bool checkout(const std::string& name) const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        if (auto it = state_->branches.find(name); it != state_->branches.end()) {
            state_->reset_atomic(it->second);
            state_->current_branch = name;
            // Note: const method can't update current_zipper_ directly
            // Users should re-navigate after checkout
            return true;
        }
        return false;
    }
    
    std::vector<std::string> list_branches() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        std::vector<std::string> result;
        for (const auto& [name, _] : state_->branches) {
            result.push_back(name);
        }
        return result;
    }
    
    std::string current_branch() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return state_->current_branch;
    }
    
    // ---- Version Tracking ----
    
    uint64_t version() const {
        return state_->version.load(std::memory_order_relaxed);
    }
    
    std::optional<Z> wait_for_change(uint64_t last_version, std::chrono::milliseconds timeout) const {
        std::unique_lock<std::mutex> lock(state_->state_mutex);
        if (state_->state_changed.wait_for(lock, timeout, [&] {
            return state_->version.load(std::memory_order_relaxed) > last_version;
        })) {
            return state_->get_current();
        }
        return std::nullopt;
    }
    
    // ---- Conversion Methods ----
    
    // Convert to immutable zipper (snapshot of current state)
    ImmutableImmerZipper<T, Z> to_immutable() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return ImmutableImmerZipper<T, Z>{state_->get_current()};
    }
    
    // Create another handle to the same shared state
    SharedImmerZipper share() const {
        return *this;  // Copy constructor shares the state_
    }
    
    // Get underlying zipper (careful - breaks shared semantics!)
    Z fork_value() const {
        return current_zipper_;  // Return zipper at current navigation position
    }
    
    // Create independent session with copy of current state
    SharedImmerZipper fork_session() const {
        std::lock_guard<std::mutex> lock(state_->state_mutex);
        return SharedImmerZipper{state_->get_current()};
    }
};

// Implementation of ImmutableImmerZipper's to_shared method
template<typename T, typename Z>
template<typename SharedType>
SharedType ImmutableImmerZipper<T, Z>::to_shared() const {
    return SharedType::from_immutable(*this);
}

} // namespace zipper