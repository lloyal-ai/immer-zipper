/**
 * immer-zipper v2.0
 * 
 * Core Zipper type - Single unified class with all capabilities
 * Based on spec: docs/spec/v2.md lines 270-333
 * 
 * Sprint 0: Basic scaffolding only
 */

#pragma once

#include <immer/box.hpp>
#include <immer/vector.hpp>
#include <immer/flex_vector.hpp>
#include <immer/map.hpp>
#include <immer/heap/malloc_heap.hpp>
#include <immer/heap/heap_policy.hpp>
#include <immer/memory_policy.hpp>
#include <optional>
#include <string>
#include <chrono>
#include <array>

#include "core/inlined_vector.hpp"
#include "core/breadcrumb.hpp"

namespace imz {

// Memory policies from spec lines 150-165
using MemoryPolicy = immer::memory_policy<
    immer::unsafe_free_list_heap_policy<immer::malloc_heap>,
    immer::unsafe_refcount_policy,  // Single-threaded hot path
    immer::no_lock_policy,
    immer::gc_transience_policy
>;

using SharedMemoryPolicy = immer::memory_policy<
    immer::free_list_heap_policy<immer::malloc_heap>,
    immer::refcount_policy,  // Thread-safe for concurrent access
    immer::default_lock_policy,
    immer::gc_transience_policy
>;

/**
 * Core Zipper type - Sprint 0 scaffolding
 * Full implementation in subsequent sprints
 */
template<typename Node>
class Zipper {
public:
    // Types (spec lines 272-275)
    using node_type = Node;
    using handle = immer::box<Node, MemoryPolicy>;
    using children_type = immer::flex_vector<handle, MemoryPolicy>;  // O(log n) insert/erase
    
    // Sprint 0: Basic constructor only
    explicit Zipper(handle root) 
        : root_(root)
        , focus_(root) 
        , current_branch_("main")
        , snapshot_head_(0)
        , snapshot_tail_(0)
        , next_snapshot_id_(1)
        , timeline_position_(0) {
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
    
    // Accessors
    const Node& focus() const { return focus_.get(); }
    const handle& root() const { return root_; }
    size_t depth() const { return path_.size(); }  // For testing
    
private:
    // Core state - always present (spec lines 277-281)
    handle root_;           // Current root (may differ from original for branches)
    handle focus_;          // Current focus node
    zipper::InlinedVector<Breadcrumb<handle>, 64> path_;  // Zero-alloc for depth < 64
    
    // Transient overlay - present during speculation (spec lines 283-303)
    struct TransientOverlay {
        // Edit tracking for focus preservation
        struct Edit {
            enum Op { Insert, Remove, Replace, Append } op;
            size_t index;
            handle value;
        };
        
        // Staged changes
        std::optional<Node> modified_focus;
        immer::vector<Edit, MemoryPolicy> child_edits;  // Edit log for replay
        
        // Focus tracking for anchor remapping
        size_t original_focus_idx;
        size_t current_focus_idx;
        
        // Performance optimization: batch appends
        immer::vector<handle, MemoryPolicy> pending_appends;
    };
    std::optional<TransientOverlay> overlay_;
    
    // Branching - cheap via structural sharing (spec lines 305-314)
    struct Branch {
        std::string name;
        handle root;
        std::vector<std::string> parent_branch;  // For merge finding
        std::chrono::steady_clock::time_point created;
    };
    immer::map<std::string, Branch, MemoryPolicy> branches_;
    std::string current_branch_;
    
    // Snapshots - differential with structural sharing (spec lines 316-328)
    struct Snapshot {
        uint64_t id;
        handle root;
        zipper::InlinedVector<size_t, 64> focus_path;  // Indices from root
        
        // Differential storage
        struct Delta {
            enum Op { NodeChanged, ChildInserted, ChildRemoved } op;
            std::vector<size_t> path;  // Path to change
            handle old_value;  // For rollback
            handle new_value;  // For forward
        };
        immer::vector<Delta, MemoryPolicy> deltas_from_previous;
    };
    
    // Ring buffer for time-travel (spec lines 330-333)
    static constexpr size_t SNAPSHOT_RING_SIZE = 100;
    std::array<std::optional<Snapshot>, SNAPSHOT_RING_SIZE> snapshots_;
    size_t snapshot_head_;
    size_t snapshot_tail_;
    uint64_t next_snapshot_id_;
    
    // Timeline position for time-travel
    size_t timeline_position_;
};

} // namespace imz