#pragma once

#include <immer/vector.hpp>
#include <optional>
#include <algorithm>
#include <cstddef>
#include <type_traits>

namespace zipper {

// ============================================================================
// History - Time-travel with undo/redo and sliding window
// ============================================================================

template<class T>
class History {
public:
    // Constructor for empty history - always use default if not specified
    History() : states_{}, index_{0}, max_{1000} {}
    
    // Constructor with explicit max size (no default to avoid ambiguity with T=numeric)
    explicit History(std::size_t max) 
        : states_{}
        , index_{0}
        , max_{max} {}
    
    // Constructor with initial state and max (both required to avoid ambiguity)
    History(const T& initial_state, std::size_t max)
        : states_(immer::vector<T>{}.push_back(initial_state))
        , index_{0}
        , max_{max} {}

    // Push new state, truncating forward history
    void push(const T& state) {
        // Special handling for empty history
        if (states_.empty()) {
            states_ = states_.push_back(state);
            index_ = 0;
            return;
        }
        
        // Truncate forward history on new branch
        states_ = states_.take(index_ + 1);
        
        // Add new state
        states_ = states_.push_back(state);

        // Maintain max history (sliding window)
        if (states_.size() > max_) {
            // Keep only the most recent max_ elements
            // We need to keep the last max_ elements, not the first
            // Since we just pushed, we want elements from (size - max) to (size - 1)
            immer::vector<T> new_states;
            size_t start_idx = states_.size() - max_;
            for (size_t i = start_idx; i < states_.size(); ++i) {
                new_states = new_states.push_back(states_[i]);
            }
            states_ = std::move(new_states);
            // CRITICAL FIX from production: adjust index after drop
            index_ = states_.size() - 1;
        } else {
            // FIX: index should point to the last element, not one past it
            index_ = states_.size() - 1;
        }
    }

    // O(1) Undo operation
    std::optional<T> undo() {
        if (index_ == 0 || states_.empty()) return std::nullopt;
        --index_;
        return states_[index_];
    }

    // O(1) Redo operation
    std::optional<T> redo() {
        if (index_ + 1 >= states_.size()) return std::nullopt;
        ++index_;
        return states_[index_];
    }

    // Get current state
    std::optional<T> current() const {
        if (states_.empty() || index_ >= states_.size()) return std::nullopt;
        return states_[index_];
    }

    // Check if we can undo/redo
    bool can_undo() const { return index_ > 0 && !states_.empty(); }
    bool can_redo() const { return index_ + 1 < states_.size(); }
    
    // State information
    std::size_t size() const { return states_.size(); }
    std::size_t index() const { return index_; }
    std::size_t capacity() const { return max_; }
    bool empty() const { return states_.empty(); }
    
    // Jump to specific point in history
    std::optional<T> jump_to(std::size_t target_index) {
        if (target_index >= states_.size()) return std::nullopt;
        index_ = target_index;
        return states_[index_];
    }
    
    // Get state at specific index
    std::optional<T> at(std::size_t idx) const {
        if (idx >= states_.size()) return std::nullopt;
        return states_[idx];
    }
    
    // Clear all history
    void clear() {
        states_ = immer::vector<T>{};
        index_ = 0;
    }
    
    // Reset with new initial state
    void reset(T initial_state) {
        states_ = immer::vector<T>{}.push_back(std::move(initial_state));
        index_ = 0;
    }
    
    // Get all states (for debugging/serialization)
    const immer::vector<T>& states() const { return states_; }
    
    // Compact history by keeping only checkpoints
    void compact(std::size_t keep_every_n = 10) {
        if (states_.size() <= keep_every_n) return;
        
        immer::vector<T> compacted;
        for (std::size_t i = 0; i < states_.size(); i += keep_every_n) {
            compacted = compacted.push_back(states_[i]);
        }
        
        // Always keep the current state
        if (index_ % keep_every_n != 0 && index_ < states_.size()) {
            compacted = compacted.push_back(states_[index_]);
        }
        
        states_ = std::move(compacted);
        index_ = states_.size() - 1;
    }

private:
    immer::vector<T> states_{};
    std::size_t index_{0};
    std::size_t max_{1000};
};

// Type aliases for common use cases
template<typename T>
using SimpleHistory = History<T>;

template<typename T>
using UnlimitedHistory = History<T>;  // Set max to large value when constructing

} // namespace zipper