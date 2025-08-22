// ============================================================================
// MICROBEAM PERFORMANCE TEST - For Calibrate integration
// ============================================================================
// Migrated to Catch2 for better test organization and reporting

#include <catch2/catch_test_macros.hpp>
#include <zipper/zipper.hpp>
#include <zipper/modules/transients.hpp>
#include <chrono>

struct BeamNode {
    int timestamp;
    double intensity;
    immer::vector<immer::box<BeamNode>> children_;
    
    immer::vector<immer::box<BeamNode>> children() const { return children_; }
    BeamNode with_children(immer::vector<immer::box<BeamNode>> ch) const {
        return BeamNode{timestamp, intensity, std::move(ch)};
    }
    
    bool operator==(const BeamNode& other) const {
        return timestamp == other.timestamp && 
               intensity == other.intensity && 
               children_ == other.children_;
    }
};

namespace zipper {
template<>
struct NodeModel<BeamNode> {
    using handle = immer::box<BeamNode>;
    using children_type = immer::vector<handle>;
    
    static handle make(BeamNode v) {
        return immer::box<BeamNode>{std::move(v)};
    }
};
}

TEST_CASE("Microbeam Performance for Calibrate", "[performance][calibrate]") {
    using Z = zipper::Zipper<BeamNode>;
    using TZ = zipper::TransientZipper<Z>;
    
    SECTION("Rapid beam updates with transients") {
        // Create initial beam tree
        auto root = zipper::NodeModel<BeamNode>::make(BeamNode{0, 1.0, {}});
        
        // Add initial beam paths
        for (int i = 0; i < 10; ++i) {
            auto child = zipper::NodeModel<BeamNode>::make(BeamNode{i, 0.5, {}});
            root = zipper::NodeModel<BeamNode>::make(
                BeamNode{0, 1.0, root->children_.push_back(child)});
        }
        
        Z zipper{root};
        TZ transient{zipper};
        
        // Simulate rapid beam intensity updates
        auto start = std::chrono::high_resolution_clock::now();
        
        transient.begin_transaction();
        for (int i = 0; i < 1000; ++i) {
            transient.modify([i](const BeamNode& n) {
                return BeamNode{n.timestamp, n.intensity + 0.001 * i, n.children_};
            });
        }
        auto result = transient.commit();
        
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        
        // Should handle 1000 updates very quickly
        CHECK(duration.count() < 10000); // < 10ms
        CHECK(result.focus().intensity > 1.0);
    }
    
    SECTION("Beam path navigation performance") {
        // Build a beam path tree
        auto current = zipper::NodeModel<BeamNode>::make(BeamNode{0, 1.0, {}});
        
        // Create branching beam paths
        for (int level = 1; level < 5; ++level) {
            immer::vector<immer::box<BeamNode>> children;
            for (int branch = 0; branch < 3; ++branch) {
                auto child = zipper::NodeModel<BeamNode>::make(
                    BeamNode{level * 10 + branch, 0.8 / level, {current}});
                children = children.push_back(child);
            }
            current = zipper::NodeModel<BeamNode>::make(
                BeamNode{level * 10, 1.0 / level, children});
        }
        
        Z zipper{current};
        
        // Navigate through beam paths
        auto start = std::chrono::high_resolution_clock::now();
        
        int visits = 0;
        std::function<void(Z)> traverse = [&](Z z) {
            visits++;
            if (z.num_children() > 0) {
                for (size_t i = 0; i < z.num_children(); ++i) {
                    traverse(z.down(i));
                }
            }
        };
        
        traverse(zipper);
        
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        
        // Tree traversal should be efficient
        CHECK(visits > 10);
        CHECK(duration.count() < 5000); // < 5ms for full traversal
    }
    
    SECTION("Beam calibration updates") {
        // Simulate calibration adjustments
        auto root = zipper::NodeModel<BeamNode>::make(BeamNode{0, 1.0, {}});
        Z zipper{root};
        
        // Add calibration points
        auto start = std::chrono::high_resolution_clock::now();
        
        for (int i = 0; i < 100; ++i) {
            auto calibration_point = zipper::NodeModel<BeamNode>::make(
                BeamNode{i, 0.95 + 0.001 * i, {}});
            zipper = zipper.append_child(calibration_point);
        }
        
        // Apply calibration factor to all points
        for (size_t i = 0; i < zipper.num_children(); ++i) {
            zipper = zipper.down(i).modify_focus([](const BeamNode& n) {
                return BeamNode{n.timestamp, n.intensity * 1.05, n.children_};
            }).up();
        }
        
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        
        // Calibration updates should be fast
        CHECK(duration.count() < 10000); // < 10ms
        CHECK(zipper.num_children() == 100);
    }
}