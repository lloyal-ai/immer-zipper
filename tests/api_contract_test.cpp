// ============================================================================
// API CONTRACT TEST - Verifies the exact API surface of the library
// ============================================================================
// This test uses compile-time concepts to verify that the API matches
// what we document. If this doesn't compile, the API has changed.

#include <zipper/core/zipper.hpp>
#include <zipper/core/history.hpp>
#include <type_traits>
#include <concepts>

// Test node type
struct TestNode {
    int value;
    immer::vector<immer::box<TestNode>> children_;
    
    immer::vector<immer::box<TestNode>> children() const { return children_; }
    TestNode with_children(immer::vector<immer::box<TestNode>> ch) const {
        return TestNode{value, std::move(ch)};
    }
    
    bool operator==(const TestNode& other) const {
        return value == other.value && children_ == other.children_;
    }
};

template<>
struct zipper::NodeModel<TestNode> {
    using handle = immer::box<TestNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(TestNode v) {
        return immer::box<TestNode>{std::move(v)};
    }
};

// ============================================================================
// Core Zipper API Contract
// ============================================================================

template<typename Z>
concept HasNavigationMethods = requires(Z z, size_t idx) {
    // Navigation methods must return the same zipper type
    { z.up() } -> std::same_as<Z>;
    { z.down(idx) } -> std::same_as<Z>;
    { z.left() } -> std::same_as<Z>;
    { z.right() } -> std::same_as<Z>;
    { z.to_root() } -> std::same_as<Z>;  // Convenience method added
};

template<typename Z>
concept HasAccessorMethods = requires(const Z z) {
    // Accessor methods
    { z.focus() } -> std::convertible_to<const typename Z::node_type&>;
    { z.focus_handle() } -> std::same_as<typename Z::handle>;
    { z.root() } -> std::same_as<typename Z::handle>;
    { z.breadcrumbs() };  // Should return breadcrumb container
    { z.depth() } -> std::convertible_to<size_t>;
    { z.state() } -> std::convertible_to<const typename Z::state_type&>;
    // Note: is_root() would be depth() == 0
    // Note: is_leaf() would check focus().children().empty()
};

template<typename Z>
concept HasModificationMethods = requires(Z z, typename Z::handle h, size_t idx) {
    // Modification methods
    { z.insert_child(h) } -> std::same_as<Z>;
    { z.insert_child(idx, h) } -> std::same_as<Z>;
    { z.replace_child(idx, h) } -> std::same_as<Z>;
    { z.remove_child(idx) } -> std::same_as<Z>;
    { z.append_child(h) } -> std::same_as<Z>;  // Convenience method added
};

template<typename Z>
concept HasStateMethods = requires(Z z, typename Z::state_type s) {
    // State management
    { z.state() } -> std::convertible_to<const typename Z::state_type&>;
    { z.with_state(s) } -> std::same_as<Z>;
};

// Methods that should NOT exist (common mistakes)
template<typename Z>
concept DoesNotHaveInvalidMethods = requires(Z z) {
    // These methods do NOT exist and should not compile
    requires !requires { z.index(); };  // No index() method
    requires !requires { z.parent_children_count(); };  // No parent_children_count() method
    requires !requires { z.is_root(); };  // No is_root() method (use depth() == 0)
    requires !requires { z.is_leaf(); };  // No is_leaf() method
    // Note: append_child and to_root ARE NOW valid convenience methods
};

// CRITICAL: Verify removed subscription methods don't exist
template<typename Z>
concept DoesNotHaveRemovedSubscriptionMethods = requires(Z z) {
    // These subscription methods were REMOVED and must NOT exist
    requires !requires { z.subscribe([](auto){}); };  // No subscribe() method
    requires !requires { z.wait_for_change(0, std::chrono::seconds(1)); };  // No wait_for_change()
    requires !requires { z.add_listener([](auto){}); };  // No add_listener()
    requires !requires { z.remove_listener(0); };  // No remove_listener()
};

// Complete Zipper API
template<typename Z>
concept CompleteZipperAPI = 
    HasNavigationMethods<Z> &&
    HasAccessorMethods<Z> &&
    HasModificationMethods<Z> &&
    HasStateMethods<Z> &&
    DoesNotHaveInvalidMethods<Z> &&
    DoesNotHaveRemovedSubscriptionMethods<Z>;

// ============================================================================
// History API Contract
// ============================================================================

template<typename H>
concept HistoryAPI = requires(H h, int v) {  // Use int instead of value_type
    // Construction
    requires std::constructible_from<H, size_t>;  // H(max_size)
    
    // Core operations
    { h.push(v) } -> std::same_as<void>;
    { h.undo() } -> std::convertible_to<std::optional<int>>;
    { h.redo() } -> std::convertible_to<std::optional<int>>;
    { h.current() } -> std::convertible_to<std::optional<int>>;
    
    // State queries
    { h.can_undo() } -> std::convertible_to<bool>;
    { h.can_redo() } -> std::convertible_to<bool>;
    { h.size() } -> std::convertible_to<size_t>;
    
    // Management
    { h.clear() } -> std::same_as<void>;
};

// ============================================================================
// Static Assertions - These MUST compile
// ============================================================================

using TestZipper = zipper::Zipper<TestNode>;

