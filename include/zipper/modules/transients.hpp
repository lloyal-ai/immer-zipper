#pragma once

#include "../core/zipper_config.hpp"
#include "../core/zipper.hpp"
#include "../core/concepts.hpp"
#include <immer/vector_transient.hpp>
#include <immer/detail/util.hpp>
#include <functional>
#include <vector>
#include <variant>
#include <optional>
#include <memory>

namespace zipper {

// ============================================================================
// TransientZipper v2: Dual Implementation Strategy
// ============================================================================
// 
// This implementation fixes the critical flaw in v1 where flush_transient()
// was called on every navigation, defeating the purpose of transients.
//
// Two internal strategies:
// 1. LeafPatchImpl: Ultra-light overlay for append-only operations (hot path)
// 2. SpineTxnImpl: Full navigation with spine tracking (boundary walking)
//
// Automatically promotes from LeafPatch to SpineTxn when navigation is needed.
// ============================================================================

template<typename Zipper>
class TransientZipper {
public:
    using zipper_type = Zipper;
    using node_type = typename Zipper::node_type;
    using handle = typename Zipper::handle;
    using traits_type = typename Zipper::traits_type;
    using children_type = typename NodeModel<node_type>::children_type;
    
    enum class Mode {
        LeafPatch,   // Lightweight overlay for hot path
        SpineTxn     // Full navigation support
    };
    
private:
    // Forward declarations of internal implementations
    class LeafPatchImpl;
    class SpineTxnImpl;
    
    // ========================================================================
    // LeafPatchImpl: Ultra-lightweight overlay for micro-beam hot path
    // ========================================================================
    class LeafPatchImpl {
    private:
        Zipper base_zipper_;
        std::vector<handle> appended_children_;  // Appended tokens
        std::optional<node_type> modified_focus_;  // Modified focus node
        bool dirty_ = false;
        
    public:
        explicit LeafPatchImpl(const Zipper& z) 
            : base_zipper_(z) {}
        
        // O(1) append - no rebuild, just record
        void append_child(const handle& child) {
            appended_children_.push_back(child);
            dirty_ = true;
        }
        
        // O(1) modify - just store the modification
        void modify_focus(std::function<node_type(const node_type&)> f) {
            if (modified_focus_) {
                modified_focus_ = f(*modified_focus_);
            } else {
                modified_focus_ = f(base_zipper_.focus());
            }
            dirty_ = true;
        }
        
        // Insert at specific position
        void insert_child(const handle& child, std::optional<size_t> index) {
            if (!index) {
                append_child(child);
            } else {
                // For insert at position, we need to promote to SpineTxn
                throw std::runtime_error("Insert at position requires SpineTxn mode");
            }
        }
        
        // Remove child - requires SpineTxn
        void remove_child(size_t) {
            throw std::runtime_error("Remove requires SpineTxn mode");
        }
        
        // Virtual view of focus for validators
        node_type focus() const {
            if (modified_focus_) {
                return *modified_focus_;
            }
            return base_zipper_.focus();
        }
        
        // Virtual view of children for validators (lazy concatenation)
        children_type children() const {
            auto base_children = focus().children();
            if (appended_children_.empty()) {
                return base_children;
            }
            
            // Build concatenated view
            auto result = base_children;
            for (const auto& child : appended_children_) {
                result = result.push_back(child);
            }
            return result;
        }
        
        // Check if modified
        bool is_dirty() const {
            return dirty_;
        }
        
        // Commit - single rebuild for winner
        Zipper commit() {
            if (!dirty_) {
                return base_zipper_;
            }
            
            // Build new children with appended tokens
            auto new_children = base_zipper_.focus().children();
            for (const auto& child : appended_children_) {
                new_children = new_children.push_back(child);
            }
            
            // Apply focus modification if any
            node_type new_focus;
            if (modified_focus_) {
                new_focus = modified_focus_->with_children(new_children);
            } else {
                new_focus = base_zipper_.focus().with_children(new_children);
            }
            
            // Single rebuild via with_focus
            return base_zipper_.with_focus(new_focus);
        }
        
