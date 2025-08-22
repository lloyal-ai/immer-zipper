// ============================================================================
// PERSISTENCE TEST - Verifies new persistence module
// ============================================================================
// Migrated to Catch2 for better test organization and reporting

#include <catch2/catch_test_macros.hpp>
#include <zipper/core/zipper.hpp>
#include <zipper/modules/persistence.hpp>
#include <immer/vector.hpp>
#include <immer/box.hpp>
#include <fstream>
#include <cstdio>

// Test node with actual data
struct TestNode {
    int id;
    int value;
    immer::vector<immer::box<TestNode>> children_;
    std::string metadata;
    
    immer::vector<immer::box<TestNode>> children() const { return children_; }
    TestNode with_children(immer::vector<immer::box<TestNode>> ch) const {
        return TestNode{id, value, std::move(ch), metadata};
    }
    
    bool operator==(const TestNode& other) const {
        return id == other.id && value == other.value && 
               children_ == other.children_ && metadata == other.metadata;
    }
    
    // Cereal serialization
    template<class Archive>
    void serialize(Archive& ar) {
        ar(CEREAL_NVP(id), CEREAL_NVP(value), 
           CEREAL_NVP(children_), CEREAL_NVP(metadata));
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

// Helper to create test tree
immer::box<TestNode> make_test_tree() {
    auto leaf1 = zipper::NodeModel<TestNode>::make(
        TestNode{3, 999, {}, "Important data"});
    auto leaf2 = zipper::NodeModel<TestNode>::make(
        TestNode{4, 777, {}, "More data"});
    auto branch = zipper::NodeModel<TestNode>::make(
        TestNode{2, 555, {leaf1, leaf2}, "Branch node"});
    return zipper::NodeModel<TestNode>::make(
        TestNode{1, 100, {branch}, "Root node"});
}

TEST_CASE("Persistence Module", "[persistence][integration]") {
    
    SECTION("Binary serialization preserves data and position") {
        auto root = make_test_tree();
        
        // Create zipper and navigate to a specific position
        zipper::Zipper<TestNode> original{root};
        original = original.down(0).down(0); // Focus on leaf1 (value=999)
        
        REQUIRE(original.focus().value == 999);
        REQUIRE(original.focus().metadata == "Important data");
        
        // Save to file
        const std::string test_file = "test_persistence.dat";
        zipper::SimplePersistence<zipper::Zipper<TestNode>>::save(
            original, test_file, "test_session_123");
        
        // Load from file
        auto loaded = zipper::SimplePersistence<zipper::Zipper<TestNode>>::load(test_file);
        
        // Verify data is preserved
        CHECK(loaded.focus().value == 999);
        CHECK(loaded.focus().metadata == "Important data");
        CHECK(loaded.focus().id == 3);
        
        // Verify position is preserved
        CHECK(loaded.depth() == 2);
        
        // Verify tree structure is preserved
        auto loaded_root = loaded.to_root();
        CHECK(loaded_root.focus().value == 100);
        CHECK(loaded_root.focus().metadata == "Root node");
        CHECK(loaded_root.num_children() == 1);
        
        // Verify session ID
        auto session_id = zipper::SimplePersistence<zipper::Zipper<TestNode>>::get_session_id(test_file);
        CHECK(session_id == "test_session_123");
        
        // Clean up
        std::remove(test_file.c_str());
    }
    
    SECTION("JSON serialization preserves data and position") {
        auto root = make_test_tree();
        
        // Create zipper and navigate to a specific position
        zipper::Zipper<TestNode> original{root};
        original = original.down(0).down(0); // Focus on leaf1 (value=999)
        
        const std::string json_file = "test_persistence.json";
        zipper::SimplePersistence<zipper::Zipper<TestNode>>::save_json(
            original, json_file, "test_session_json");
        
        auto json_loaded = zipper::SimplePersistence<zipper::Zipper<TestNode>>::load_json(json_file);
        
        CHECK(json_loaded.focus().value == 999);
        CHECK(json_loaded.focus().metadata == "Important data");
        CHECK(json_loaded.depth() == 2);
        
        // Clean up
        std::remove(json_file.c_str());
    }
    
    SECTION("Auto-detect format when loading") {
        auto root = make_test_tree();
        zipper::Zipper<TestNode> original{root};
        original = original.down(0);
        
        // Save in both formats
        const std::string bin_file = "test.bin";
        const std::string json_file = "test.json";
        
        zipper::SimplePersistence<zipper::Zipper<TestNode>>::save(
            original, bin_file, "binary_session");
        zipper::SimplePersistence<zipper::Zipper<TestNode>>::save_json(
            original, json_file, "json_session");
        
        // Load should auto-detect format
        auto bin_loaded = zipper::SimplePersistence<zipper::Zipper<TestNode>>::load(bin_file);
        auto json_loaded = zipper::SimplePersistence<zipper::Zipper<TestNode>>::load(json_file);
        
        CHECK(bin_loaded.focus().value == 555);
        CHECK(json_loaded.focus().value == 555);
        
        // Clean up
        std::remove(bin_file.c_str());
        std::remove(json_file.c_str());
    }
}