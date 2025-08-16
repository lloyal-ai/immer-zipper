#pragma once

#include "../core/zipper_config.hpp"

#if ZIPPER_WITH_SNAPSHOTS

#include "../core/zipper.hpp"
#include "../core/history.hpp"
#include <immer/map.hpp>
#include <immer/set.hpp>
#include <chrono>
#include <optional>
#include <memory>
#include <type_traits>

namespace zipper {

// Compile-time check for required traits
template<typename Node, typename Traits = NodeTraits<Node>>
constexpr void check_snapshot_traits() {
    static_assert(
        requires(const Node& n) {
            { Traits::get_structural_hash(n) } -> std::convertible_to<std::size_t>;
            { Traits::structurally_equal(n, n) } -> std::same_as<bool>;
        },
        "Snapshots require NodeTraits with proper structural_hash and structurally_equal. "
        "These must reflect actual node content, not pointer addresses."
    );
}

// ============================================================================
// Pattern 4: Differential Snapshots
// ============================================================================

template<typename Zipper>
class SnapshotManager {
public:
    using zipper_type = Zipper;
    using node_type = typename Zipper::node_type;
    using handle = typename Zipper::handle;
    using traits_type = typename Zipper::traits_type;
    using timestamp = std::chrono::steady_clock::time_point;
    
    // Snapshot metadata
    struct SnapshotMeta {
        std::string id;
        timestamp created;
        size_t node_count;
        size_t shared_count;  // Nodes shared with parent
        std::optional<std::string> parent_id;
        std::string description;
    };
    
private:
    // Differential snapshot storage
    struct Snapshot {
        SnapshotMeta meta;
        handle root;
        
        // Delta from parent (if any)
        immer::set<handle> added_nodes;
        immer::set<handle> removed_nodes;
        immer::map<handle, handle> modified_nodes;  // old -> new
        
        // Full node set for fast membership checks
        immer::set<handle> all_nodes;
        
        // Parent snapshot (for delta chain resolution)
        std::shared_ptr<Snapshot> parent;
    };
    
    // Snapshot storage
    immer::map<std::string, std::shared_ptr<Snapshot>> snapshots_;
    std::shared_ptr<Snapshot> current_base_;
    
    // Configuration
    struct Config {
        size_t max_chain_length = 10;  // Compact after N deltas
        size_t compact_threshold = 1000;  // Compact if delta > N nodes
        bool auto_compact = true;
    } config_;
    
    // Node traversal for delta computation
    void collect_nodes(const handle& h, immer::set<handle>& out) const {
        if (out.count(h)) return;  // Already visited
        out = out.insert(h);
        
        const auto& node = HandleAccess<node_type>::deref(h);
        for (const auto& child : node.children()) {
            collect_nodes(child, out);
        }
    }
    
    // Compute delta between two node sets
    void compute_delta(
        const immer::set<handle>& old_nodes,
        const immer::set<handle>& new_nodes,
        immer::set<handle>& added,
        immer::set<handle>& removed,
        immer::map<handle, handle>& modified
    ) const {
        // Find removed nodes
        for (const auto& n : old_nodes) {
            if (!new_nodes.count(n)) {
                removed = removed.insert(n);
            }
        }
        
        // Find added nodes
        for (const auto& n : new_nodes) {
            if (!old_nodes.count(n)) {
                added = added.insert(n);
            }
        }
        
        // Find modified nodes (nodes with same ID but different content)
        // This requires traits support for node identity
        if constexpr (traits_type::supports_identity) {
            immer::map<std::string, handle> old_by_id;
            immer::map<std::string, handle> new_by_id;
            
            for (const auto& n : old_nodes) {
                const auto& node = HandleAccess<node_type>::deref(n);
                if (auto id = traits_type::get_id(node)) {
                    old_by_id = old_by_id.set(*id, n);
                }
            }
            
            for (const auto& n : new_nodes) {
                const auto& node = HandleAccess<node_type>::deref(n);
                if (auto id = traits_type::get_id(node)) {
                    new_by_id = new_by_id.set(*id, n);
                    
                    // Check if this ID existed before with different content
                    if (auto old_it = old_by_id.find(*id); old_it != old_by_id.end()) {
                        if (old_it->second.get() != n.get()) {  // Different pointer
                            modified = modified.set(old_it->second, n);
                        }
                    }
                }
            }
        }
    }
    
