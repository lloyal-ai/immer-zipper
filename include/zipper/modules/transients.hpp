#pragma once

// ============================================================================
// TransientZipper v2: Dual Implementation Strategy with Focus Preservation
// ============================================================================
// 
// This implementation fixes the critical flaws in v1:
// 1. SpineTxn now uses anchor remapping to preserve focus position
// 2. LeafPatch children() returns base view only (no allocation)
// 3. Frame-based edit tracking ensures correct rebuilding
//
// Two internal strategies:
// 1. LeafPatchImpl: Ultra-light overlay for append-only operations (hot path)
// 2. SpineTxnImpl: Full navigation with spine tracking and anchor remapping
//
// Automatically promotes from LeafPatch to SpineTxn when navigation is needed.
// ============================================================================

#include "../core/zipper_config.hpp"
#include "../core/zipper.hpp"
#include "../core/concepts.hpp"
#include "../core/breadcrumb.hpp"
#include <immer/vector_transient.hpp>
#include <immer/detail/util.hpp>
#include <functional>
#include <vector>
#include <variant>
#include <optional>
#include <memory>
#include <stdexcept>

namespace zipper {

// ============================================================================
// Utility functions for container-agnostic operations
// ============================================================================
namespace util {

// Generic append that works with both mutable and persistent vectors
// persistent-style: push_back returns Children
template<class Children, class Handle>
requires requires(Children c, Handle h) {
    { c.push_back(std::move(h)) } -> std::same_as<Children>;
}
auto append_child(Children ch, Handle h) {
    return ch.push_back(std::move(h));
}

// std::vector-style: push_back returns void
template<class Children, class Handle>
requires requires(Children c, Handle h) {
    { c.push_back(std::move(h)) } -> std::same_as<void>;
}
auto append_child(Children ch, Handle h) {
    ch.push_back(std::move(h));
    return ch;
}

// Generic set_child that works with both mutable and persistent containers
template<class Children, class Handle>
auto set_child(Children ch, std::size_t i, Handle h)
    -> decltype(ch.set(i, std::move(h))) { 
    // immer::vector style - returns new vector with structural sharing
    return ch.set(i, std::move(h)); 
}

template<class Children, class Handle>
auto set_child(Children ch, std::size_t i, Handle h)
    -> decltype(ch[i] = std::move(h), ch) {
    // std::vector style - modifies copy and returns it (no sharing)
    ch[i] = std::move(h);
    return ch;
}

} // namespace util

// ============================================================================
// Forward declarations
// ============================================================================
namespace detail {
    template<typename Zipper> class LeafPatchImpl;
    template<typename Zipper> class SpineTxnImpl;
}

// ============================================================================
// TransientZipper v2: Dual Implementation Strategy
// ============================================================================
// 
// INVARIANT: commit() returns zipper at the same logical focus position
// - "Same logical focus" = node reachable by replaying path of child-indices
// - If edits insert/remove siblings before the anchor, indices are adjusted
// - The focused node after commit is the (possibly modified) node at that path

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
        SpineTxn     // Full navigation support with anchor remapping
    };
    
private:
    // Dual implementation strategy
    using impl_variant = std::variant<
        detail::LeafPatchImpl<Zipper>,
        detail::SpineTxnImpl<Zipper>
    >;
    
    Mode mode_;
    impl_variant impl_;
    Zipper base_;  // Store by value to prevent dangling references
    bool in_transaction_ = false;
    size_t promotion_count_ = 0;  // For testing single-promotion invariant
    
    // Auto-promote to SpineTxn when navigation needed
    void ensure_spine_txn() {
        if (std::holds_alternative<detail::LeafPatchImpl<Zipper>>(impl_)) {
            auto& leaf = std::get<detail::LeafPatchImpl<Zipper>>(impl_);
            impl_ = detail::SpineTxnImpl<Zipper>{base_, leaf.steal_edits()};
            promotion_count_++;
        }
    }
    