        // Rollback - just discard changes
        void rollback() {
            appended_children_.clear();
            modified_focus_.reset();
            dirty_ = false;
        }
        
        // Get base zipper for promotion
        const Zipper& base() const { return base_zipper_; }
        const std::vector<handle>& appended() const { return appended_children_; }
        const std::optional<node_type>& modified() const { return modified_focus_; }
    };
    
    // ========================================================================
    // SpineTxnImpl: Full transactional navigation with spine tracking
    // ========================================================================
    class SpineTxnImpl {
    private:
        using HA = HandleAccess<node_type>;
        
        struct Frame {
            size_t index_in_parent;
            node_type node;
            typename children_type::transient_type children_transient;
            bool dirty = false;
        };
        
        Zipper root_snapshot_;
        std::vector<Frame> spine_;  // Path from root to focus
        size_t focus_depth_ = 0;
        
        // Build initial spine from zipper
        void build_spine(const Zipper& z) {
            // Get path from root to current position
            std::vector<size_t> path;
            Zipper current = z;
            
            // Walk up to root, recording path
            while (current.depth() > 0) {
                auto parent = current.up();
                // Find index of current in parent's children
                size_t idx = 0;
                for (const auto& child : parent.focus().children()) {
                    // Compare handles directly - they should have equality operators
                    if (child == current.focus_handle()) {
                        break;
                    }
                    idx++;
                }
                path.push_back(idx);
                current = parent;
            }
            
            // Build spine from root down
            root_snapshot_ = Zipper{current.root()};
            current = root_snapshot_;
            
            // Root frame
            spine_.push_back(Frame{
                0,
                current.focus(),
                current.focus().children().transient(),
                false
            });
            
            // Walk down the path in reverse
            for (auto it = path.rbegin(); it != path.rend(); ++it) {
                size_t idx = *it;
                if (idx < spine_.back().children_transient.size()) {
                    auto child_handle = spine_.back().children_transient[idx];
                    spine_.push_back(Frame{
                        idx,
                        HA::deref(child_handle),
                        HA::deref(child_handle).children().transient(),
                        false
                    });
                    focus_depth_++;
                }
            }
        }
        
    public:
        explicit SpineTxnImpl(const Zipper& z) 
            : root_snapshot_(z) {
            build_spine(z);
        }
        
        // Constructor for promotion from LeafPatch
        SpineTxnImpl(const Zipper& base, 
                     const std::vector<handle>& appended,
                     const std::optional<node_type>& modified) 
            : root_snapshot_(base) {
            build_spine(base);
            
            // Apply LeafPatch modifications to current frame
            if (!spine_.empty()) {
                auto& current = spine_[focus_depth_];
                
                // Apply focus modification
                if (modified) {
                    current.node = *modified;
                    current.dirty = true;
                }
                
                // Append children
                for (const auto& child : appended) {
                    current.children_transient.push_back(child);
                    current.dirty = true;
                }
            }
        }
        
        // Navigation WITHOUT rebuild - this is the key fix!
        void down(size_t idx) {
            if (focus_depth_ >= spine_.size()) {
                throw std::out_of_range("Already at leaf");
            }
            
            auto& current = spine_[focus_depth_];
            if (idx >= current.children_transient.size()) {
                throw std::out_of_range("Child index out of bounds");
            }
            
            // If we're going deeper than we've been, add new frame
            if (focus_depth_ + 1 >= spine_.size()) {
                auto child_handle = current.children_transient[idx];
                spine_.push_back(Frame{
                    idx,
                    HA::deref(child_handle),
                    HA::deref(child_handle).children().transient(),
                    false
                });
            }
            
            focus_depth_++;
        }
        
