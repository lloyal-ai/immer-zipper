#pragma once

#include "../core/zipper_config.hpp"

#if ZIPPER_WITH_BRANCHING

#include "../core/zipper.hpp"
#include "../core/history.hpp"
#include <immer/map.hpp>
#include <immer/vector.hpp>
#include <chrono>
#include <optional>
#include <memory>
#include <sstream>

namespace zipper {

// ============================================================================
// Pattern 7: Counterfactual Branching
// ============================================================================

template<typename Zipper>
class BranchingZipper {
public:
    using zipper_type = Zipper;
    using node_type = typename Zipper::node_type;
    using handle = typename Zipper::handle;
    using traits_type = typename Zipper::traits_type;
    using timestamp = std::chrono::steady_clock::time_point;
    
    // Branch metadata
    struct BranchMeta {
        std::string id;
        std::string parent_id;
        timestamp created;
        std::string description;
        std::vector<std::string> tags;
        bool is_merged = false;
        std::optional<std::string> merged_into;
    };
    
    // Commit in a branch
    struct Commit {
        std::string id;
        std::string branch_id;
        Zipper state;
        timestamp created;
        std::string message;
        std::optional<std::string> parent_commit_id;
    };
    
private:
    // Current branch and commit
    std::string current_branch_id_;
    std::string current_commit_id_;
    
    // Branch storage
    immer::map<std::string, BranchMeta> branches_;
    immer::map<std::string, immer::vector<std::string>> branch_commits_;  // branch_id -> commit_ids
    immer::map<std::string, Commit> commits_;  // commit_id -> commit
    
    // Branch lineage for efficient ancestry checks
    immer::map<std::string, immer::set<std::string>> branch_ancestors_;  // branch -> all ancestors
    
    // Merge history
    struct MergeRecord {
        std::string from_branch;
        std::string to_branch;
        std::string merge_commit;
        timestamp when;
        enum Strategy { FastForward, ThreeWay, Manual } strategy;
    };
    immer::vector<MergeRecord> merge_history_;
    
    // ID generation
    uint64_t next_branch_num_ = 1;
    uint64_t next_commit_num_ = 1;
    
    std::string generate_branch_id() {
        return "branch_" + std::to_string(next_branch_num_++);
    }
    
    std::string generate_commit_id() {
        return "commit_" + std::to_string(next_commit_num_++);
    }
    
    // Find common ancestor of two branches
    std::optional<std::string> find_common_ancestor(
        const std::string& branch1_id,
        const std::string& branch2_id
    ) const {
        auto ancestors1_it = branch_ancestors_.find(branch1_id);
        auto ancestors2_it = branch_ancestors_.find(branch2_id);
        
        if (ancestors1_it == branch_ancestors_.end() || 
            ancestors2_it == branch_ancestors_.end()) {
            return std::nullopt;
        }
        
        // Find intersection of ancestor sets
        for (const auto& ancestor : ancestors1_it->second) {
            if (ancestors2_it->second.count(ancestor)) {
                return ancestor;
            }
        }
        
        // Check if one is ancestor of the other
        if (ancestors1_it->second.count(branch2_id)) {
            return branch2_id;
        }
        if (ancestors2_it->second.count(branch1_id)) {
            return branch1_id;
        }
        
        return std::nullopt;
    }
    
    // Get latest commit in a branch
    std::optional<Commit> get_latest_commit(const std::string& branch_id) const {
        auto commits_it = branch_commits_.find(branch_id);
        if (commits_it == branch_commits_.end() || commits_it->second.empty()) {
            return std::nullopt;
        }
        
        const auto& commit_id = commits_it->second.back();
        auto commit_it = commits_.find(commit_id);
        if (commit_it == commits_.end()) {
            return std::nullopt;
        }
        
        return commit_it->second;
    }
    
