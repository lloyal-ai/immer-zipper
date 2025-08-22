// ============================================================================
// API CONTRACT TEST - Verifies the exact API surface of the library
// ============================================================================
// Migrated to Catch2 for better test organization and reporting

#include <catch2/catch_test_macros.hpp>
#include <zipper/core/zipper.hpp>
#include <zipper/core/history.hpp>
#include <type_traits>
#include <concepts>
#include <chrono>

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
// Core Zipper API Contract Concepts
// ============================================================================

template<typename Z>
concept HasNavigationMethods = requires(Z z, size_t idx) {
    { z.up() } -> std::same_as<Z>;
    { z.down(idx) } -> std::same_as<Z>;
    { z.left() } -> std::same_as<Z>;
    { z.right() } -> std::same_as<Z>;
    { z.to_root() } -> std::same_as<Z>;
};

template<typename Z>
concept HasAccessorMethods = requires(const Z z) {
    { z.focus() } -> std::convertible_to<const typename Z::node_type&>;
    { z.focus_handle() } -> std::same_as<typename Z::handle>;
    { z.root() } -> std::same_as<typename Z::handle>;
    { z.breadcrumbs() };
    { z.depth() } -> std::convertible_to<size_t>;
    { z.state() } -> std::convertible_to<const typename Z::state_type&>;
};

template<typename Z>
concept HasModificationMethods = requires(Z z, typename Z::handle h, size_t idx) {
    { z.insert_child(h) } -> std::same_as<Z>;
    { z.insert_child(idx, h) } -> std::same_as<Z>;
    { z.replace_child(idx, h) } -> std::same_as<Z>;
    { z.remove_child(idx) } -> std::same_as<Z>;
    { z.append_child(h) } -> std::same_as<Z>;
};

template<typename Z>
concept HasStateMethods = requires(Z z, typename Z::state_type s) {
    { z.state() } -> std::convertible_to<const typename Z::state_type&>;
    { z.with_state(s) } -> std::same_as<Z>;
};

template<typename Z>
concept HasTryNavigationMethods = requires(Z z, size_t idx) {
    { z.try_up() } -> std::convertible_to<std::optional<Z>>;
    { z.try_down(idx) } -> std::convertible_to<std::optional<Z>>;
    { z.try_left() } -> std::convertible_to<std::optional<Z>>;
    { z.try_right() } -> std::convertible_to<std::optional<Z>>;
};

template<typename Z>
concept HasConvenienceMethods = requires(const Z z) {
    { z.can_go_up() } -> std::convertible_to<bool>;
    { z.can_go_down() } -> std::convertible_to<bool>;
    { z.can_go_left() } -> std::convertible_to<bool>;
    { z.can_go_right() } -> std::convertible_to<bool>;
    { z.num_children() } -> std::convertible_to<size_t>;
    { z.index_path() } -> std::convertible_to<std::vector<size_t>>;
};

template<typename Z>
concept CompleteZipperAPI = 
    HasNavigationMethods<Z> &&
    HasAccessorMethods<Z> &&
    HasModificationMethods<Z> &&
    HasStateMethods<Z> &&
    HasTryNavigationMethods<Z> &&
    HasConvenienceMethods<Z>;

// ============================================================================
// Test Cases
// ============================================================================

TEST_CASE("API Contract: Core Zipper satisfies all concepts", "[api][contract]") {
    using Z = zipper::Zipper<TestNode>;
    
    SECTION("Navigation methods exist") {
        STATIC_REQUIRE(HasNavigationMethods<Z>);
    }
    
    SECTION("Accessor methods exist") {
        STATIC_REQUIRE(HasAccessorMethods<Z>);
    }
    
    SECTION("Modification methods exist") {
        STATIC_REQUIRE(HasModificationMethods<Z>);
    }
    
    SECTION("State methods exist") {
        STATIC_REQUIRE(HasStateMethods<Z>);
    }
    
    SECTION("Try navigation methods exist") {
        STATIC_REQUIRE(HasTryNavigationMethods<Z>);
    }
    
    SECTION("Convenience methods exist") {
        STATIC_REQUIRE(HasConvenienceMethods<Z>);
    }
    
    SECTION("Complete API is satisfied") {
        STATIC_REQUIRE(CompleteZipperAPI<Z>);
    }
}

TEST_CASE("API Contract: Method return types", "[api][contract]") {
    using Z = zipper::Zipper<TestNode>;
    
    // Create a test tree
    auto leaf1 = zipper::NodeModel<TestNode>::make(TestNode{1, {}});
    auto leaf2 = zipper::NodeModel<TestNode>::make(TestNode{2, {}});
    auto branch = zipper::NodeModel<TestNode>::make(TestNode{3, {leaf1, leaf2}});
    auto root = zipper::NodeModel<TestNode>::make(TestNode{4, {branch}});
    
    Z zipper{root};
    
    SECTION("Navigation returns same type") {
        auto z1 = zipper.down(0);
        REQUIRE(std::is_same_v<decltype(z1), Z>);
        
        auto z2 = z1.up();
        REQUIRE(std::is_same_v<decltype(z2), Z>);
    }
    
    SECTION("Modifications return same type") {
        auto new_child = zipper::NodeModel<TestNode>::make(TestNode{5, {}});
        auto z1 = zipper.append_child(new_child);
        REQUIRE(std::is_same_v<decltype(z1), Z>);
    }
    
    SECTION("Try navigation returns optional") {
        auto maybe_down = zipper.try_down(0);
        REQUIRE(std::is_same_v<decltype(maybe_down), std::optional<Z>>);
        REQUIRE(maybe_down.has_value());
        
        auto maybe_invalid = zipper.try_down(999);
        REQUIRE(!maybe_invalid.has_value());
    }
}

