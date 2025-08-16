#pragma once

#include "../core/zipper_config.hpp"

#if ZIPPER_WITH_TRANSIENTS

#include "../core/zipper.hpp"
#include <immer/vector_transient.hpp>
#include <functional>
#include <vector>
#include <variant>

namespace zipper {

// ============================================================================
// Pattern 5: Batch Operations with Transients
// ============================================================================

template<typename Zipper>
class TransientZipper {
public:
    using zipper_type = Zipper;
    using node_type = typename Zipper::node_type;
    using handle = typename Zipper::handle;
    using traits_type = typename Zipper::traits_type;
    using children_type = typename NodeModel<node_type>::children_type;
    
    // Operation types for batch processing
    struct NavigateOp {
        enum Type { Down, Up, Right, Left, ToRoot } type;
        size_t index = 0;  // For Down operation
    };
    
    struct ModifyOp {
        std::function<node_type(const node_type&)> transform;
    };
    
    struct InsertChildOp {
        handle child;
        std::optional<size_t> index;  // nullopt = append
    };
    
    struct RemoveChildOp {
        size_t index;
    };
    
    struct ReplaceChildrenOp {
        children_type new_children;
    };
    
    using Operation = std::variant<
        NavigateOp,
        ModifyOp,
        InsertChildOp,
        RemoveChildOp,
        ReplaceChildrenOp
    >;
    
private:
    Zipper zipper_;
    bool in_transaction_ = false;
    
    // Transient state during batch operations
    struct TransientState {
        // Current focus and its transient children
        node_type transient_focus;
        typename children_type::transient_type transient_children;
        
        // Modified ancestors that need rebuilding
        std::vector<std::pair<handle, typename children_type::transient_type>> transient_ancestors;
        
        // Track if we've made any actual modifications
        bool modified = false;
    };
    
    std::optional<TransientState> transient_;
    
    // Convert persistent children to transient
    typename children_type::transient_type make_transient_children(const children_type& children) {
        return children.transient();
    }
    
    // Apply single operation in transient mode
    void apply_transient_op(const Operation& op) {
        if (!transient_) {
            // Initialize transient state
            transient_ = TransientState{};
            const auto& focus = zipper_.focus();
            transient_->transient_focus = focus;
            transient_->transient_children = make_transient_children(focus.children());
        }
        
        std::visit([this](const auto& specific_op) {
            using T = std::decay_t<decltype(specific_op)>;
            
            if constexpr (std::is_same_v<T, NavigateOp>) {
                // Navigation doesn't modify, but we need to track position
                // This would require converting transient back to persistent temporarily
                // For efficiency, we delay navigation until commit
                flush_transient();
                
                switch (specific_op.type) {
                    case NavigateOp::Down:
                        zipper_ = zipper_.down(specific_op.index);
                        break;
                    case NavigateOp::Up:
                        zipper_ = zipper_.up();
                        break;
                    case NavigateOp::Right:
                        zipper_ = zipper_.right();
                        break;
                    case NavigateOp::Left:
                        zipper_ = zipper_.left();
                        break;
                    case NavigateOp::ToRoot:
                        // Navigate to root by going up until we can't
                        while (zipper_.depth() > 0) {
                            zipper_ = zipper_.up();
                        }
                        break;
                }
                
                // Reinitialize transient at new position
                transient_ = std::nullopt;
                
            } else if constexpr (std::is_same_v<T, ModifyOp>) {
                transient_->transient_focus = specific_op.transform(transient_->transient_focus);
                transient_->modified = true;
                
            } else if constexpr (std::is_same_v<T, InsertChildOp>) {
                if (specific_op.index) {
                    // Insert at specific position
                    auto vec = transient_->transient_children.persistent();
                    auto new_vec = vec.take(*specific_op.index)
                                      .push_back(specific_op.child);
                    // Add remaining elements after index
                    for (size_t i = *specific_op.index; i < vec.size(); ++i) {
                        new_vec = new_vec.push_back(vec[i]);
                    }
                    transient_->transient_children = new_vec.transient();
                } else {
                    // Append
                    transient_->transient_children.push_back(specific_op.child);
                }
                transient_->modified = true;
                
            } else if constexpr (std::is_same_v<T, RemoveChildOp>) {
                auto vec = transient_->transient_children.persistent();
                if (specific_op.index < vec.size()) {
                    auto new_vec = vec.take(specific_op.index);
                    // Add remaining elements after removed index
                    for (size_t i = specific_op.index + 1; i < vec.size(); ++i) {
                        new_vec = new_vec.push_back(vec[i]);
                    }
                    transient_->transient_children = new_vec.transient();
                    transient_->modified = true;
                }
                
            } else if constexpr (std::is_same_v<T, ReplaceChildrenOp>) {
                transient_->transient_children = make_transient_children(specific_op.new_children);
                transient_->modified = true;
            }
        }, op);
    }
    