    // Apply delta chain to reconstruct full state
    handle apply_delta_chain(const std::shared_ptr<Snapshot>& snap) const {
        if (!snap->parent) {
            return snap->root;  // Base snapshot
        }
        
        // Recursively apply parent deltas first
        handle parent_root = apply_delta_chain(snap->parent);
        
        // Apply this snapshot's deltas
        // In practice, this would rebuild the tree with modifications
        // For now, return the stored root (already computed)
        return snap->root;
    }
    
    // Compact snapshot chain if needed
    void maybe_compact(std::shared_ptr<Snapshot>& snap) {
        if (!config_.auto_compact) return;
        
        // Count chain length
        size_t chain_length = 0;
        size_t total_delta_size = 0;
        auto current = snap;
        
        while (current && current->parent) {
            chain_length++;
            total_delta_size += current->added_nodes.size() + 
                               current->removed_nodes.size() + 
                               current->modified_nodes.size();
            current = current->parent;
        }
        
        // Compact if chain too long or deltas too large
        if (chain_length >= config_.max_chain_length || 
            total_delta_size >= config_.compact_threshold) {
            compact_snapshot(snap);
        }
    }
    
    // Compact a snapshot by materializing full state
    void compact_snapshot(std::shared_ptr<Snapshot>& snap) {
        if (!snap->parent) return;  // Already a base snapshot
        
        // Collect all nodes from current state
        immer::set<handle> all_nodes;
        collect_nodes(snap->root, all_nodes);
        
        // Create new base snapshot
        auto compacted = std::make_shared<Snapshot>();
        compacted->meta = snap->meta;
        compacted->meta.parent_id = std::nullopt;  // No parent after compaction
        compacted->root = snap->root;
        compacted->all_nodes = all_nodes;
        compacted->parent = nullptr;
        
        // Replace with compacted version
        snap = compacted;
        snapshots_ = snapshots_.set(snap->meta.id, snap);
    }
    
public:
    SnapshotManager() = default;
    
    // Configure snapshot behavior
    void configure(size_t max_chain = 10, size_t compact_threshold = 1000, bool auto_compact = true) {
        config_.max_chain_length = max_chain;
        config_.compact_threshold = compact_threshold;
        config_.auto_compact = auto_compact;
    }
    
    // Create a snapshot with automatic delta computation
    std::string create_snapshot(
        const Zipper& zipper,
        const std::string& description = "",
        const std::optional<std::string>& parent_id = std::nullopt
    ) {
        auto snap = std::make_shared<Snapshot>();
        
        // Generate unique ID
        auto now = std::chrono::steady_clock::now();
        auto timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            now.time_since_epoch()
        ).count();
        snap->meta.id = "snap_" + std::to_string(timestamp_ns);
        snap->meta.created = now;
        snap->meta.description = description;
        snap->meta.parent_id = parent_id;
        
        // Store root
        snap->root = zipper.root();
        
        // Collect all nodes in current state
        immer::set<handle> current_nodes;
        collect_nodes(snap->root, current_nodes);
        snap->all_nodes = current_nodes;
        snap->meta.node_count = current_nodes.size();
        
        // Compute delta from parent if specified
        if (parent_id) {
            if (auto parent_it = snapshots_.find(*parent_id); parent_it != snapshots_.end()) {
                snap->parent = parent_it->second;
                
                // Compute deltas
                compute_delta(
                    snap->parent->all_nodes,
                    current_nodes,
                    snap->added_nodes,
                    snap->removed_nodes,
                    snap->modified_nodes
                );
                
                // Count shared nodes
                size_t shared = 0;
                for (const auto& n : current_nodes) {
                    if (snap->parent->all_nodes.count(n)) {
                        shared++;
                    }
                }
                snap->meta.shared_count = shared;
            }
        } else {
            snap->meta.shared_count = 0;
        }
        
        // Store snapshot
        snapshots_ = snapshots_.set(snap->meta.id, snap);
        
        // Maybe compact if chain too long
        maybe_compact(snap);
        
        return snap->meta.id;
    }
    
