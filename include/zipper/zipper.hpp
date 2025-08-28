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
#include <immer/map.hpp>
#include <immer/heap/malloc_heap.hpp>
#include <immer/heap/heap_policy.hpp>
#include <immer/memory_policy.hpp>
#include <optional>
#include <string>
#include <chrono>
#include <array>
#include <absl/container/inlined_vector.h>

#include "core/inlined_vector.hpp"
#include "core/breadcrumb.hpp"

namespace imz {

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
 * Core Zipper type - Sprint 0 scaffolding
 * Full implementation in subsequent sprints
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
        overlay_->child_edits = overlay_->child_edits.push_back({TransientOverlay::Edit::Insert, idx, h});
        return *this;
    }
    
    Zipper& remove_child(size_t idx) {
        begin_overlay();
        overlay_->child_edits = overlay_->child_edits.push_back({TransientOverlay::Edit::Remove, idx, handle{}});
        return *this;
    }
    
    Zipper& append_child(handle h) {
        begin_overlay();
        overlay_->child_edits = overlay_->child_edits.push_back({TransientOverlay::Edit::Append, 0, h});
        return *this;
    }
    
    // Sprint 1: Commit implementation
    Zipper& commit();
    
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
    };
    immer::map<std::string, Branch, HotPathMP> branches_;
    std::string current_branch_;
    
    // Snapshots - differential with structural sharing (spec lines 316-328)
    struct Snapshot {
        uint64_t id;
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
    
    // Ring buffer for time-travel (spec lines 330-333)
    static constexpr size_t SNAPSHOT_RING_SIZE = 100;
    std::array<std::optional<Snapshot>, SNAPSHOT_RING_SIZE> snapshots_;
    size_t snapshot_head_;
    size_t snapshot_tail_;
    uint64_t next_snapshot_id_;
    
    // Timeline position for time-travel
    size_t timeline_position_;
    
    // Sprint 1: Helper methods for commit
    using EditLog = immer::flex_vector<typename TransientOverlay::Edit, HotPathMP>;
    static children_type apply_edits(children_type kids, const EditLog& edits);
    handle rebuild_ancestors(handle new_focus) const;
};

// Sprint 1: Commit implementation
template<typename Node>
Zipper<Node>& Zipper<Node>::commit() {
    if (!overlay_) return *this;  // Nothing to commit
    
    // Step 1: Compute new focus node using box::update()
    auto base = focus_;
    auto new_focus = base.update([&](const Node& f) {
        Node nf = overlay_->modified_focus ? *overlay_->modified_focus : f;
        nf.children = apply_edits(nf.children, overlay_->child_edits);
        return nf;
    });
    
    // Step 2: Rebuild spine to root (only spine nodes copied)
    auto new_root = rebuild_ancestors(new_focus);
    
    // Step 3: Update state atomically
    root_ = new_root;
    focus_ = new_focus;
    path_.clear();  // Focus moves to root after commit (Sprint 1 simplification)
    overlay_.reset();
    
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
    
    // Walk path from leaf to root (reverse iteration)
    for (std::size_t d = path_.size(); d-- > 0; ) {
        const auto& crumb = path_[d];
        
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

} // namespace imz