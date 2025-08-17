#pragma once

#include "../core/zipper_config.hpp"

#if ZIPPER_WITH_SERIALIZATION

#include "../core/zipper.hpp"
#include "../core/traits.hpp"
#include <unordered_map>
#include <vector>
#include <string>
#include <fstream>
#include <memory>

#ifdef ZIPPER_WITH_CEREAL
#include <cereal/archives/binary.hpp>
#include <cereal/archives/json.hpp>
#include <cereal/types/vector.hpp>
#include <cereal/types/unordered_map.hpp>
#include <cereal/types/string.hpp>
#include <cereal/types/variant.hpp>
#endif

namespace zipper {

// Compile-time check for required traits
template<typename Node, typename Traits = NodeTraits<Node>>
constexpr void check_serialization_traits() {
    static_assert(
        requires(const Node& n) {
            { Traits::get_structural_hash(n) } -> std::convertible_to<std::size_t>;
            { Traits::structurally_equal(n, n) } -> std::same_as<bool>;
        },
        "Serialization requires NodeTraits with proper structural_hash and structurally_equal. "
        "These must reflect actual node content, not pointer addresses."
    );
}

// ============================================================================
// Pattern 3: Persistent State Serialization with Collision Handling
// ============================================================================

template<typename Zipper>
class PersistentZipper {
public:
    using zipper_type = Zipper;
    using node_type = typename Zipper::node_type;
    using handle = typename Zipper::handle;
    using traits = typename Zipper::traits_type;
    using state_type = typename Zipper::state_type;
    
    using NodeId = uint64_t;
    
private:
    std::optional<Zipper> zipper_;
    std::string session_id_;
    
    // CRITICAL: Node deduplication with collision handling (multimap)
    mutable std::unordered_map<size_t, std::vector<NodeId>> hash_to_ids_;
    mutable std::unordered_map<NodeId, handle> id_to_node_;
    mutable NodeId next_id_ = 1;
    
    // Schema versioning
    struct SnapshotHeader {
        uint32_t schema_version = 1;
        std::string node_schema = "GenericNode@1";
        std::string hash_algorithm = "std::hash";
    };
    
    // Serialized node structure
    struct SerializedNode {
        NodeId storage_id;              // For deduplication
        std::string original_node_uid;  // Preserve original ID if available
        size_t structural_hash;         // For integrity
        std::vector<NodeId> child_ids;
        // Node-specific data would go here (delegated to traits)
    };
    
    // Serialized breadcrumb
    struct SerializedCrumb {
        NodeId parent_id;  // Resolved via pointer identity if available
        size_t child_index;
        // Context is intentionally ephemeral
    };
    
    // Cereal serialization support for nested structs
    template<class Archive>
    friend void serialize(Archive& ar, SerializedNode& n) {
        ar(n.storage_id, n.original_node_uid, n.structural_hash, n.child_ids);
    }
    
    template<class Archive>
    friend void serialize(Archive& ar, SerializedCrumb& c) {
        ar(c.parent_id, c.child_index);
    }
    
public:
    PersistentZipper(const Zipper& z, const std::string& sid)
        : zipper_(z), session_id_(sid) {}
    
    PersistentZipper() = default;  // For load()
    
    const Zipper& get_zipper() const { return zipper_.value(); }
    const std::string& session_id() const { return session_id_; }
    
    // Two-phase serialization with deduplication
    NodeId intern_node(const handle& h) const {
        const auto& node = zipper::HandleAccess<node_type>::deref(h);
        const size_t hash = traits::get_structural_hash(node);
        
        // CRITICAL: Check for hash collision and verify structural equality
        auto it = hash_to_ids_.find(hash);
        if (it != hash_to_ids_.end()) {
            for (NodeId candidate_id : it->second) {
                const auto& candidate = id_to_node_.at(candidate_id);
                const auto& cand_node = zipper::HandleAccess<node_type>::deref(candidate);
                
                if (traits::structurally_equal(node, cand_node)) {
                    return candidate_id;  // Found exact match
                }
            }
        }
        
        // Intern children first
        std::vector<NodeId> child_ids;
        for (const auto& child : node.children()) {
            child_ids.push_back(intern_node(child));
        }
        
        // Assign new ID and store
        NodeId id = next_id_++;
        hash_to_ids_[hash].push_back(id);  // Add to collision list
        id_to_node_[id] = h;
        
        return id;
    }
    