    // Create incremental snapshot from last snapshot
    std::string create_incremental(const Zipper& zipper, const std::string& description = "") {
        std::optional<std::string> parent_id;
        
        // Find most recent snapshot
        timestamp latest_time{};
        for (const auto& [id, snap] : snapshots_) {
            if (snap->meta.created > latest_time) {
                latest_time = snap->meta.created;
                parent_id = id;
            }
        }
        
        return create_snapshot(zipper, description, parent_id);
    }
    
    // Restore zipper to snapshot state
    std::optional<Zipper> restore(const std::string& snapshot_id) {
        auto it = snapshots_.find(snapshot_id);
        if (it == snapshots_.end()) {
            return std::nullopt;
        }
        
        // Apply delta chain to get full state
        handle root = apply_delta_chain(it->second);
        
        // Create new zipper at root
        return Zipper{root};
    }
    
    // Get snapshot metadata
    std::optional<SnapshotMeta> get_meta(const std::string& id) const {
        if (auto it = snapshots_.find(id); it != snapshots_.end()) {
            return it->second->meta;
        }
        return std::nullopt;
    }
    
    // List all snapshots
    std::vector<SnapshotMeta> list_snapshots() const {
        std::vector<SnapshotMeta> result;
        for (const auto& [id, snap] : snapshots_) {
            result.push_back(snap->meta);
        }
        // Sort by creation time
        std::sort(result.begin(), result.end(), 
            [](const auto& a, const auto& b) { return a.created < b.created; });
        return result;
    }
    
    // Compute diff between two snapshots
    struct SnapshotDiff {
        size_t nodes_added;
        size_t nodes_removed;
        size_t nodes_modified;
        double sharing_ratio;  // Percentage of nodes shared
    };
    
    std::optional<SnapshotDiff> diff(
        const std::string& from_id, 
        const std::string& to_id
    ) const {
        auto from_it = snapshots_.find(from_id);
        auto to_it = snapshots_.find(to_id);
        
        if (from_it == snapshots_.end() || to_it == snapshots_.end()) {
            return std::nullopt;
        }
        
        immer::set<handle> added, removed;
        immer::map<handle, handle> modified;
        
        compute_delta(
            from_it->second->all_nodes,
            to_it->second->all_nodes,
            added, removed, modified
        );
        
        size_t shared = 0;
        for (const auto& n : from_it->second->all_nodes) {
            if (to_it->second->all_nodes.count(n)) {
                shared++;
            }
        }
        
        size_t total = std::max(
            from_it->second->all_nodes.size(),
            to_it->second->all_nodes.size()
        );
        
        return SnapshotDiff{
            added.size(),
            removed.size(),
            modified.size(),
            total > 0 ? (double)shared / total : 0.0
        };
    }
    
    // Prune old snapshots
    void prune_before(timestamp cutoff) {
        std::vector<std::string> to_remove;
        
        for (const auto& [id, snap] : snapshots_) {
            if (snap->meta.created < cutoff) {
                // Check if any other snapshot depends on this
                bool is_parent = false;
                for (const auto& [other_id, other] : snapshots_) {
                    if (other->parent && other->parent->meta.id == id) {
                        is_parent = true;
                        break;
                    }
                }
                
                if (!is_parent) {
                    to_remove.push_back(id);
                }
            }
        }
        
        for (const auto& id : to_remove) {
            snapshots_ = snapshots_.erase(id);
        }
    }
    
    // Get memory usage statistics
    struct MemoryStats {
        size_t total_nodes;
        size_t unique_nodes;
        size_t snapshot_count;
        double average_sharing_ratio;
    };
    
    MemoryStats get_memory_stats() const {
        immer::set<handle> all_unique;
        size_t total = 0;
        
        for (const auto& [id, snap] : snapshots_) {
            total += snap->all_nodes.size();
            for (const auto& n : snap->all_nodes) {
                all_unique = all_unique.insert(n);
            }
        }
        
        double avg_sharing = 0.0;
        if (snapshots_.size() > 0 && all_unique.size() > 0) {
            avg_sharing = 1.0 - ((double)all_unique.size() / total);
        }
        
        return MemoryStats{
            total,
            all_unique.size(),
            snapshots_.size(),
            avg_sharing
        };
    }
};

} // namespace zipper

#endif // ZIPPER_WITH_SNAPSHOTS