    // Flush transient state back to persistent
    void flush_transient() {
        if (!transient_ || !transient_->modified) {
            transient_ = std::nullopt;
            return;
        }
        
        // Convert transient children back to persistent
        children_type persistent_children = transient_->transient_children.persistent();
        
        // Create new focus node with updated children
        node_type new_focus = transient_->transient_focus.with_children(persistent_children);
        handle new_handle = NodeModel<node_type>::make(new_focus);
        
        // Update zipper with new focus using with_focus
        zipper_ = zipper_.with_focus(new_focus);
        
        // Clear transient state
        transient_ = std::nullopt;
    }
    
public:
    explicit TransientZipper(const Zipper& z) : zipper_(z) {}
    
    // Start a batch transaction
    TransientZipper& begin_transaction() {
        if (in_transaction_) {
            throw std::runtime_error("Already in transaction");
        }
        in_transaction_ = true;
        transient_ = std::nullopt;
        return *this;
    }
    
    // Commit all batched operations
    Zipper commit() {
        if (!in_transaction_) {
            throw std::runtime_error("Not in transaction");
        }
        
        flush_transient();
        in_transaction_ = false;
        return zipper_;
    }
    
    // Rollback transaction
    TransientZipper& rollback() {
        if (!in_transaction_) {
            throw std::runtime_error("Not in transaction");
        }
        
        transient_ = std::nullopt;
        in_transaction_ = false;
        return *this;
    }
    
    // Batch execute multiple operations
    TransientZipper& batch(const std::vector<Operation>& ops) {
        if (!in_transaction_) {
            begin_transaction();
        }
        
        for (const auto& op : ops) {
            apply_transient_op(op);
        }
        
        return *this;
    }
    
    // Fluent API for batch operations
    TransientZipper& modify(std::function<node_type(const node_type&)> f) {
        if (!in_transaction_) begin_transaction();
        apply_transient_op(ModifyOp{f});
        return *this;
    }
    
    TransientZipper& insert_child(handle child, std::optional<size_t> index = std::nullopt) {
        if (!in_transaction_) begin_transaction();
        apply_transient_op(InsertChildOp{child, index});
        return *this;
    }
    
    TransientZipper& remove_child(size_t index) {
        if (!in_transaction_) begin_transaction();
        apply_transient_op(RemoveChildOp{index});
        return *this;
    }
    
    TransientZipper& replace_children(children_type new_children) {
        if (!in_transaction_) begin_transaction();
        apply_transient_op(ReplaceChildrenOp{new_children});
        return *this;
    }
    
    TransientZipper& navigate_down(size_t index = 0) {
        if (!in_transaction_) begin_transaction();
        apply_transient_op(NavigateOp{NavigateOp::Down, index});
        return *this;
    }
    
    TransientZipper& navigate_up() {
        if (!in_transaction_) begin_transaction();
        apply_transient_op(NavigateOp{NavigateOp::Up});
        return *this;
    }
    
    // High-level batch operations
    
    // Map function over all children
    TransientZipper& map_children(std::function<handle(const handle&)> f) {
        if (!in_transaction_) begin_transaction();
        
        if (!transient_) {
            const auto& focus = zipper_.focus();
            transient_ = TransientState{};
            transient_->transient_focus = focus;
            transient_->transient_children = make_transient_children(focus.children());
        }
        
        // Build new children vector
        typename children_type::transient_type new_children;
        auto current = transient_->transient_children.persistent();
        for (const auto& child : current) {
            new_children.push_back(f(child));
        }
        
        transient_->transient_children = std::move(new_children);
        transient_->modified = true;
        
        return *this;
    }
    
