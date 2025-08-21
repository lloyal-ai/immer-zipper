#pragma once

// ============================================================================
// ImmutableImmerZipper: Fully Immutable Zipper Facade (Default)
// ============================================================================
// 
// This facade provides a simple, immutable interface to the zipper:
// - Every operation returns a new instance
// - No shared state between instances
// - Thread-safe by design (immutability)
// - Simple, predictable semantics
//
// Usage:
//   using Z = zipper::ImmutableImmerZipper<MyNode>;
//   auto z = Z::from_root(make_root());
//   z = z.down(0).modify_focus([](auto n){ return n; });
//
// For collaborative/shared semantics, use SharedImmerZipper instead.
// ============================================================================

#include <functional>
#include <optional>
#include <memory>
#include "../core/zipper.hpp"
#include "../core/history.hpp"

namespace zipper {

template<typename T, 
         typename Z = Zipper<T, std::monostate, NodeTraits<T>, std::monostate>>
class ImmutableImmerZipper {
public:
    using node_type = T;
    using zipper_type = Z;
    using handle = typename Z::handle;
    using state_type = typename Z::state_type;
    
private:
    Z zipper_;
    
public:
    // ---- Construction ----
    
    explicit ImmutableImmerZipper(Z z) : zipper_(std::move(z)) {}
    
    static ImmutableImmerZipper from_root(handle root) {
        return ImmutableImmerZipper{Z{std::move(root)}};
    }
    
    // ---- Navigation (always immutable) ----
    
    ImmutableImmerZipper up() const {
        return ImmutableImmerZipper{zipper_.up()};
    }
    
    ImmutableImmerZipper down(std::size_t i = 0) const {
        return ImmutableImmerZipper{zipper_.down(i)};
    }
    
    ImmutableImmerZipper left() const {
        return ImmutableImmerZipper{zipper_.left()};
    }
    
    ImmutableImmerZipper right() const {
        return ImmutableImmerZipper{zipper_.right()};
    }
    
    ImmutableImmerZipper to_root() const {
        auto z = zipper_;
        while (z.depth() > 0) {
            z = z.up();
        }
        return ImmutableImmerZipper{z};
    }
    
    // ---- Modification (always immutable) ----
    
    template<typename Fn>
    ImmutableImmerZipper modify_focus(Fn&& fn) const {
        return ImmutableImmerZipper{zipper_.modify_focus(std::forward<Fn>(fn))};
    }
    
    ImmutableImmerZipper replace_focus(const node_type& node) const {
        return ImmutableImmerZipper{zipper_.modify_focus([&](const node_type&) { return node; })};
    }
    
    // ---- Child Operations ----
    
    ImmutableImmerZipper insert_child(handle child, std::size_t idx = 0) const {
        return ImmutableImmerZipper{zipper_.insert_child(idx, child)};
    }
    
    ImmutableImmerZipper append_child(handle child) const {
        return ImmutableImmerZipper{zipper_.append_child(child)};
    }
    
    ImmutableImmerZipper remove_child(std::size_t idx) const {
        return ImmutableImmerZipper{zipper_.remove_child(idx)};
    }
    
    // ---- Query Methods ----
    
    const node_type& focus() const { return zipper_.focus(); }
    node_type focus_value() const { return zipper_.focus(); }
    handle focus_handle() const { return zipper_.focus_handle(); }
    handle root() const { return zipper_.root(); }
    
    std::size_t depth() const { return zipper_.depth(); }
    bool is_root() const { return zipper_.is_root(); }
    bool is_leaf() const { return zipper_.is_leaf(); }
    bool can_go_up() const { return !zipper_.is_root(); }
    bool can_go_down() const { return !zipper_.is_leaf(); }
    bool can_go_left() const { return zipper_.can_go_left(); }
    bool can_go_right() const { return zipper_.can_go_right(); }
    
    std::size_t num_children() const {
        return zipper_.focus().children().size();
    }
    
    // ---- Conversion Methods ----
    
    // Get the underlying zipper for advanced operations
    const Z& get_zipper() const { return zipper_; }
    
    // Convert to SharedImmerZipper for collaborative editing
    // (Forward declaration - implemented after SharedImmerZipper is defined)
    template<typename SharedType>
    SharedType to_shared() const;
    
    // ---- Equality ----
    
    bool operator==(const ImmutableImmerZipper& other) const {
        // Compare by pointer identity of root and current position
        return root() == other.root() && depth() == other.depth();
    }
    
    bool operator!=(const ImmutableImmerZipper& other) const {
        return !(*this == other);
    }
};

// Type alias for convenience
template<typename T>
using ImmerZipper = ImmutableImmerZipper<T>;

} // namespace zipper