    // Save with structural deduplication
    void save(const std::string& path) const {
#ifdef ZIPPER_WITH_CEREAL
        std::ofstream os(path, std::ios::binary);
        cereal::BinaryOutputArchive archive(os);
        
        // Write header
        SnapshotHeader header;
        archive(header.schema_version, header.node_schema, header.hash_algorithm);
        
        // Intern all nodes starting from root
        NodeId root_id = intern_node(zipper_.value().root());
        NodeId focus_id = intern_node(zipper_.value().focus_handle());
        
        // Serialize node table
        std::vector<SerializedNode> nodes;
        for (const auto& [id, node_handle] : id_to_node_) {
            SerializedNode sn;
            sn.storage_id = id;
            
            const auto& node = zipper::HandleAccess<node_type>::deref(node_handle);
            
            // Get original ID if available
            if (auto opt_id = traits::get_id(node)) {
                sn.original_node_uid = *opt_id;
            }
            
            sn.structural_hash = traits::get_structural_hash(node);
            
            // Get child IDs using pointer identity if supported
            for (const auto& child : node.children()) {
                size_t child_hash = traits::get_structural_hash(
                    zipper::HandleAccess<node_type>::deref(child)
                );
                
                // Find correct ID from collision list
                for (NodeId cid : hash_to_ids_.at(child_hash)) {
                    if constexpr (traits::supports_pointer_identity) {
                        // Use pointer identity
                        if (id_to_node_.at(cid).get() == child.get()) {
                            sn.child_ids.push_back(cid);
                            break;
                        }
                    } else {
                        // Fall back to structural equality
                        const auto& cand = zipper::HandleAccess<node_type>::deref(id_to_node_.at(cid));
                        const auto& ch = zipper::HandleAccess<node_type>::deref(child);
                        if (traits::structurally_equal(cand, ch)) {
                            sn.child_ids.push_back(cid);
                            break;
                        }
                    }
                }
            }
            
            nodes.push_back(sn);
        }
        
        archive(nodes);
        
        // Serialize zipper state
        std::vector<SerializedCrumb> crumbs;
        for (const auto& crumb : zipper_.value().breadcrumbs()) {
            const auto& parent_node = zipper::HandleAccess<node_type>::deref(crumb.parent);
            size_t parent_hash = traits::get_structural_hash(parent_node);
            
            NodeId parent_id = 0;
            // Find correct parent ID from collision list
            for (NodeId pid : hash_to_ids_.at(parent_hash)) {
                if constexpr (traits::supports_pointer_identity) {
                    if (id_to_node_.at(pid).get() == crumb.parent.get()) {
                        parent_id = pid;
                        break;
                    }
                } else {
                    const auto& cand = zipper::HandleAccess<node_type>::deref(id_to_node_.at(pid));
                    if (traits::structurally_equal(cand, parent_node)) {
                        parent_id = pid;
                        break;
                    }
                }
            }
            
            crumbs.push_back({parent_id, crumb.idx});
        }
        
        archive(focus_id);
        archive(crumbs);
        // Archive state (would need traits-based serialization)
        archive(session_id_);
#else
        throw std::runtime_error("Serialization requires ZIPPER_WITH_CEREAL");
#endif
    }
    