public:
    // Construction - takes Zipper by const ref
    explicit TransientZipper(const Zipper& z, Mode mode = Mode::LeafPatch) noexcept
        : base_(z), mode_(mode), 
          impl_(mode == Mode::LeafPatch 
                ? impl_variant(detail::LeafPatchImpl<Zipper>{z})
                : impl_variant(detail::SpineTxnImpl<Zipper>{z})) {
    }
    
    // Transaction management
    TransientZipper& begin_transaction() {
        if (in_transaction_) {
            throw std::logic_error("Already in transaction");
        }
        in_transaction_ = true;
        return *this;
    }
    
    [[nodiscard]] Zipper commit() {
        if (!in_transaction_) {
            throw std::logic_error("Not in transaction");
        }
        
        // CRITICAL: commit() returns zipper at transaction's current focus position
        Zipper result = std::visit([](auto& impl) {
            return impl.commit();
        }, impl_);
        
        in_transaction_ = false;
        return result;
    }
    
    TransientZipper& rollback() noexcept {
        std::visit([](auto& impl) {
            impl.rollback();
        }, impl_);
        in_transaction_ = false;
        return *this;
    }
    
    // Navigation (auto-promotes to SpineTxn)
    TransientZipper& down(size_t idx = 0) {
        ensure_spine_txn();
        std::get<detail::SpineTxnImpl<Zipper>>(impl_).down(idx);
        return *this;
    }
    
    TransientZipper& up() {
        ensure_spine_txn();
        std::get<detail::SpineTxnImpl<Zipper>>(impl_).up();
        return *this;
    }
    
    TransientZipper& left() {
        ensure_spine_txn();
        std::get<detail::SpineTxnImpl<Zipper>>(impl_).left();
        return *this;
    }
    
    TransientZipper& right() {
        ensure_spine_txn();
        std::get<detail::SpineTxnImpl<Zipper>>(impl_).right();
        return *this;
    }
    
    // Modifications (work in both modes)
    TransientZipper& modify_focus(std::function<node_type(const node_type&)> f) {
        std::visit([&f](auto& impl) {
            impl.modify_focus(f);
        }, impl_);
        return *this;
    }
    
    TransientZipper& append_child(const handle& child) {
        std::visit([&child](auto& impl) {
            impl.append_child(child);
        }, impl_);
        return *this;
    }
    
    TransientZipper& insert_child(const handle& child, std::optional<size_t> idx = std::nullopt) {
        if (idx.has_value()) {
            ensure_spine_txn();  // Positional insert needs SpineTxn
        }
        std::visit([&child, &idx](auto& impl) {
            impl.insert_child(child, idx);
        }, impl_);
        return *this;
    }
    
    TransientZipper& remove_child(size_t idx) {
        ensure_spine_txn();  // Removal needs SpineTxn
        std::get<detail::SpineTxnImpl<Zipper>>(impl_).remove_child(idx);
        return *this;
    }
    
    // Bulk operations (SpineTxn only)
    TransientZipper& map_children(std::function<handle(const handle&)> f) {
        ensure_spine_txn();
        std::get<detail::SpineTxnImpl<Zipper>>(impl_).map_children(f);
        return *this;
    }
    
    TransientZipper& filter_children(std::function<bool(const handle&)> pred) {
        ensure_spine_txn();
        std::get<detail::SpineTxnImpl<Zipper>>(impl_).filter_children(pred);
        return *this;
    }
    
    // Read operations
    [[nodiscard]] node_type focus() const {
        return std::visit([](const auto& impl) { return impl.focus(); }, impl_);
    }
    
    [[nodiscard]] const children_type& children() const {
        return std::visit([](const auto& impl) -> const children_type& { 
            return impl.children(); 
        }, impl_);
    }
    
    // State queries
    [[nodiscard]] bool in_transaction() const noexcept { return in_transaction_; }
    
    [[nodiscard]] bool is_modified() const noexcept {
        return std::visit([](const auto& impl) { return impl.is_dirty(); }, impl_);
    }
    
    [[nodiscard]] Mode current_mode() const noexcept {
        return std::holds_alternative<detail::LeafPatchImpl<Zipper>>(impl_) 
            ? Mode::LeafPatch 
            : Mode::SpineTxn;
    }
    
    [[nodiscard]] size_t promotion_count() const noexcept { return promotion_count_; }
    
    // Peek at underlying zipper (for compatibility)
    [[nodiscard]] Zipper peek() const {
        return std::visit([](const auto& impl) { return impl.preview_commit(); }, impl_);
    }
};

// Helper factory
template<typename Z>
TransientZipper<Z> make_transient(const Z& z) {
    return TransientZipper<Z>{z};
}

// ============================================================================
// Implementation Details
// ============================================================================
namespace detail {

// ========================================================================
// LeafPatch mode: lightweight overlay for append-only operations
// ========================================================================
template<typename Zipper>
class LeafPatchImpl {
public:
    using node_type = typename Zipper::node_type;
    using handle = typename Zipper::handle;
    using children_type = typename NodeModel<node_type>::children_type;
    
