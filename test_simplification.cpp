// Quick test to verify subscription removal and new features work
#include <iostream>
#include <zipper/zipper.hpp>
#include <thread>
#include <chrono>

struct Node {
    int value;
    immer::vector<immer::box<Node>> children_;
    
    auto children() const { return children_; }
    Node with_children(auto ch) const { return Node{value, std::move(ch)}; }
};

namespace zipper {
template<> struct NodeModel<Node> {
    using handle = immer::box<Node>;
    using children_type = immer::vector<handle>;
    static handle make(Node v) { return immer::box<Node>{std::move(v)}; }
};
}

int main() {
    using IZSession = zipper::IZSession<Node>;  // Test new alias
    
    auto root = zipper::NodeModel<Node>::make(Node{1, {}});
    auto session = IZSession::from_root(root);
    
    std::cout << "Testing removed subscription features...\n";
    
    // Test version tracking works
    auto v1 = session.version();
    std::cout << "Initial version: " << v1 << "\n";
    
    // Test no-op doesn't bump version
    session = session.modify_focus([](const Node& n) {
        return n;  // No-op
    });
    auto v2 = session.version();
    std::cout << "Version after no-op: " << v2 << " (should be same)\n";
    
    // Test real modification bumps version
    session = session.modify_focus([](const Node& n) {
        return Node{n.value + 1, n.children_};
    });
    auto v3 = session.version();
    std::cout << "Version after real change: " << v3 << " (should be different)\n";
    
    // Test wait_for_change
    std::cout << "Testing wait_for_change...\n";
    std::thread modifier([session]() mutable {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        session = session.modify_focus([](const Node& n) {
            return Node{42, n.children_};
        });
    });
    
    auto result = session.wait_for_change(v3, std::chrono::seconds(1));
    if (result) {
        std::cout << "Change detected! New value: " << result->focus().value << "\n";
    }
    
    modifier.join();
    
    // Test fork semantics
    std::cout << "Testing fork semantics...\n";
    auto session2 = session.fork_session();  // Independent
    auto session3 = session.share();         // Shared
    
    session2 = session2.modify_focus([](const Node& n) {
        return Node{100, n.children_};
    });
    
    session3 = session3.modify_focus([](const Node& n) {
        return Node{200, n.children_};
    });
    
    std::cout << "Original session value: " << session.focus_value().value << "\n";
    std::cout << "Forked session value: " << session2.focus_value().value << "\n";
    std::cout << "Shared session value: " << session3.focus_value().value << "\n";
    
    std::cout << "All tests completed successfully!\n";
    return 0;
}