    // Load with structural sharing recreation
    static PersistentZipper load(const std::string& path) {
#ifdef ZIPPER_WITH_CEREAL
        std::ifstream is(path, std::ios::binary);
        cereal::BinaryInputArchive archive(is);
        
        PersistentZipper result;
        
        // Read and check version
        SnapshotHeader header;
        archive(header.schema_version, header.node_schema, header.hash_algorithm);
        if (header.schema_version > 1) {
            throw std::runtime_error("Unsupported schema version");
        }
        
        // Load node table
        std::vector<SerializedNode> nodes;
        archive(nodes);
        
        // Rebuild nodes with structural sharing
        std::unordered_map<NodeId, handle> rebuilt;
        
        // Two-pass reconstruction for proper child references
        
        // First pass: Create all nodes without children
        for (const auto& sn : nodes) {
            // Deserialize node data using traits
            node_type node;
            if constexpr (requires { traits::deserialize_node(node, sn); }) {
                // Use custom deserialization if available
                traits::deserialize_node(node, sn);
            } else {
                // Default: reconstruct minimal node
                // User must specialize NodeTraits::deserialize_node for their node type
                if constexpr (traits::has_id) {
                    if (!sn.original_node_uid.empty()) {
                        // Try to set ID if node supports it
                        node = traits::make_node_with_id(sn.original_node_uid);
                    } else {
                        // Create default node
                        node = node_type{};
                    }
                } else {
                    // Create default node
                    node = node_type{};
                }
            }
            
            // Create empty children vector for now
            auto empty_children = typename NodeModel<node_type>::children_type{};
            node = node.with_children(empty_children);
            
            rebuilt[sn.storage_id] = NodeModel<node_type>::make(node);
        }
        
        // Second pass: Connect children and rebuild with structural sharing
        for (const auto& sn : nodes) {
            auto node_handle = rebuilt[sn.storage_id];
            auto node = HandleAccess<node_type>::deref(node_handle);
            
            // Build children vector
            auto children = typename NodeModel<node_type>::children_type{};
            for (NodeId child_id : sn.child_ids) {
                auto it = rebuilt.find(child_id);
                if (it != rebuilt.end()) {
                    children = children.push_back(it->second);
                }
            }
            
            if (!children.empty()) {
                // Update node with children
                node = node.with_children(children);
                rebuilt[sn.storage_id] = NodeModel<node_type>::make(node);
            }
        }
        
        // Load zipper state
        NodeId focus_id;
        std::vector<SerializedCrumb> crumbs;
        std::string session_id;
        
        archive(focus_id);
        archive(crumbs);
        // Note: State deserialization would need traits support
        // archive(state);  // Skipped for now - needs traits::deserialize_state
        archive(session_id);
        
        // Reconstruct breadcrumbs
        auto breadcrumbs = immer::vector<typename Zipper::breadcrumb>{};
        for (const auto& sc : crumbs) {
            auto it = rebuilt.find(sc.parent_id);
            if (it != rebuilt.end()) {
                breadcrumbs = breadcrumbs.push_back(
                    typename Zipper::breadcrumb{it->second, sc.child_index}
                );
            }
        }
        
        // Reconstruct zipper with default state (state deserialization needs traits)
        result.zipper_ = Zipper{
            rebuilt.at(focus_id),
            breadcrumbs,
            typename Zipper::state_type{}  // Default state for now
        };
        result.session_id_ = session_id;
        
        // Rebuild internal node maps for future saves
        result.next_id_ = nodes.size() + 1;
        for (const auto& [id, handle] : rebuilt) {
            const auto& node = HandleAccess<node_type>::deref(handle);
            size_t hash = traits::get_structural_hash(node);
            result.hash_to_ids_[hash].push_back(id);
            result.id_to_node_[id] = handle;
        }
        
        return result;
#else
        throw std::runtime_error("Serialization requires ZIPPER_WITH_CEREAL");
#endif
    }
};

// ============================================================================
// Serialization Traits Extension
// ============================================================================

// Users should specialize these traits for custom serialization

template<typename Node>
struct SerializationTraits {
    using node_type = Node;
    
    // Serialize node-specific data beyond structure
    template<typename Archive>
    static void save_node_data(Archive& ar, const Node& node) {
        // Default: no-op
        // Users should specialize for their node types
    }
    
    // Deserialize node-specific data
    template<typename Archive>
    static void load_node_data(Archive& ar, Node& node) {
        // Default: no-op
        // Users should specialize for their node types
    }
    
    // Create node with specific ID (for nodes that have IDs)
    static Node make_node_with_id(const std::string& id) {
        // Default: create default node
        return Node{};
    }
    