    // Edits that can be stolen during promotion
    struct Edits {
        std::optional<node_type> modified_focus;
        std::vector<handle> appended_children;
    };
    
private:
    Zipper base_;
    std::optional<node_type> modified_focus_;
    std::vector<handle> appended_children_;
    bool dirty_ = false;
    
public:
    explicit LeafPatchImpl(const Zipper& z) : base_(z) {}
    
    Zipper commit() {
        if (!dirty_) return base_;
        
        // Build new focus with modifications
        node_type new_focus = modified_focus_.value_or(base_.focus());
        
        // Add appended children
        auto children = new_focus.children();
        for (const auto& child : appended_children_) {
            children = util::append_child(std::move(children), child);
        }
        
        // Single rebuild via with_focus - preserves logical focus position
        return base_.with_focus(new_focus.with_children(children));
    }
    
    void rollback() {
        modified_focus_.reset();
        appended_children_.clear();
        dirty_ = false;
    }
    
    void modify_focus(std::function<node_type(const node_type&)> f) {
        modified_focus_ = f(modified_focus_.value_or(base_.focus()));
        dirty_ = true;
    }
    
    void append_child(const handle& child) {
        appended_children_.push_back(child);
        dirty_ = true;
    }
    
    void insert_child(const handle& child, std::optional<std::size_t> idx) {
        if (!idx) {
            append_child(child);
        } else {
            // Positional insert requires promotion to SpineTxn
            throw std::runtime_error("Positional insert requires SpineTxn mode");
        }
    }
    
    void remove_child(std::size_t) {
        throw std::runtime_error("Remove requires SpineTxn mode");
    }
    
    node_type focus() const {
        if (modified_focus_) return *modified_focus_;
        return base_.focus();
    }
    
    // CRITICAL: Returns base view only - appended children not included
    // This is intentional write-only semantics for performance
    const children_type& children() const {
        return base_.focus().children();  // Base view only, no allocation
    }
    
    bool is_dirty() const { return dirty_; }
    
    Zipper preview_commit() const {
        return const_cast<LeafPatchImpl*>(this)->commit();
    }
    
    // For promotion to SpineTxn
    Edits steal_edits() {
        return Edits{
            std::move(modified_focus_),
            std::move(appended_children_)
        };
    }
};

// ========================================================================
// SpineTxn mode: full navigation with transient modifications
// ========================================================================
template<typename Zipper>
class SpineTxnImpl {
public:
    using node_type = typename Zipper::node_type;
    using handle = typename Zipper::handle;
    using children_type = typename NodeModel<node_type>::children_type;
    using HA = HandleAccess<node_type>;
    
    // Frame to track edits at each level during navigation
    struct Frame {
        // Store parent and index directly since our Breadcrumb has different structure
        handle parent;
        std::size_t index;
        std::optional<node_type> modified_focus;  // value edits for this frame's node
        std::optional<children_type> modified_children;  // children edits for this node
    };
    
private:
    Zipper base_;
    Zipper current_;  // Current position during navigation
    std::optional<node_type> modified_focus_;  // Edits at current position
    std::optional<children_type> modified_children_;  // Children edits at current position
    std::vector<Frame> frames_;  // Accumulated edits along the spine
    bool dirty_ = false;
    
    // Flush current node's staged edits into a frame before navigation
    void flush_current_into_frame() {
        if (!modified_focus_ && !modified_children_) return;
        
        // Build crumb for current_ relative to its parent
        if (current_.depth() == 0) {
            // Root: no parent
            frames_.push_back(Frame{
                handle{}, 0,
                std::move(modified_focus_),
                std::move(modified_children_)
            });
        } else {
            // Non-root: get parent handle and our index
            auto parent = current_.up();
            // Get index from breadcrumbs
            auto crumbs = current_.breadcrumbs();
            std::size_t idx = crumbs.empty() ? 0 : crumbs.back().idx;
            frames_.push_back(Frame{
                parent.focus_handle(), idx,
                std::move(modified_focus_),
                std::move(modified_children_)
            });
        }
        
        modified_focus_.reset();
        modified_children_.reset();
        dirty_ = true;
    }
    
public:
    explicit SpineTxnImpl(const Zipper& z) : base_(z), current_(z) {}
    