// Core zipper API
static_assert(CompleteZipperAPI<TestZipper>, 
    "Zipper does not satisfy the complete API contract");

// Individual aspects
static_assert(HasNavigationMethods<TestZipper>, 
    "Zipper missing navigation methods");
static_assert(HasAccessorMethods<TestZipper>, 
    "Zipper missing accessor methods");
static_assert(HasModificationMethods<TestZipper>, 
    "Zipper missing modification methods");
static_assert(HasStateMethods<TestZipper>, 
    "Zipper missing state methods");
static_assert(DoesNotHaveInvalidMethods<TestZipper>, 
    "Zipper has methods that should not exist");
static_assert(DoesNotHaveRemovedSubscriptionMethods<TestZipper>,
    "Zipper must not have removed subscription methods");

// History API
using TestHistory = zipper::History<int>;
static_assert(HistoryAPI<TestHistory>, 
    "History does not satisfy the API contract");

// ============================================================================
// Module API Contracts (when enabled)
// ============================================================================

// Concurrency module has been removed - use immer::atom instead
#if 0  // Disabled - concurrency.hpp no longer exists

template<typename CZ>
concept ConcurrentZipperAPI = requires(CZ cz) {
    { cz.read() };  // Returns versioned result
    { cz.update([](auto z) { return z; }) };  // Update with function
};

// Note: ConcurrentZipper class would be defined in concurrency.hpp
// Only test if the type exists
#endif

#ifdef ZIPPER_WITH_TRANSIENTS
#include <zipper/modules/transients.hpp>

template<typename TZ>
concept TransientZipperAPI = requires(TZ tz) {
    { tz.begin_transaction() } -> std::same_as<TZ&>;
    { tz.commit() };  // Returns persistent zipper
    { tz.rollback() } -> std::same_as<TZ&>;
    { tz.in_transaction() } -> std::convertible_to<bool>;
    
    // Note: modify, not modify_focus!
    { tz.modify([](const auto& n) { return n; }) } -> std::same_as<TZ&>;
};

// Note: TransientZipper class would be defined in transients.hpp
// Only test if the type exists
#endif

// ============================================================================
// Runtime Tests - Verify the API actually works
// ============================================================================

#include <cassert>
#include <iostream>

int main() {
    std::cout << "=== API CONTRACT TEST ===" << std::endl;
    
    // Create test tree
    auto leaf = zipper::NodeModel<TestNode>::make(TestNode{2, {}});
    auto root = zipper::NodeModel<TestNode>::make(TestNode{1, {leaf}});
    
    std::cout << "1. Testing navigation methods exist and work..." << std::endl;
    {
        TestZipper z{root};
        
        // These must compile and work
        auto down = z.down(0);
        auto up = down.up();
        auto root_handle = down.root();
        
        // Verify they work correctly
        assert(down.focus().value == 2);
        assert(up.focus().value == 1);
        assert(root_handle->value == 1);
        
        std::cout << "  ✓ Navigation methods work" << std::endl;
    }
    
    std::cout << "2. Testing accessor methods..." << std::endl;
    {
        TestZipper z{root};
        
        // These must compile
        const auto& focus = z.focus();
        auto focus_h = z.focus_handle();
        auto root_handle = z.root();
        auto depth = z.depth();
        const auto& st = z.state();
        
        // Verify they work
        assert(focus.value == 1);
        assert(depth == 0);
        // is_root would be: depth == 0
        // is_leaf would be: focus.children().empty()
        
        std::cout << "  ✓ Accessor methods work" << std::endl;
    }
    
    std::cout << "3. Testing modification methods..." << std::endl;
    {
        TestZipper z{root};
        auto new_child = zipper::NodeModel<TestNode>::make(TestNode{3, {}});
        
        // These must compile
        auto with_child = z.insert_child(new_child);
        auto replaced = z.replace_child(0, new_child);
        auto removed = z.remove_child(0);
        
        // Verify they work
        assert(with_child.focus().children_.size() == 2);
        assert(replaced.focus().children_[0]->value == 3);
        
        std::cout << "  ✓ Modification methods work" << std::endl;
    }
    
    std::cout << "4. Verifying invalid methods don't exist..." << std::endl;
    {
        TestZipper z{root};
        
        // These should NOT compile (verified by concepts above)
        // z.index();  // DOES NOT EXIST
        // z.parent_children_count();  // DOES NOT EXIST
        // z.append_child(leaf);  // DOES NOT EXIST
        // z.to_root();  // DOES NOT EXIST
        // z.is_root();  // DOES NOT EXIST
        // z.is_leaf();  // DOES NOT EXIST
        
        std::cout << "  ✓ Invalid methods correctly absent" << std::endl;
    }
    
    std::cout << "5. Testing History API..." << std::endl;
    {
        zipper::History<int> history(5);
        
        // Test core operations
        history.push(1);
        history.push(2);
        history.push(3);
        
        assert(history.can_undo());
        auto prev = history.undo();
        assert(prev && *prev == 2);
        
        assert(history.can_redo());
        auto next = history.redo();
        assert(next && *next == 3);
        
        assert(history.size() == 3);
        
        std::cout << "  ✓ History API works" << std::endl;
    }
    
    std::cout << "\n=== ALL API CONTRACTS VERIFIED ===" << std::endl;
    std::cout << "The library API matches the documented contract." << std::endl;
    
    return 0;
}