        void up() {
            if (focus_depth_ > 0) {
                focus_depth_--;
            }
        }
        
        void left() {
            if (focus_depth_ == 0) return;
            
            auto& parent = spine_[focus_depth_ - 1];
            auto& current = spine_[focus_depth_];
            
            if (current.index_in_parent > 0) {
                size_t new_idx = current.index_in_parent - 1;
                auto sibling = parent.children_transient[new_idx];
                
                // Replace current frame with sibling
                current = Frame{
                    new_idx,
                    HA::deref(sibling),
                    HA::deref(sibling).children().transient(),
                    false
                };
            }
        }
        
        void right() {
            if (focus_depth_ == 0) return;
            
            auto& parent = spine_[focus_depth_ - 1];
            auto& current = spine_[focus_depth_];
            
            if (current.index_in_parent + 1 < parent.children_transient.size()) {
                size_t new_idx = current.index_in_parent + 1;
                auto sibling = parent.children_transient[new_idx];
                
                // Replace current frame with sibling
                current = Frame{
                    new_idx,
                    HA::deref(sibling),
                    HA::deref(sibling).children().transient(),
                    false
                };
            }
        }
        
        // Modifications mark frame as dirty
        void modify_focus(std::function<node_type(const node_type&)> f) {
            auto& current = spine_[focus_depth_];
            current.node = f(current.node);
            current.dirty = true;
        }
        
        void append_child(const handle& child) {
            auto& current = spine_[focus_depth_];
            current.children_transient.push_back(child);
            current.dirty = true;
        }
        
        void insert_child(const handle& child, std::optional<size_t> index) {
            auto& current = spine_[focus_depth_];
            
            if (!index || *index >= current.children_transient.size()) {
                current.children_transient.push_back(child);
            } else {
                // Insert at position - need to rebuild transient
                auto vec = current.children_transient.persistent();
                auto new_vec = vec.take(*index)
                                  .push_back(child);
                for (size_t i = *index; i < vec.size(); ++i) {
                    new_vec = new_vec.push_back(vec[i]);
                }
                current.children_transient = new_vec.transient();
            }
            current.dirty = true;
        }
        
        void remove_child(size_t idx) {
            auto& current = spine_[focus_depth_];
            
            if (idx < current.children_transient.size()) {
                auto vec = current.children_transient.persistent();
                auto new_vec = vec.take(idx);
                for (size_t i = idx + 1; i < vec.size(); ++i) {
                    new_vec = new_vec.push_back(vec[i]);
                }
                current.children_transient = new_vec.transient();
                current.dirty = true;
            }
        }
        
        // Get current focus
        node_type focus() const {
            if (focus_depth_ < spine_.size()) {
                return spine_[focus_depth_].node;
            }
            return node_type{};
        }
        
        // Get current children
        children_type children() const {
            if (focus_depth_ < spine_.size()) {
                // Need to use non-const transient to call persistent()
                auto& frame = const_cast<Frame&>(spine_[focus_depth_]);
                return frame.children_transient.persistent();
            }
            return children_type{};
        }
        
        // Single bottom-up rebuild on commit - THE MAGIC!
        Zipper commit() {
            // No-op elision: if nothing is dirty, return the original
            if (!is_dirty()) {
                return root_snapshot_;
            }
            
            // Walk spine bottom to top, rebuilding only dirty frames
            std::optional<handle> rebuilt_child;
            
            for (int i = spine_.size() - 1; i >= 0; --i) {
                if (!spine_[i].dirty && !rebuilt_child.has_value()) {
                    continue;  // Skip clean frames with no dirty children
                }
                
                // Update child reference if we rebuilt a child
                if (rebuilt_child.has_value() && i < static_cast<int>(spine_.size()) - 1) {
                    spine_[i].children_transient.set(
                        spine_[i + 1].index_in_parent,
                        *rebuilt_child
                    );
                }
                
                // Rebuild this frame
                auto new_node = spine_[i].node.with_children(
                    spine_[i].children_transient.persistent()
                );
                rebuilt_child = NodeModel<node_type>::make(new_node);
                
                if (i == 0) {
                    // Root level - create final zipper at focus position
                    Zipper result{*rebuilt_child};
                    
                    // Navigate to focus position
                    for (size_t d = 1; d <= focus_depth_; ++d) {
                        result = result.down(spine_[d].index_in_parent);
                    }
                    
                    return result;
                }
            }
            
            return root_snapshot_;  // No changes
        }
        