    // Three-way merge algorithm
    Zipper three_way_merge(
        const Zipper& base,
        const Zipper& ours,
        const Zipper& theirs
    ) const {
        // This is a simplified merge that would need node-specific logic
        // In practice, you'd traverse both trees and merge conflicts
        
        // For now, we'll do a simple strategy:
        // 1. If ours and theirs are the same, return ours
        // 2. If only one changed from base, take that change
        // 3. Otherwise, prefer ours (could be configurable)
        
        if (ours.root().get() == theirs.root().get()) {
            return ours;  // No conflict
        }
        
        if (ours.root().get() == base.root().get()) {
            return theirs;  // Only theirs changed
        }
        
        if (theirs.root().get() == base.root().get()) {
            return ours;  // Only ours changed
        }
        
        // Both changed - need actual merge logic
        // This would require traversing the tree and merging node by node
        // For now, return ours (last-write-wins strategy)
        return ours;
    }
    
public:
    // Initialize with main branch
    BranchingZipper(const Zipper& initial) {
        // Create main branch
        std::string main_id = "main";
        branches_ = branches_.set(main_id, BranchMeta{
            main_id,
            "",  // No parent
            std::chrono::steady_clock::now(),
            "Main branch",
            {"main", "master"},
            false,
            std::nullopt
        });
        
        // Create initial commit
        std::string commit_id = generate_commit_id();
        commits_ = commits_.set(commit_id, Commit{
            commit_id,
            main_id,
            initial,
            std::chrono::steady_clock::now(),
            "Initial commit",
            std::nullopt
        });
        
        branch_commits_ = branch_commits_.set(main_id, immer::vector<std::string>{commit_id});
        branch_ancestors_ = branch_ancestors_.set(main_id, immer::set<std::string>{});
        
        current_branch_id_ = main_id;
        current_commit_id_ = commit_id;
    }
    
    // Get current state
    Zipper current() const {
        auto commit_it = commits_.find(current_commit_id_);
        if (commit_it == commits_.end()) {
            throw std::runtime_error("Invalid current commit");
        }
        return commit_it->second.state;
    }
    
    // Create a new branch from current position
    std::string create_branch(const std::string& description = "", const std::vector<std::string>& tags = {}) {
        std::string new_branch_id = generate_branch_id();
        
        // Create branch metadata
        branches_ = branches_.set(new_branch_id, BranchMeta{
            new_branch_id,
            current_branch_id_,
            std::chrono::steady_clock::now(),
            description,
            tags,
            false,
            std::nullopt
        });
        
        // Copy current commit to new branch
        auto current_commit = commits_.at(current_commit_id_);
        std::string new_commit_id = generate_commit_id();
        
        commits_ = commits_.set(new_commit_id, Commit{
            new_commit_id,
            new_branch_id,
            current_commit.state,
            std::chrono::steady_clock::now(),
            "Branch created from " + current_branch_id_,
            std::nullopt
        });
        
        branch_commits_ = branch_commits_.set(
            new_branch_id, 
            immer::vector<std::string>{new_commit_id}
        );
        
        // Set up ancestry
        auto parent_ancestors = branch_ancestors_.find(current_branch_id_);
        immer::set<std::string> new_ancestors;
        if (parent_ancestors != branch_ancestors_.end()) {
            new_ancestors = parent_ancestors->second;
        }
        new_ancestors = new_ancestors.insert(current_branch_id_);
        branch_ancestors_ = branch_ancestors_.set(new_branch_id, new_ancestors);
        
        return new_branch_id;
    }
    
    // Switch to a different branch
    bool checkout(const std::string& branch_id) {
        if (branches_.find(branch_id) == branches_.end()) {
            return false;
        }
        
        auto latest = get_latest_commit(branch_id);
        if (!latest) {
            return false;
        }
        
        current_branch_id_ = branch_id;
        current_commit_id_ = latest->id;
        return true;
    }
    
    // Create a new commit on current branch
    std::string commit(const Zipper& new_state, const std::string& message) {
        std::string commit_id = generate_commit_id();
        
        commits_ = commits_.set(commit_id, Commit{
            commit_id,
            current_branch_id_,
            new_state,
            std::chrono::steady_clock::now(),
            message,
            current_commit_id_
        });
        
        // Add to branch's commit list
        auto commits_vec = branch_commits_.at(current_branch_id_);
        branch_commits_ = branch_commits_.set(
            current_branch_id_,
            commits_vec.push_back(commit_id)
        );
        
        current_commit_id_ = commit_id;
        return commit_id;
    }
    
    // Merge another branch into current branch
    enum class MergeResult {
        Success,
        FastForward,
        Conflict,
        NothingToMerge,
        BranchNotFound
    };
    
    struct MergeOutcome {
        MergeResult result;
        std::optional<std::string> merge_commit_id;
        std::optional<Zipper> merged_state;
    };
    