    // Serialize state
    template<typename Archive, typename State>
    static void save_state(Archive& ar, const State& state) {
        // Default: try direct serialization if possible
        if constexpr (requires { ar(state); }) {
            ar(state);
        }
        // Otherwise no-op - user must specialize
    }
    
    // Deserialize state
    template<typename Archive, typename State>
    static void load_state(Archive& ar, State& state) {
        // Default: try direct deserialization if possible
        if constexpr (requires { ar(state); }) {
            ar(state);
        }
        // Otherwise default-construct - user must specialize
    }
};

// ============================================================================
// RemuxCPP Adapter Example
// ============================================================================

// Example specialization for RemuxCPP integration
template<typename T>
struct RemuxNodeExample {
    std::string id;
    std::string type;
    immer::vector<immer::box<RemuxNodeExample>> children_;
    immer::map<std::string, std::string> metadata;
    std::optional<std::string> content;
    
    auto children() const { return children_; }
    auto with_children(auto ch) const {
        return RemuxNodeExample{id, type, ch, metadata, content};
    }
};

// Specialization of NodeTraits for RemuxNode
template<typename T>
struct NodeTraits<RemuxNodeExample<T>> {
    using model = NodeModel<RemuxNodeExample<T>>;
    
    static constexpr bool has_id = true;
    static constexpr bool has_type = true;
    static constexpr bool supports_pointer_identity = true;
    
    static std::optional<std::string> get_id(const RemuxNodeExample<T>& n) {
        return n.id;
    }
    
    static std::optional<std::string> get_type(const RemuxNodeExample<T>& n) {
        return n.type;
    }
    
    static size_t get_structural_hash(const RemuxNodeExample<T>& n) {
        size_t hash = 0;
        // Hash combine implementation
        auto hash_combine = [&hash](const auto& val) {
            hash ^= std::hash<std::decay_t<decltype(val)>>{}(val) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        };
        
        hash_combine(n.id);
        hash_combine(n.type);
        hash_combine(n.content.value_or(""));
        
        for (const auto& [k, v] : n.metadata) {
            hash_combine(k);
            hash_combine(v);
        }
        
        for (const auto& child : n.children_) {
            hash_combine(get_structural_hash(child.get()));
        }
        
        return hash;
    }
    
    static bool structurally_equal(const RemuxNodeExample<T>& a, const RemuxNodeExample<T>& b) {
        if (a.id != b.id || a.type != b.type || a.content != b.content) return false;
        if (a.children_.size() != b.children_.size()) return false;
        if (a.metadata.size() != b.metadata.size()) return false;
        
        for (size_t i = 0; i < a.children_.size(); ++i) {
            if (!structurally_equal(a.children_[i].get(), b.children_[i].get())) {
                return false;
            }
        }
        
        for (const auto& [k, v] : a.metadata) {
            if (auto it = b.metadata.find(k); it == b.metadata.end() || it->second != v) {
                return false;
            }
        }
        
        return true;
    }
    
    static RemuxNodeExample<T> make_node_with_id(const std::string& id) {
        return RemuxNodeExample<T>{id, "", {}, {}, std::nullopt};
    }
};

// Serialization traits for RemuxNode
template<typename T>
struct SerializationTraits<RemuxNodeExample<T>> {
    template<typename Archive>
    static void save_node_data(Archive& ar, const RemuxNodeExample<T>& node) {
        ar(node.id, node.type, node.content);
        
        // Serialize metadata as vector of pairs
        std::vector<std::pair<std::string, std::string>> meta_vec;
        for (const auto& [k, v] : node.metadata) {
            meta_vec.push_back({k, v});
        }
        ar(meta_vec);
    }
    
    template<typename Archive>
    static void load_node_data(Archive& ar, RemuxNodeExample<T>& node) {
        ar(node.id, node.type, node.content);
        
        // Deserialize metadata
        std::vector<std::pair<std::string, std::string>> meta_vec;
        ar(meta_vec);
        
        auto metadata = immer::map<std::string, std::string>{};
        for (const auto& [k, v] : meta_vec) {
            metadata = metadata.set(k, v);
        }
        node.metadata = metadata;
    }
};

} // namespace zipper

#endif // ZIPPER_WITH_SERIALIZATION