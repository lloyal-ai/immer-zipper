#pragma once

#include <immer/vector.hpp>
#include <type_traits>
#include <concepts>

namespace zipper {

// ============================================================================
// NodeModel - Defines handle vs value semantics for nodes
// ============================================================================

// Default NodeModel: value semantics.
// Specialize to change handle (e.g., immer::box<Node>, std::shared_ptr<Node>)
// and/or children container type.
template<class Node>
struct NodeModel {
    using handle        = Node;
    using children_type = immer::vector<handle>;

    // Factory: create a handle from a Node value.
    static handle make(Node v) { return v; }
};

// ============================================================================
// HandleAccess - Generic dereferencing and construction
// ============================================================================

// Helpers to dereference/construct handles in a generic way.
template<class Node>
struct HandleAccess {
    using model  = NodeModel<Node>;
    using handle = typename model::handle;

    static const Node& deref(const handle& h) {
        if constexpr (std::is_same_v<handle, Node>) {
            return h;
        } else {
            return *h; // e.g., immer::box<Node>, shared_ptr<Node>
        }
    }

    static handle make(Node v) {
        // By default rely on NodeModel's factory
        return model::make(std::move(v));
    }
    
    // Pointer equality check that works with any handle type
    static bool pointer_equal(const handle& a, const handle& b) {
        if constexpr (std::is_same_v<handle, Node>) {
            // Value types - compare addresses
            return &a == &b;
        } else if constexpr (std::is_pointer_v<handle>) {
            // Raw pointers
            return a == b;
        } else if constexpr (requires { a.get(); }) {
            // Smart pointers (shared_ptr, immer::box, etc.)
            return a.get() == b.get();
        } else {
            // Fallback to comparing dereferenced addresses
            return &deref(a) == &deref(b);
        }
    }
};

// ============================================================================
// ZipperNode Concept
// ============================================================================

// ZipperNode concept: the node must expose children() and with_children(...)
// Phase 1 update: Allow const& return for zero-allocation navigation
template<class Node>
concept ZipperNode = requires(const Node& n, typename NodeModel<Node>::children_type ch) {
    // Allow both by-value and by-const-ref return (Phase 1 requirement)
    { n.children() } -> std::convertible_to<const typename NodeModel<Node>::children_type&>;
    { n.with_children(ch) } -> std::same_as<Node>;
};

} // namespace zipper