        // Rollback changes
        void rollback() {
            // Rebuild spine from root snapshot
            spine_.clear();
            focus_depth_ = 0;
            build_spine(root_snapshot_);
        }
        
        bool is_dirty() const {
            for (const auto& frame : spine_) {
                if (frame.dirty) return true;
            }
            return false;
        }
        
        // Getter for root snapshot (needed for peek())
        const Zipper& get_root_snapshot() const {
            return root_snapshot_;
        }
    };
    
    // ========================================================================
    // TransientZipper implementation
    // ========================================================================
    
    Mode mode_;
    std::variant<LeafPatchImpl, SpineTxnImpl> impl_;
    bool in_transaction_ = false;
    
    // Promote from LeafPatch to SpineTxn when navigation is needed
    void promote_to_spine_txn() {
        if (mode_ == Mode::LeafPatch) {
            auto& leaf = std::get<LeafPatchImpl>(impl_);
            impl_ = SpineTxnImpl(leaf.base(), leaf.appended(), leaf.modified());
            mode_ = Mode::SpineTxn;
        }
    }
    
public:
    explicit TransientZipper(const Zipper& z, Mode mode = Mode::LeafPatch)
        : mode_(mode), 
          impl_(mode == Mode::LeafPatch 
                ? std::variant<LeafPatchImpl, SpineTxnImpl>(LeafPatchImpl(z))
                : std::variant<LeafPatchImpl, SpineTxnImpl>(SpineTxnImpl(z))) {
    }
    
    // Transaction management
    TransientZipper& begin_transaction() {
        if (in_transaction_) {
            throw std::runtime_error("Already in transaction");
        }
        in_transaction_ = true;
        return *this;
    }
    
    Zipper commit() {
        if (!in_transaction_) {
            throw std::runtime_error("Not in transaction");
        }
        
        in_transaction_ = false;
        return std::visit([](auto& impl) { return impl.commit(); }, impl_);
    }
    
    TransientZipper& rollback() {
        if (!in_transaction_) {
            throw std::runtime_error("Not in transaction");
        }
        
        std::visit([](auto& impl) { impl.rollback(); }, impl_);
        in_transaction_ = false;
        return *this;
    }
    
    // Navigation operations (auto-promote to SpineTxn)
    TransientZipper& down(size_t idx = 0) {
        if (!in_transaction_) begin_transaction();
        
        if (mode_ == Mode::LeafPatch) {
            promote_to_spine_txn();
        }
        std::get<SpineTxnImpl>(impl_).down(idx);
        return *this;
    }
    
    TransientZipper& up() {
        if (!in_transaction_) begin_transaction();
        
        if (mode_ == Mode::LeafPatch) {
            promote_to_spine_txn();
        }
        std::get<SpineTxnImpl>(impl_).up();
        return *this;
    }
    
    TransientZipper& left() {
        if (!in_transaction_) begin_transaction();
        
        if (mode_ == Mode::LeafPatch) {
            promote_to_spine_txn();
        }
        std::get<SpineTxnImpl>(impl_).left();
        return *this;
    }
    
    TransientZipper& right() {
        if (!in_transaction_) begin_transaction();
        
        if (mode_ == Mode::LeafPatch) {
            promote_to_spine_txn();
        }
        std::get<SpineTxnImpl>(impl_).right();
        return *this;
    }
    