TEST_CASE("API Contract: History module", "[api][contract][history]") {
    using Z = zipper::Zipper<TestNode>;
    using H = zipper::History<Z>;
    
    SECTION("History has expected methods") {
        auto root = zipper::NodeModel<TestNode>::make(TestNode{1, {}});
        Z zipper{root};
        H history(10);
        
        // Push two states to enable undo
        history.push(zipper);
        auto modified = zipper.modify_focus([](const TestNode& n) {
            return TestNode{n.value * 2, n.children_};
        });
        history.push(modified);
        
        REQUIRE(history.can_undo());
        REQUIRE(!history.can_redo());
        
        auto prev = history.undo();
        REQUIRE(prev.has_value());
        REQUIRE(prev->focus().value == 1); // Back to original
        
        REQUIRE(history.can_redo());
        auto next = history.redo();
        REQUIRE(next.has_value());
        REQUIRE(next->focus().value == 2); // Forward to modified
        
        history.clear();
        REQUIRE(!history.can_undo());
    }
}

TEST_CASE("API Contract: Functional behavior", "[api][contract][functional]") {
    using Z = zipper::Zipper<TestNode>;
    
    auto leaf = zipper::NodeModel<TestNode>::make(TestNode{1, {}});
    auto root = zipper::NodeModel<TestNode>::make(TestNode{2, {leaf}});
    
    Z z1{root};
    Z z2 = z1.down(0);
    
    SECTION("Navigation is immutable") {
        // z1 should not be modified by navigation
        REQUIRE(z1.depth() == 0);
        REQUIRE(z2.depth() == 1);
        REQUIRE(z1.focus().value == 2);
        REQUIRE(z2.focus().value == 1);
    }
    
    SECTION("Modifications create new zippers") {
        auto new_child = zipper::NodeModel<TestNode>::make(TestNode{3, {}});
        Z z3 = z1.append_child(new_child);
        
        REQUIRE(z1.num_children() == 1);  // Original unchanged
        REQUIRE(z3.num_children() == 2);  // New has added child
    }
}

// ============================================================================
// Performance and edge cases (converted from assertions to REQUIRE)
// ============================================================================

TEST_CASE("API Contract: Performance characteristics", "[api][contract][performance]") {
    using Z = zipper::Zipper<TestNode>;
    
    SECTION("Deep tree navigation is O(1) per step") {
        // Build a deep tree
        auto current = zipper::NodeModel<TestNode>::make(TestNode{0, {}});
        for (int i = 1; i < 100; ++i) {
            current = zipper::NodeModel<TestNode>::make(TestNode{i, {current}});
        }
        
        Z zipper{current};
        
        // Navigate down should be fast even at depth
        auto start = std::chrono::high_resolution_clock::now();
        for (int i = 0; i < 50; ++i) {
            zipper = zipper.down(0);
        }
        auto end = std::chrono::high_resolution_clock::now();
        
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        // Each navigation should be sub-microsecond on average
        REQUIRE(duration.count() < 100); // 100µs for 50 navigations = 2µs each
    }
}

TEST_CASE("API Contract: Edge cases", "[api][contract][edge]") {
    using Z = zipper::Zipper<TestNode>;
    
    SECTION("Empty tree behavior") {
        auto empty = zipper::NodeModel<TestNode>::make(TestNode{0, {}});
        Z zipper{empty};
        
        REQUIRE(zipper.num_children() == 0);
        REQUIRE(!zipper.can_go_down());
        REQUIRE(!zipper.can_go_left());
        REQUIRE(!zipper.can_go_right());
        REQUIRE(!zipper.can_go_up());
        
        // Navigation should be no-op
        auto z2 = zipper.down(0);
        REQUIRE(z2.depth() == 0);  // Stayed at root
    }
    
    SECTION("Out of bounds navigation") {
        auto leaf = zipper::NodeModel<TestNode>::make(TestNode{1, {}});
        auto root = zipper::NodeModel<TestNode>::make(TestNode{2, {leaf}});
        Z zipper{root};
        
        // Out of bounds should be no-op
        auto z2 = zipper.down(999);
        REQUIRE(z2.depth() == 0);  // Stayed at root
        
        // Try navigation should return empty
        auto maybe = zipper.try_down(999);
        REQUIRE(!maybe.has_value());
    }
}