    MergeOutcome merge(
        const std::string& from_branch_id,
        const std::string& merge_message = ""
    ) {
        // Check branch exists
        if (branches_.find(from_branch_id) == branches_.end()) {
            return {MergeResult::BranchNotFound, std::nullopt, std::nullopt};
        }
        
        // Get latest commits
        auto our_latest = get_latest_commit(current_branch_id_);
        auto their_latest = get_latest_commit(from_branch_id);
        
        if (!our_latest || !their_latest) {
            return {MergeResult::BranchNotFound, std::nullopt, std::nullopt};
        }
        
        // Check if already up to date
        if (our_latest->id == their_latest->id) {
            return {MergeResult::NothingToMerge, std::nullopt, our_latest->state};
        }
        
        // Check for fast-forward
        auto common = find_common_ancestor(current_branch_id_, from_branch_id);
        if (common && *common == current_branch_id_) {
            // Fast-forward merge
            current_commit_id_ = their_latest->id;
            
            // Copy their commits to our branch
            auto their_commits = branch_commits_.at(from_branch_id);
            auto our_commits = branch_commits_.at(current_branch_id_);
            
            // Find commits after divergence and add them
            bool found_divergence = false;
            for (const auto& commit_id : their_commits) {
                if (found_divergence) {
                    our_commits = our_commits.push_back(commit_id);
                } else if (commit_id == our_latest->id) {
                    found_divergence = true;
                }
            }
            
            branch_commits_ = branch_commits_.set(current_branch_id_, our_commits);
            
            merge_history_ = merge_history_.push_back(MergeRecord{
                from_branch_id,
                current_branch_id_,
                their_latest->id,
                std::chrono::steady_clock::now(),
                MergeRecord::FastForward
            });
            
            return {MergeResult::FastForward, their_latest->id, their_latest->state};
        }
        
        // Three-way merge needed
        Zipper base_state = our_latest->state;  // Default if no common ancestor
        if (common) {
            // Find the commit at the common ancestor
            auto common_commits = branch_commits_.at(*common);
            if (!common_commits.empty()) {
                auto common_commit = commits_.at(common_commits.back());
                base_state = common_commit.state;
            }
        }
        
        // Perform three-way merge
        Zipper merged = three_way_merge(base_state, our_latest->state, their_latest->state);
        
        // Create merge commit
        std::string merge_msg = merge_message.empty() 
            ? "Merge branch '" + from_branch_id + "' into '" + current_branch_id_ + "'"
            : merge_message;
            
        std::string merge_commit_id = commit(merged, merge_msg);
        
        merge_history_ = merge_history_.push_back(MergeRecord{
            from_branch_id,
            current_branch_id_,
            merge_commit_id,
            std::chrono::steady_clock::now(),
            MergeRecord::ThreeWay
        });
        
        // Mark source branch as merged if it's a feature branch
        if (from_branch_id != "main") {
            auto branch = branches_.at(from_branch_id);
            branch.is_merged = true;
            branch.merged_into = current_branch_id_;
            branches_ = branches_.set(from_branch_id, branch);
        }
        
        return {MergeResult::Success, merge_commit_id, merged};
    }
    
    // Cherry-pick a commit from another branch
    std::optional<std::string> cherry_pick(const std::string& commit_id) {
        auto commit_it = commits_.find(commit_id);
        if (commit_it == commits_.end()) {
            return std::nullopt;
        }
        
        // Apply the commit's state to current branch
        std::string new_commit_id = commit(
            commit_it->second.state,
            "Cherry-pick: " + commit_it->second.message
        );
        
        return new_commit_id;
    }
    
    // Rebase current branch onto another branch
    bool rebase(const std::string& onto_branch_id) {
        if (branches_.find(onto_branch_id) == branches_.end()) {
            return false;
        }
        
        // Get commits to replay
        auto our_commits = branch_commits_.at(current_branch_id_);
        auto their_latest = get_latest_commit(onto_branch_id);
        
        if (!their_latest || our_commits.empty()) {
            return false;
        }
        
        // Find common ancestor
        auto common = find_common_ancestor(current_branch_id_, onto_branch_id);
        if (!common) {
            return false;
        }
        
        // Collect commits after common ancestor
        std::vector<Commit> commits_to_replay;
        bool found_common = false;
        
        for (const auto& commit_id : our_commits) {
            if (found_common) {
                commits_to_replay.push_back(commits_.at(commit_id));
            } else {
                auto commit = commits_.at(commit_id);
                if (commit.branch_id == *common) {
                    found_common = true;
                }
            }
        }
        
        // Switch to target branch's latest state
        current_commit_id_ = their_latest->id;
        
        // Replay commits
        for (const auto& commit : commits_to_replay) {
            std::string new_id = this->commit(commit.state, "Rebase: " + commit.message);
        }
        
        return true;
    }
    
