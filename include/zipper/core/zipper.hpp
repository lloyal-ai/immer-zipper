#pragma once

#include "zipper_config.hpp"
#include "concepts.hpp"
#include "breadcrumb.hpp"
#include "traits.hpp"
#include "inlined_vector.hpp"

#include <immer/vector.hpp>
#include <immer/box.hpp>
#include <vector>
#include <cstddef>
#include <cassert>
#include <variant>
#include <algorithm>
#include <functional>
#include <concepts>
#include <optional>

namespace zipper {

#if ZIPPER_WITH_EXPECTED
    #include <expected>
    template<class T>
    using expected = std::expected<T, int>; // placeholder error type
#else
    template<class T> using expected = T;    // compile-time alias; no expected by default
#endif

// Error policy: by default, navigation out of bounds is a no-op.
// If ZIPPER_DEBUG_ASSERTS is on, we assert on OOB indexes in debug builds.
enum class ZipperError { OutOfBounds };

// ============================================================================
// Zipper - Immutable tree navigation with auto-commit
// ============================================================================

template<ZipperNode Node, 
         class State = std::monostate, 
         class Traits = NodeTraits<Node>, 
         class Context = std::monostate>
class Zipper {
public:
    using node_type   = Node;
    using handle      = typename NodeModel<Node>::handle;
    using children_t  = typename NodeModel<Node>::children_type;
    using breadcrumb  = Breadcrumb<Node, Context>;
    using path_type   = InlinedVector<breadcrumb, IMZ_INLINE_PATH_CAP>;
    using state_type  = State;
    using traits_type = Traits;

    // --------- Constructors ---------
    Zipper(handle focus, path_type crumbs, State st = {})
        : focus_(std::move(focus)), crumbs_(std::move(crumbs)), state_(std::move(st)) {}
    
    explicit Zipper(handle root)
        : focus_(std::move(root)), crumbs_{}, state_{} {}

    // --------- Navigation ---------
    
    // Move to parent node - O(1) - ZERO ALLOCATIONS
    Zipper up() const {
        if (crumbs_.empty()) {
            // Return a copy with empty path
            path_type new_crumbs;
            return Zipper{focus_, std::move(new_crumbs), state_};
        }
        const auto& c = crumbs_.back();
        
        // Create new path without last element
        path_type new_crumbs;
        for (size_t i = 0; i < crumbs_.size() - 1; ++i) {
            new_crumbs.push_back(crumbs_[i]);
        }
        
        return Zipper{ c.parent, std::move(new_crumbs), state_ };
    }

    // Navigate to child at index - O(1) - ZERO ALLOCATIONS (for depth < 64)
    Zipper down(std::size_t idx) const {
        const auto& kids = HA::deref(focus_).children();
        if (idx >= kids.size()) {
#if ZIPPER_DEBUG_ASSERTS
            assert(false && "Zipper::down index out of bounds");
#endif
            // Return a copy of this zipper (no-op on out-of-bounds)
            path_type new_crumbs;
            for (const auto& crumb : crumbs_) {
                new_crumbs.push_back(crumb);
            }
            return Zipper{focus_, std::move(new_crumbs), state_};
        }
        
        // Create new path with added breadcrumb
        path_type new_crumbs;
        for (const auto& crumb : crumbs_) {
            new_crumbs.push_back(crumb);
        }
        new_crumbs.push_back(breadcrumb{focus_, idx});
        
        return Zipper{ kids[idx], std::move(new_crumbs), state_ };
    }

    // Move to left sibling - O(1)
    Zipper left() const {
        if (crumbs_.empty()) {
            // Return a copy
            path_type new_crumbs;
            return Zipper{focus_, std::move(new_crumbs), state_};
        }
        const auto& c = crumbs_.back();
        if (c.idx == 0) {
            // Return a copy
            path_type new_crumbs;
            for (const auto& crumb : crumbs_) {
                new_crumbs.push_back(crumb);
            }
            return Zipper{focus_, std::move(new_crumbs), state_};
        }
        return up().down(c.idx - 1);
    }

    // Move to right sibling - O(1)
    Zipper right() const {
        if (crumbs_.empty()) {
            // Return a copy
            path_type new_crumbs;
            return Zipper{focus_, std::move(new_crumbs), state_};
        }
        const auto& c     = crumbs_.back();
        const auto& sibs  = HA::deref(c.parent).children();
        if (c.idx + 1 >= sibs.size()) {
            // Return a copy
            path_type new_crumbs;
            for (const auto& crumb : crumbs_) {
                new_crumbs.push_back(crumb);
            }
            return Zipper{focus_, std::move(new_crumbs), state_};
        }
        return up().down(c.idx + 1);
    }