    // Modification operations (work in both modes)
    TransientZipper& modify(std::function<node_type(const node_type&)> f) {
        if (!in_transaction_) begin_transaction();
        
        std::visit([&](auto& impl) { impl.modify_focus(f); }, impl_);
        return *this;
    }
    
    TransientZipper& append_child(const handle& child) {
        if (!in_transaction_) begin_transaction();
        
        std::visit([&](auto& impl) { impl.append_child(child); }, impl_);
        return *this;
    }
    
    TransientZipper& insert_child(const handle& child, std::optional<size_t> index = std::nullopt) {
        if (!in_transaction_) begin_transaction();
        
        // Insert at position may require promotion
        if (index && mode_ == Mode::LeafPatch) {
            promote_to_spine_txn();
        }
        
        std::visit([&](auto& impl) { impl.insert_child(child, index); }, impl_);
        return *this;
    }
    
    TransientZipper& remove_child(size_t index) {
        if (!in_transaction_) begin_transaction();
        
        // Remove requires SpineTxn
        if (mode_ == Mode::LeafPatch) {
            promote_to_spine_txn();
        }
        
        std::get<SpineTxnImpl>(impl_).remove_child(index);
        return *this;
    }
    
    // Bulk operations
    TransientZipper& map_children(std::function<handle(const handle&)> f) {
        if (!in_transaction_) begin_transaction();
        
        // This requires SpineTxn for full children access
        if (mode_ == Mode::LeafPatch) {
            promote_to_spine_txn();
        }
        
        auto& spine = std::get<SpineTxnImpl>(impl_);
        auto children = spine.children();
        
        // Clear and rebuild children
        for (size_t i = 0; i < children.size(); ++i) {
            spine.remove_child(0);  // Always remove first (shifting indices)
        }
        
        for (const auto& child : children) {
            spine.append_child(f(child));
        }
        
        return *this;
    }
    
    TransientZipper& filter_children(std::function<bool(const handle&)> pred) {
        if (!in_transaction_) begin_transaction();
        
        // This requires SpineTxn
        if (mode_ == Mode::LeafPatch) {
            promote_to_spine_txn();
        }
        
        auto& spine = std::get<SpineTxnImpl>(impl_);
        auto children = spine.children();
        
        // Clear and rebuild with filtered children
        for (size_t i = 0; i < children.size(); ++i) {
            spine.remove_child(0);
        }
        
        for (const auto& child : children) {
            if (pred(child)) {
                spine.append_child(child);
            }
        }
        
        return *this;
    }
    
    // Navigation aliases for compatibility
    TransientZipper& navigate_down(size_t idx = 0) { return down(idx); }
    TransientZipper& navigate_up() { return up(); }
    
    // Read operations
    node_type focus() const {
        return std::visit([](const auto& impl) { return impl.focus(); }, impl_);
    }
    
    children_type children() const {
        return std::visit([](const auto& impl) { return impl.children(); }, impl_);
    }
    
    // State queries
    bool in_transaction() const { return in_transaction_; }
    
    bool is_modified() const {
        return std::visit([](const auto& impl) { return impl.is_dirty(); }, impl_);
    }
    
    Mode current_mode() const { return mode_; }
    
    // Peek at underlying zipper (for compatibility)
    Zipper peek() const {
        if (mode_ == Mode::LeafPatch) {
            return std::get<LeafPatchImpl>(impl_).base();
        } else {
            // For SpineTxn, return the root snapshot without committing
            // This gives a view of the base state before modifications
            const auto& spine = std::get<SpineTxnImpl>(impl_);
            return spine.get_root_snapshot();
        }
    }
};

// Convenience function to create transient zipper
template<typename Zipper>
TransientZipper<Zipper> make_transient(const Zipper& z) {
    return TransientZipper<Zipper>(z);
}

} // namespace zipper