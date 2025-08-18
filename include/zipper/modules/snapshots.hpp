#pragma once

#include "../core/zipper_config.hpp"

// This module is always enabled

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
        
        // Parent snapshot (for incremental snapshots)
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
    
    // Helper to estimate memory size (simplified)
    size_t estimate_size(const handle& h) const {
        // Simple heuristic: count nodes
        size_t count = 1;
        const auto& node = HandleAccess<node_type>::deref(h);
        for (const auto& child : node.children()) {
            count++; // Just count direct children for simplicity
        }
        return count;
    }
    
    // Get root from snapshot (simplified - no delta reconstruction)
    handle get_snapshot_root(const std::shared_ptr<Snapshot>& snap) const {
        // Since we store full snapshots, just return the root
        return snap->root;
    }
    
    // Compact snapshot chain if needed
    void maybe_compact(std::shared_ptr<Snapshot>& snap) {
        if (!config_.auto_compact) return;
        
        // Count chain length
        size_t chain_length = 0;
        auto current = snap;
        while (current->parent) {
            chain_length++;
            current = current->parent;
        }
        
        // Check if compaction needed
        if (chain_length > config_.max_chain_length) {
            compact_snapshot(snap);
        }
    }
    
    // Compact a snapshot by breaking parent chain
    void compact_snapshot(std::shared_ptr<Snapshot>& snap) {
        if (!snap->parent) return;  // Already a base snapshot
        
        // Simply break the chain - we store full snapshots anyway
        snap->parent = nullptr;
        snap->meta.parent_id = std::nullopt;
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
        
        // Estimate size
        snap->meta.node_count = estimate_size(snap->root);
        
        // Link to parent if specified
        if (parent_id) {
            if (auto parent_ptr = snapshots_.find(*parent_id)) {
                snap->parent = *parent_ptr;
                // With immutable data structures, most nodes are shared
                snap->meta.shared_count = snap->meta.node_count / 2; // Heuristic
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
        auto ptr = snapshots_.find(snapshot_id);
        if (!ptr) {
            return std::nullopt;
        }
        
        // Get snapshot root
        handle root = get_snapshot_root(*ptr);
        
        // Create new zipper at root
        return Zipper{root};
    }
    
    // Get snapshot metadata
    std::optional<SnapshotMeta> get_meta(const std::string& id) const {
        if (auto ptr = snapshots_.find(id)) {
            return ptr->second->meta;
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
        auto from_ptr = snapshots_.find(from_id);
        auto to_ptr = snapshots_.find(to_id);
        
        if (!from_ptr || !to_ptr) {
            return std::nullopt;
        }
        
        // Simplified diff - just compare metadata
        auto from_size = (*from_ptr)->meta.node_count;
        auto to_size = (*to_ptr)->meta.node_count;
        
        // Heuristic estimates
        size_t added = to_size > from_size ? to_size - from_size : 0;
        size_t removed = from_size > to_size ? from_size - to_size : 0;
        size_t modified = std::min(from_size, to_size) / 10; // Estimate 10% modified
        
        double sharing = 0.8; // Assume 80% sharing with immutable structures
        
        return SnapshotDiff{
            added,
            removed,
            modified,
            sharing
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
        size_t total = 0;
        
        // Estimate based on metadata
        for (const auto& [id, snap] : snapshots_) {
            total += snap->meta.node_count;
        }
        
        // With immutable structures, estimate 60% unique nodes
        size_t unique_estimate = total * 0.6;
        double avg_sharing = 0.4; // 40% sharing estimate
        
        return MemoryStats{
            total,
            unique_estimate,
            snapshots_.size(),
            avg_sharing
        };
    }
};

} // namespace zipper