    // Promotion constructor: accept edits from LeafPatch
    template<typename Edits>
    SpineTxnImpl(const Zipper& z, Edits&& edits) : base_(z), current_(z) {
        // Apply edits from LeafPatch immediately to current_
        if (edits.modified_focus || !edits.appended_children.empty()) {
            // Build the modified node
            auto new_focus = edits.modified_focus.value_or(current_.focus());
            
            if (!edits.appended_children.empty()) {
                auto children = new_focus.children();
                for (const auto& child : edits.appended_children) {
                    children = util::append_child(std::move(children), child);
                }
                new_focus = new_focus.with_children(std::move(children));
            }
            
            // Update current_ to have the modified node
            // This ensures navigation works with the appended children
            current_ = current_.with_focus(new_focus);
            dirty_ = true;
            
            // Don't store in modified_focus_/modified_children_ since they're already in current_
        }
    }
    
    Zipper commit() {
        if (!dirty_) return current_;
        flush_current_into_frame(); // make sure current node's edits are framed

        using N = node_type;
        using H = handle;
        using C = children_type;

        // Equality on handles via HandleAccess
        auto hequal = [](const H& a, const H& b) {
            return HandleAccess<N>::pointer_equal(a, b);
        };

        // Find the most recent frame for (parent,index), or for root (parent == {}).
        auto find_frame = [this, &hequal](const H& parent, std::size_t index, bool is_root) -> const Frame* {
            for (auto it = frames_.rbegin(); it != frames_.rend(); ++it) {
                if (is_root) {
                    if (it->parent == H{}) return &*it;
                } else {
                    if (hequal(it->parent, parent) && it->index == index) return &*it;
                }
            }
            return nullptr;
        };

        // Apply a frame to a base node (value + children), returning the edited value
        auto apply_frame = [](const N& base, const Frame* f) -> N {
            N n = f && f->modified_focus ? *f->modified_focus : base;
            if (f && f->modified_children) n = n.with_children(*f->modified_children);
            return n;
        };

        // Replace a specific child-handle inside a children container. If not found, append.
        auto replace_child_handle = [&](C ch, const H& old_child, H new_child) -> C {
            std::size_t pos = ch.size();
            for (std::size_t i = 0; i < ch.size(); ++i) {
                if (hequal(ch[i], old_child)) { pos = i; break; }
            }
            if (pos < ch.size()) {
                return util::set_child(std::move(ch), pos, std::move(new_child));
            } else {
                // Anchor child not found (e.g., parent transformed children heavily) — best effort
                return util::append_child(std::move(ch), std::move(new_child));
            }
        };

        // 1) Snapshot the path from current focus up to root (old handles + original indices).
        struct Anchor { H parent; std::size_t index; H old_child; };
        std::vector<Anchor> path; path.reserve(current_.depth());
        Zipper t = current_;
        while (t.depth() > 0) {
            auto p = t.up();
            auto t_crumbs = t.breadcrumbs();
            std::size_t t_idx = t_crumbs.empty() ? 0 : t_crumbs.back().idx;
            path.push_back(Anchor{ p.focus_handle(), t_idx, t.focus_handle() });
            t = p;
        }
        const H root_old = t.focus_handle();

        // 2) Trivial case: focus is root — just apply the root frame and return.
        if (path.empty()) {
            const Frame* fr = find_frame(H{}, 0, /*root*/true);
            N root_final = apply_frame(HandleAccess<N>::deref(root_old), fr);
            return Zipper{ NodeModel<N>::make(root_final) };
        }

        // 3) Rebuild the leaf (current focus) first.
        const Anchor& a0 = path[0];
        const Frame* fr_leaf = find_frame(a0.parent, a0.index, /*root*/false);
        N leaf_final = apply_frame(HandleAccess<N>::deref(a0.old_child), fr_leaf);
        H h_child = NodeModel<N>::make(leaf_final);  // This bubbles upward as the rebuilt child at each level.

        // 4) Walk upward to root, rebuilding each ancestor and tracking the *adjusted* indices.
        std::vector<std::size_t> adjusted; adjusted.reserve(path.size());
        for (std::size_t i = 0; i < path.size(); ++i) {
            // Identify the parent node for this level.
            const bool parent_is_root = (i + 1 == path.size());
            const H& parent_handle_old = parent_is_root ? root_old : path[i + 1].old_child;

            const Frame* fr_parent = parent_is_root
                ? find_frame(H{}, 0, /*root*/true)
                : find_frame(path[i + 1].parent, path[i + 1].index, /*root*/false);

            const N& parent_base = HandleAccess<N>::deref(parent_handle_old);
            C children = fr_parent && fr_parent->modified_children
                       ? *fr_parent->modified_children
                       : parent_base.children();

            // Replace the old child handle with the rebuilt child handle.
            children = replace_child_handle(std::move(children), path[i].old_child, h_child);

            // Apply any value edit to the parent, then set final children.
            N parent_val = fr_parent && fr_parent->modified_focus ? *fr_parent->modified_focus : parent_base;
            N parent_final = parent_val.with_children(std::move(children));
            H h_parent = NodeModel<N>::make(parent_final);

            // Figure out the *actual* index of the rebuilt child within the new parent (for replay).
            const C& final_children = HandleAccess<N>::deref(h_parent).children();
            std::size_t pos = 0;
            for (; pos < final_children.size(); ++pos) if (hequal(final_children[pos], h_child)) break;
            if (pos >= final_children.size()) pos = path[i].index; // Best-effort fallback
            adjusted.push_back(pos);

            // Bubble up: the just-built parent becomes "the child" for the next iteration.
            h_child = std::move(h_parent);
        }

        // 5) Build a zipper at the new root and walk back down using the adjusted indices.
        Zipper result{ h_child }; // h_child now holds the rebuilt root
        for (std::size_t j = adjusted.size(); j-- > 0; ) {
            result = result.down(adjusted[j]);
        }
        return result;
    }
    