    // --------- Edits (auto-commit) ---------
    
    // Replace focus node with new value - O(depth)
    // CRITICAL: Rebuild the ancestor chain with an updated focus node value.
    // This is the auto-commit pattern that ensures consistency.
    Zipper with_focus(const Node& nf) const {
        return rebuild_ancestors(HA::make(nf));
    }

    // Replace child at index - O(depth + children.size())
    Zipper replace_child(std::size_t i, const handle& child) const {
        const auto& cur = HA::deref(focus_);
        const auto& kids = cur.children();
        if (i >= kids.size()) {
#if ZIPPER_DEBUG_ASSERTS
            assert(false && "Zipper::replace_child index out of bounds");
#endif
            // Return a copy
            path_type new_crumbs;
            for (const auto& crumb : crumbs_) {
                new_crumbs.push_back(crumb);
            }
            return Zipper{focus_, std::move(new_crumbs), state_};
        }
        auto new_children = kids.set(i, child);
        Node updated = cur.with_children(new_children);
        return with_focus(updated);
    }

    // Insert child at index (O(n)); if i > size, append.
    Zipper insert_child(std::size_t i, const handle& child) const {
        const auto& cur  = HA::deref(focus_);
        auto kids        = cur.children();
        i = (i > kids.size()) ? kids.size() : i;

        // Build new children with element inserted at index i
        auto new_children = kids.take(i);  // Keep first i elements
        new_children = new_children.push_back(child);  // Add new element
        // Add remaining elements
        for (std::size_t k = i; k < kids.size(); ++k) {
            new_children = new_children.push_back(kids[k]);
        }

        Node updated = cur.with_children(new_children);
        return with_focus(updated);
    }
    
    // Convenience: insert at end
    Zipper insert_child(const handle& child) const {
        const auto& cur = HA::deref(focus_);
        auto new_children = cur.children().push_back(child);
        Node updated = cur.with_children(new_children);
        return with_focus(updated);
    }

    // Remove child at index - O(depth + children.size()) (O(n)); no-op if out of bounds.
    Zipper remove_child(std::size_t i) const {
        const auto& cur  = HA::deref(focus_);
        const auto& kids = cur.children();
        if (i >= kids.size()) {
#if ZIPPER_DEBUG_ASSERTS
            assert(false && "Zipper::remove_child index out of bounds");
#endif
            // Return a copy
            path_type new_crumbs;
            for (const auto& crumb : crumbs_) {
                new_crumbs.push_back(crumb);
            }
            return Zipper{focus_, std::move(new_crumbs), state_};
        }
        // Build new children without element at index i
        auto new_children = kids.take(i);  // Keep first i elements
        // Add elements after i
        for (std::size_t k = i + 1; k < kids.size(); ++k) {
            new_children = new_children.push_back(kids[k]);
        }

        Node updated = cur.with_children(new_children);
        return with_focus(updated);
    }

    // Apply function to focus - O(depth) if changed, O(1) if no-op
    template<class Fn>
    Zipper modify_focus(Fn&& f) const { 
        const Node& old_node = HA::deref(focus_);
        Node new_node = std::invoke(std::forward<Fn>(f), old_node);
        
        // Short-circuit if no actual change (structural equality optimization)
        if constexpr (requires { traits_type::has_structural_equality; }) {
            if constexpr (traits_type::has_structural_equality) {
                if (traits_type::structurally_equal(old_node, new_node)) {
                    // NO-OP: return unchanged zipper
                    path_type new_crumbs;
                    for (const auto& crumb : crumbs_) {
                        new_crumbs.push_back(crumb);
                    }
                    return Zipper{focus_, std::move(new_crumbs), state_};
                }
            }
        } else if constexpr (requires (const Node& a, const Node& b) { 
            { a == b } -> std::convertible_to<bool>; 
        }) {
            // Fallback to operator== if available
            if (old_node == new_node) {
                // NO-OP: return unchanged zipper
                path_type new_crumbs;
                for (const auto& crumb : crumbs_) {
                    new_crumbs.push_back(crumb);
                }
                return Zipper{focus_, std::move(new_crumbs), state_};
            }
        }
        
        return with_focus(std::move(new_node));
    }
    