    // Filter children by predicate
    TransientZipper& filter_children(std::function<bool(const handle&)> pred) {
        if (!in_transaction_) begin_transaction();
        
        if (!transient_) {
            const auto& focus = zipper_.focus();
            transient_ = TransientState{};
            transient_->transient_focus = focus;
            transient_->transient_children = make_transient_children(focus.children());
        }
        
        // Build filtered children vector
        typename children_type::transient_type new_children;
        auto current = transient_->transient_children.persistent();
        for (const auto& child : current) {
            if (pred(child)) {
                new_children.push_back(child);
            }
        }
        
        transient_->transient_children = std::move(new_children);
        transient_->modified = true;
        
        return *this;
    }
    
    // Sort children by comparator
    TransientZipper& sort_children(std::function<bool(const handle&, const handle&)> comp) {
        if (!in_transaction_) begin_transaction();
        
        if (!transient_) {
            const auto& focus = zipper_.focus();
            transient_ = TransientState{};
            transient_->transient_focus = focus;
            transient_->transient_children = make_transient_children(focus.children());
        }
        
        // Convert to vector for sorting
        auto current = transient_->transient_children.persistent();
        std::vector<handle> sorted;
        for (const auto& child : current) {
            sorted.push_back(child);
        }
        
        std::sort(sorted.begin(), sorted.end(), comp);
        
        // Build sorted children
        typename children_type::transient_type new_children;
        for (const auto& child : sorted) {
            new_children.push_back(child);
        }
        
        transient_->transient_children = std::move(new_children);
        transient_->modified = true;
        
        return *this;
    }
    
    // Bulk insert multiple children
    TransientZipper& insert_children(const std::vector<handle>& children, std::optional<size_t> start_index = std::nullopt) {
        if (!in_transaction_) begin_transaction();
        
        if (!transient_) {
            const auto& focus = zipper_.focus();
            transient_ = TransientState{};
            transient_->transient_focus = focus;
            transient_->transient_children = make_transient_children(focus.children());
        }
        
        if (start_index) {
            // Insert at specific position
            auto vec = transient_->transient_children.persistent();
            auto new_vec = vec.take(*start_index);
            
            for (const auto& child : children) {
                new_vec = new_vec.push_back(child);
            }
            
            new_vec = new_vec + vec.drop(*start_index);
            transient_->transient_children = new_vec.transient();
        } else {
            // Append all
            for (const auto& child : children) {
                transient_->transient_children.push_back(child);
            }
        }
        
        transient_->modified = true;
        return *this;
    }
    
    // Remove multiple children by indices
    TransientZipper& remove_children(const std::vector<size_t>& indices) {
        if (!in_transaction_) begin_transaction();
        
        if (!transient_) {
            const auto& focus = zipper_.focus();
            transient_ = TransientState{};
            transient_->transient_focus = focus;
            transient_->transient_children = make_transient_children(focus.children());
        }
        
        // Sort indices in descending order to remove from back to front
        std::vector<size_t> sorted_indices = indices;
        std::sort(sorted_indices.rbegin(), sorted_indices.rend());
        
        auto vec = transient_->transient_children.persistent();
        for (size_t idx : sorted_indices) {
            if (idx < vec.size()) {
                vec = vec.take(idx) + vec.drop(idx + 1);
            }
        }
        
        transient_->transient_children = vec.transient();
        transient_->modified = true;
        
        return *this;
    }
    
    // Get current state without committing
    const Zipper& peek() const {
        return zipper_;
    }
    
    // Check if in transaction
    bool in_transaction() const {
        return in_transaction_;
    }
    
    // Check if any modifications made
    bool is_modified() const {
        return transient_ && transient_->modified;
    }
};

// Convenience function to create transient zipper
template<typename Zipper>
TransientZipper<Zipper> make_transient(const Zipper& z) {
    return TransientZipper<Zipper>(z);
}

} // namespace zipper

#endif // ZIPPER_WITH_TRANSIENTS