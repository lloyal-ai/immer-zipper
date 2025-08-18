// Quick compilation test for the fixes
#include <zipper/zipper.hpp>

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
    using IZ = zipper::ImmerZipper<Node>;
    
    auto root = zipper::NodeModel<Node>::make(Node{1, {}});
    auto session = IZ::from_root(root);
    
    // Test fixed methods
    bool can_go_down = session.can_down();  // Should use focus_handle
    
    // Test version tracking instead of subscribe
    auto v1 = session.version();
    session = session.modify_focus([](const Node& n) {
        return Node{n.value + 1, n.children_};
    });
    auto v2 = session.version();
    
    // Test no-op filtering on modifications
    session = session.modify_focus([](const Node& n) {
        return n;  // No-op should not update history
    });
    
    // Test fork methods
    auto value = session.fork_value();
    auto isolated = session.fork_session();
    auto shared = session.share();
    
    // Test focus methods
    auto handle = session.focus_handle();
    auto node = session.focus_value();
    
    return 0;
}