    // Replace focus with new value - O(depth) if changed, O(1) if no-op
    Zipper replace_focus(const Node& new_node) const {
        const Node& old_node = HA::deref(focus_);
        
        // Short-circuit if no actual change
        if constexpr (requires { traits_type::has_structural_equality; }) {
            if constexpr (traits_type::has_structural_equality) {
                if (traits_type::structurally_equal(old_node, new_node)) {
                    // NO-OP
                    path_type new_crumbs;
                    for (const auto& crumb : crumbs_) {
                        new_crumbs.push_back(crumb);
                    }
                    return Zipper{focus_, std::move(new_crumbs), state_};
                }
            }
        } else if constexpr (requires (const Node& a, const Node& b) { 
            { a == b } -> std::convertible_to<bool>; 
        }) {
            if (old_node == new_node) {
                // NO-OP
                path_type new_crumbs;
                for (const auto& crumb : crumbs_) {
                    new_crumbs.push_back(crumb);
                }
                return Zipper{focus_, std::move(new_crumbs), state_};
            }
        }
        
        return with_focus(new_node);
    }

    // --------- State (no rebuild) ---------
    
    // CRITICAL: with_state NEVER triggers rebuild, only updates state
    Zipper with_state(State s) const noexcept {
        // Copy the path since InlinedVector is move-only
        path_type new_crumbs;
        for (const auto& crumb : crumbs_) {
            new_crumbs.push_back(crumb);
        }
        return Zipper{ focus_, std::move(new_crumbs), std::move(s) };
    }

    // --------- Accessors ---------
    
    // Get current focus node - O(1)
    const Node& focus() const noexcept { return HA::deref(focus_); }
    
    // Get focus handle - O(1)
    handle focus_handle() const noexcept { return focus_; }

    // Get root of the tree - O(depth)
    // Returns handle to root, not Node by value (avoids deep copy)
    handle root() const noexcept {
        if (crumbs_.empty()) return focus_;
        return crumbs_.front().parent;
    }

    const State& state() const noexcept { return state_; }
    std::size_t depth() const noexcept { return crumbs_.size(); }

    // Get index path from root to focus - O(depth)
    // Returns vector to avoid lifetime issues with span.
    std::vector<std::size_t> index_path() const {
        std::vector<std::size_t> out;
        out.reserve(crumbs_.size());
        for (const auto& c : crumbs_) {
            out.push_back(c.idx);
        }
        return out;
    }
    
    // Zero-allocation version: write indices to output iterator - O(depth)
    template<class OutputIt>
    void write_index_path(OutputIt out) const {
        for (const auto& c : crumbs_) {
            *out++ = c.idx;
        }
    }
    
    // Access breadcrumbs for advanced use
    // Returns a copy as immer::vector for compatibility
    immer::vector<breadcrumb> breadcrumbs() const { 
        immer::vector<breadcrumb> result;
        for (const auto& crumb : crumbs_) {
            result = result.push_back(crumb);
        }
        return result;
    }
    
    // --------- Convenience Methods (from facades) ---------
    
    // Navigate to root - O(depth)
    Zipper to_root() && {
        while (depth() > 0) {
            *this = up();
        }
        return std::move(*this);
    }
    
    // Append child at end - O(n)
    Zipper append_child(const handle& child) const {
        return insert_child(child);  // insert_child without index appends
    }
    
    // Get number of children - O(1)
    std::size_t num_children() const {
        return focus().children().size();
    }
    
    // Navigation predicates
    bool can_go_up() const { return depth() > 0; }
    bool can_go_down() const { return !focus().children().empty(); }
    
    bool can_go_left() const {
        return !crumbs_.empty() && crumbs_.back().idx > 0;
    }
    
    bool can_go_right() const {
        if (crumbs_.empty()) return false;
        const auto& c = crumbs_.back();
        const auto& sibs = HA::deref(c.parent).children();
        return c.idx + 1 < sibs.size();
    }
    
    // Additional accessors for compatibility
    Node focus_value() const { return focus(); }
    
    // --------- Non-throwing Navigation (try_ methods) ---------
    