    void rollback() {
        current_ = base_;
        modified_focus_.reset();
        modified_children_.reset();
        frames_.clear();
        dirty_ = false;
    }
    
    // Navigation (moves current position)
    void down(std::size_t idx) {
        flush_current_into_frame();
        current_ = current_.down(idx);
    }
    
    void up() {
        flush_current_into_frame();
        current_ = current_.up();
    }
    
    void left() {
        flush_current_into_frame();
        current_ = current_.left();
    }
    
    void right() {
        flush_current_into_frame();
        current_ = current_.right();
    }
    
    // Modifications
    void modify_focus(std::function<node_type(const node_type&)> f) {
        modified_focus_ = f(modified_focus_.value_or(current_.focus()));
        dirty_ = true;
    }
    
    void append_child(const handle& child) {
        if (!modified_children_) {
            modified_children_ = current_.focus().children();
        }
        *modified_children_ = util::append_child(std::move(*modified_children_), child);
        dirty_ = true;
    }
    
    void insert_child(const handle& child, std::optional<std::size_t> idx) {
        if (!modified_children_) {
            modified_children_ = current_.focus().children();
        }
        
        if (!idx || *idx >= modified_children_->size()) {
            *modified_children_ = util::append_child(std::move(*modified_children_), child);
        } else {
            // Build new children with insertion
            auto new_children = children_type{};
            for (size_t i = 0; i < *idx; ++i) {
                new_children = util::append_child(std::move(new_children), (*modified_children_)[i]);
            }
            new_children = util::append_child(std::move(new_children), child);
            for (size_t i = *idx; i < modified_children_->size(); ++i) {
                new_children = util::append_child(std::move(new_children), (*modified_children_)[i]);
            }
            *modified_children_ = new_children;
        }
        dirty_ = true;
    }
    
    void remove_child(std::size_t idx) {
        if (!modified_children_) {
            modified_children_ = current_.focus().children();
        }
        
        if (idx < modified_children_->size()) {
            auto new_children = children_type{};
            for (size_t i = 0; i < idx; ++i) {
                new_children = util::append_child(std::move(new_children), (*modified_children_)[i]);
            }
            for (size_t i = idx + 1; i < modified_children_->size(); ++i) {
                new_children = util::append_child(std::move(new_children), (*modified_children_)[i]);
            }
            *modified_children_ = new_children;
            dirty_ = true;
        }
    }
    
    void map_children(std::function<handle(const handle&)> f) {
        if (!modified_children_) {
            modified_children_ = current_.focus().children();
        }
        
        auto new_children = children_type{};
        for (const auto& child : *modified_children_) {
            new_children = util::append_child(std::move(new_children), f(child));
        }
        *modified_children_ = new_children;
        dirty_ = true;
    }
    
    void filter_children(std::function<bool(const handle&)> pred) {
        if (!modified_children_) {
            modified_children_ = current_.focus().children();
        }
        
        auto new_children = children_type{};
        for (const auto& child : *modified_children_) {
            if (pred(child)) {
                new_children = util::append_child(std::move(new_children), child);
            }
        }
        *modified_children_ = new_children;
        dirty_ = true;
    }
    
    const node_type& focus() const {
        if (modified_focus_) return *modified_focus_;
        return current_.focus();
    }
    
    const children_type& children() const {
        if (modified_children_) return *modified_children_;
        return current_.focus().children();
    }
    
    bool is_dirty() const { return dirty_; }
    
    Zipper preview_commit() const {
        return const_cast<SpineTxnImpl*>(this)->commit();
    }
};

} // namespace detail

} // namespace zipper