    // Get branch history
    std::vector<Commit> get_history(const std::string& branch_id) const {
        std::vector<Commit> history;
        
        auto commits_it = branch_commits_.find(branch_id);
        if (commits_it == branch_commits_.end()) {
            return history;
        }
        
        for (const auto& commit_id : commits_it->second) {
            auto commit_it = commits_.find(commit_id);
            if (commit_it != commits_.end()) {
                history.push_back(commit_it->second);
            }
        }
        
        return history;
    }
    
    // Get all branches
    std::vector<BranchMeta> list_branches() const {
        std::vector<BranchMeta> result;
        for (const auto& [id, meta] : branches_) {
            result.push_back(meta);
        }
        return result;
    }
    
    // Delete a merged branch
    bool delete_branch(const std::string& branch_id) {
        if (branch_id == "main" || branch_id == current_branch_id_) {
            return false;  // Can't delete main or current branch
        }
        
        auto branch_it = branches_.find(branch_id);
        if (branch_it == branches_.end()) {
            return false;
        }
        
        // Only delete if merged (safety)
        if (!branch_it->second.is_merged) {
            return false;
        }
        
        branches_ = branches_.erase(branch_id);
        branch_commits_ = branch_commits_.erase(branch_id);
        branch_ancestors_ = branch_ancestors_.erase(branch_id);
        
        return true;
    }
    
    // Visualize branch structure
    std::string visualize() const {
        std::stringstream ss;
        ss << "Branch Structure:\n";
        
        // Sort branches by creation time
        std::vector<BranchMeta> sorted_branches = list_branches();
        std::sort(sorted_branches.begin(), sorted_branches.end(),
            [](const auto& a, const auto& b) { return a.created < b.created; });
        
        for (const auto& branch : sorted_branches) {
            ss << "  " << branch.id;
            if (branch.id == current_branch_id_) {
                ss << " *";  // Current branch
            }
            if (branch.is_merged) {
                ss << " (merged into " << branch.merged_into.value_or("?") << ")";
            }
            
            // Show commit count
            auto commits_it = branch_commits_.find(branch.id);
            if (commits_it != branch_commits_.end()) {
                ss << " [" << commits_it->second.size() << " commits]";
            }
            
            ss << "\n";
        }
        
        return ss.str();
    }
    
    // Get current branch info
    BranchMeta current_branch() const {
        return branches_.at(current_branch_id_);
    }
    
    // Get current commit info
    Commit current_commit() const {
        return commits_.at(current_commit_id_);
    }
    
    // Diff between two branches
    struct BranchDiff {
        size_t commits_ahead;
        size_t commits_behind;
        std::string common_ancestor;
    };
    
    std::optional<BranchDiff> diff_branches(
        const std::string& branch1,
        const std::string& branch2
    ) const {
        auto common = find_common_ancestor(branch1, branch2);
        if (!common) {
            return std::nullopt;
        }
        
        // Count commits since common ancestor
        auto count_since = [this](const std::string& branch, const std::string& ancestor) -> size_t {
            auto commits = branch_commits_.find(branch);
            if (commits == branch_commits_.end()) return 0;
            
            size_t count = 0;
            bool found_ancestor = false;
            
            for (auto it = commits->second.rbegin(); it != commits->second.rend(); ++it) {
                if (found_ancestor) {
                    count++;
                } else {
                    auto commit = commits_.at(*it);
                    if (commit.branch_id == ancestor) {
                        found_ancestor = true;
                    }
                }
            }
            
            return count;
        };
        
        return BranchDiff{
            count_since(branch1, *common),
            count_since(branch2, *common),
            *common
        };
    }
};

// Convenience factory
template<typename Zipper>
BranchingZipper<Zipper> make_branching(const Zipper& z) {
    return BranchingZipper<Zipper>(z);
}

} // namespace zipper

#endif // ZIPPER_WITH_BRANCHING