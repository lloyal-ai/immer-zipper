#include <zipper/core/zipper.hpp>
#include <zipper/modules/persistence.hpp>
#include <immer/vector.hpp>
#include <immer/box.hpp>
#include <cassert>
#include <iostream>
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

int main() {
    std::cout << "Testing new persistence module..." << std::endl;
    
    // Create test tree with meaningful data
    auto leaf1 = zipper::NodeModel<TestNode>::make(
        TestNode{3, 999, {}, "Important data"});
    auto leaf2 = zipper::NodeModel<TestNode>::make(
        TestNode{4, 777, {}, "More data"});
    auto branch = zipper::NodeModel<TestNode>::make(
        TestNode{2, 555, {leaf1, leaf2}, "Branch node"});
    auto root = zipper::NodeModel<TestNode>::make(
        TestNode{1, 100, {branch}, "Root node"});
    
    // Create zipper and navigate to a specific position
    zipper::Zipper<TestNode> original{root};
    original = original.down(0).down(0); // Focus on leaf1 (value=999)
    
    std::cout << "Original focus value: " << original.focus().value << std::endl;
    std::cout << "Original focus metadata: " << original.focus().metadata << std::endl;
    assert(original.focus().value == 999);
    assert(original.focus().metadata == "Important data");
    
    // Save to file
    const std::string test_file = "test_persistence.dat";
    zipper::SimplePersistence<zipper::Zipper<TestNode>>::save(
        original, test_file, "test_session_123");
    
    std::cout << "Saved to " << test_file << std::endl;
    
    // Load from file
    auto loaded = zipper::SimplePersistence<zipper::Zipper<TestNode>>::load(test_file);
    
    std::cout << "Loaded focus value: " << loaded.focus().value << std::endl;
    std::cout << "Loaded focus metadata: " << loaded.focus().metadata << std::endl;
    
    // Verify data is preserved
    assert(loaded.focus().value == 999);
    assert(loaded.focus().metadata == "Important data");
    assert(loaded.focus().id == 3);
    
    // Verify position is preserved
    assert(loaded.depth() == 2);
    
    // Verify tree structure is preserved
    auto loaded_root = loaded.to_root();
    assert(loaded_root.focus().value == 100);
    assert(loaded_root.focus().metadata == "Root node");
    assert(loaded_root.num_children() == 1);
    
    // Test JSON serialization too
    const std::string json_file = "test_persistence.json";
    zipper::SimplePersistence<zipper::Zipper<TestNode>>::save_json(
        original, json_file, "test_session_json");
    
    auto json_loaded = zipper::SimplePersistence<zipper::Zipper<TestNode>>::load_json(json_file);
    assert(json_loaded.focus().value == 999);
    assert(json_loaded.focus().metadata == "Important data");
    
    // Verify session ID
    auto session_id = zipper::SimplePersistence<zipper::Zipper<TestNode>>::get_session_id(test_file);
    assert(session_id == "test_session_123");
    
    // Clean up
    std::remove(test_file.c_str());
    std::remove(json_file.c_str());
    
    std::cout << "\n✅ ALL PERSISTENCE TESTS PASSED!" << std::endl;
    std::cout << "Node data (value=999, metadata='Important data') was correctly preserved!" << std::endl;
    
    return 0;
}