    // Try to move down to child at index - returns nullopt if out of bounds
    std::optional<Zipper> try_down(std::size_t idx = 0) const noexcept {
        const auto& kids = HA::deref(focus_).children();
        if (idx >= kids.size()) {
            return std::nullopt;
        }
        
        // Create new path with added breadcrumb
        path_type new_crumbs;
        for (const auto& crumb : crumbs_) {
            new_crumbs.push_back(crumb);
        }
        new_crumbs.push_back(breadcrumb{focus_, idx});
        
        return Zipper{ kids[idx], std::move(new_crumbs), state_ };
    }
    
    // Try to move up - returns nullopt if at root
    std::optional<Zipper> try_up() const noexcept {
        if (crumbs_.empty()) {
            return std::nullopt;
        }
        const auto& c = crumbs_.back();
        
        // Create new path without last element
        path_type new_crumbs;
        for (size_t i = 0; i < crumbs_.size() - 1; ++i) {
            new_crumbs.push_back(crumbs_[i]);
        }
        
        return Zipper{ c.parent, std::move(new_crumbs), state_ };
    }
    
    // Try to move left - returns nullopt if no left sibling
    std::optional<Zipper> try_left() const noexcept {
        if (crumbs_.empty()) return std::nullopt;
        const auto& c = crumbs_.back();
        if (c.idx == 0) return std::nullopt;
        
        // Use try_up and try_down to chain safely
        auto parent = try_up();
        if (!parent) return std::nullopt;
        return parent->try_down(c.idx - 1);
    }
    
    // Try to move right - returns nullopt if no right sibling
    std::optional<Zipper> try_right() const noexcept {
        if (crumbs_.empty()) return std::nullopt;
        const auto& c = crumbs_.back();
        const auto& sibs = HA::deref(c.parent).children();
        if (c.idx + 1 >= sibs.size()) return std::nullopt;
        
        // Use try_up and try_down to chain safely
        auto parent = try_up();
        if (!parent) return std::nullopt;
        return parent->try_down(c.idx + 1);
    }

private:
    using HA = HandleAccess<Node>;

    // CRITICAL AUTO-COMMIT IMPLEMENTATION
    // This rebuilds the ancestor chain to maintain consistency after edits.
    // Based on Pattern 1 from zipper_patterns.md with all production fixes.
    Zipper rebuild_ancestors(handle new_focus) const {
        if (crumbs_.empty()) {
            // Copy path for move-only InlinedVector
            path_type new_crumbs;
            return Zipper{ std::move(new_focus), std::move(new_crumbs), state_ };
        }

        // Rebuild parents bottom-up; rebuild crumbs with new parent handles.
        auto current = std::move(new_focus);
        std::vector<breadcrumb> rebuilt_temp{};
        rebuilt_temp.reserve(crumbs_.size());

        // Iterate from leaf to root (reverse order of crumbs)
        for (auto it = crumbs_.rbegin(); it != crumbs_.rend(); ++it) {
            const auto& c = *it;

            // Get parent node and update its children
            const Node& parent_node = HA::deref(c.parent);
            auto new_children       = parent_node.children().set(c.idx, current);
            Node updated_parent     = parent_node.with_children(new_children);
            auto updated_handle     = HA::make(std::move(updated_parent));

            // Build new breadcrumb with updated parent (we'll reverse later)
            rebuilt_temp.push_back(breadcrumb{ updated_handle, c.idx, c.context });
            current = std::move(updated_handle);
        }
        
        // Reverse to get correct order (root to leaf)
        std::reverse(rebuilt_temp.begin(), rebuilt_temp.end());
        
        // Convert to InlinedVector
        path_type rebuilt;
        for (const auto& crumb : rebuilt_temp) {
            rebuilt.push_back(crumb);
        }

        // CRITICAL: Restore focus by replaying indices from rebuilt root.
        // This ensures we're at the same position after rebuild.
        auto root_h = current;  // This is the new root
        handle focus_h = root_h;
        for (const auto& bc : rebuilt) {
            const auto& kids = HA::deref(focus_h).children();
            if (bc.idx >= kids.size()) break; // Safety guard
            focus_h = kids[bc.idx];
        }
        
        // CRITICAL: Preserve state through rebuild (production fix)
        return Zipper{ std::move(focus_h), std::move(rebuilt), state_ };
    }

    handle      focus_;
    path_type   crumbs_{};
    State       state_{};
};

// ============================================================================
// Type aliases for common use cases
// ============================================================================

template<typename Node>
using SimpleZipper = Zipper<Node>;

template<typename Node, typename State>
using StatefulZipper = Zipper<Node, State>;

} // namespace zipper