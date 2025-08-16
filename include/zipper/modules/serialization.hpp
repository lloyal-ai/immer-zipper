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
    Zipper zipper_;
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
    
public:
    PersistentZipper(const Zipper& z, const std::string& sid)
        : zipper_(z), session_id_(sid) {}
    
    PersistentZipper() = default;  // For load()
    
    const Zipper& get_zipper() const { return zipper_; }
    const std::string& session_id() const { return session_id_; }
    
    // Two-phase serialization with deduplication
    NodeId intern_node(const handle& h) const {
        const auto& node = zipper::HandleAccess<node_type>::deref(h);
        const size_t hash = traits::get_structural_hash(node);
        
        // CRITICAL: Check for hash collision and verify structural equality
        if (auto it = hash_to_ids_.find(hash); it != hash_to_ids_.end()) {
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
        NodeId root_id = intern_node(zipper_.root());
        NodeId focus_id = intern_node(zipper_.focus_handle());
        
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
        for (const auto& crumb : zipper_.breadcrumbs()) {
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
        
        // This would need to be implemented with node-specific reconstruction
        // For now, this is a template showing the structure
        
        return result;
#else
        throw std::runtime_error("Serialization requires ZIPPER_WITH_CEREAL");
#endif
    }
};

} // namespace zipper

#endif // ZIPPER_WITH_SERIALIZATION