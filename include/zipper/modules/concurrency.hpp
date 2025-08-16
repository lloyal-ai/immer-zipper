#pragma once

#include "../core/zipper_config.hpp"

#if ZIPPER_WITH_CONCURRENCY

#include "../core/zipper.hpp"
#include <atomic>
#include <mutex>
#include <shared_mutex>
#include <condition_variable>
#include <thread>
#include <future>
#include <queue>
#include <functional>
#include <optional>
#include <type_traits>

// Ensure thread-safe memory policy is enabled
static_assert(ZIPPER_MEMORY_THREADSAFE,
    "ConcurrentZipper requires a threadsafe immer memory policy (ZIPPER_MEMORY_THREADSAFE must be 1)");

namespace zipper {

// ============================================================================
// Pattern 6: Thread-Safe State Management
// ============================================================================

template<typename Zipper>
class ConcurrentZipper {
public:
    using zipper_type = Zipper;
    using node_type = typename Zipper::node_type;
    using handle = typename Zipper::handle;
    using traits_type = typename Zipper::traits_type;
    
    // Operation result with version tracking
    template<typename T>
    struct VersionedResult {
        T value;
        uint64_t version;
        bool success;
    };
    
    // Conflict resolution strategies
    enum class ConflictStrategy {
        LastWrite,      // Last writer wins
        FirstWrite,     // First writer wins (fail on conflict)
        Merge,          // Custom merge function
        Retry           // Automatic retry with backoff
    };
    
private:
    // Core state with versioning
    struct State {
        Zipper zipper;
        uint64_t version;
        std::chrono::steady_clock::time_point last_modified;
    };
    
    // Thread-safe state storage
    mutable std::shared_mutex state_mutex_;
    State current_state_;
    
    // Version tracking
    std::atomic<uint64_t> global_version_{0};
    
    // Change notification
    mutable std::condition_variable_any state_changed_;
    std::vector<std::function<void(const Zipper&, uint64_t)>> change_listeners_;
    mutable std::mutex listeners_mutex_;
    
    // Conflict resolution
    ConflictStrategy conflict_strategy_ = ConflictStrategy::LastWrite;
    std::function<Zipper(const Zipper&, const Zipper&)> merge_function_;
    
    // Performance metrics
    struct Metrics {
        std::atomic<uint64_t> reads{0};
        std::atomic<uint64_t> writes{0};
        std::atomic<uint64_t> conflicts{0};
        std::atomic<uint64_t> retries{0};
    } mutable metrics_;
    
    // Retry configuration
    struct RetryConfig {
        size_t max_retries = 3;
        std::chrono::milliseconds initial_backoff{1};
        double backoff_multiplier = 2.0;
    } retry_config_;
    
    // Apply operation with conflict resolution
    template<typename Op>
    VersionedResult<Zipper> apply_with_strategy(
        Op&& operation,
        uint64_t expected_version
    ) {
        switch (conflict_strategy_) {
            case ConflictStrategy::LastWrite:
                return apply_last_write(std::forward<Op>(operation));
                
            case ConflictStrategy::FirstWrite:
                return apply_first_write(std::forward<Op>(operation), expected_version);
                
            case ConflictStrategy::Merge:
                return apply_with_merge(std::forward<Op>(operation), expected_version);
                
            case ConflictStrategy::Retry:
                return apply_with_retry(std::forward<Op>(operation), expected_version);
                
            default:
                return apply_last_write(std::forward<Op>(operation));
        }
    }
    
    // Last write wins strategy
    template<typename Op>
    VersionedResult<Zipper> apply_last_write(Op&& operation) {
        std::unique_lock lock(state_mutex_);
        
        Zipper new_zipper = operation(current_state_.zipper);
        uint64_t new_version = ++global_version_;
        
        current_state_ = State{
            new_zipper,
            new_version,
            std::chrono::steady_clock::now()
        };
        
        metrics_.writes++;
        
        // Notify listeners
        lock.unlock();
        state_changed_.notify_all();
        notify_listeners(new_zipper, new_version);
        
        return {new_zipper, new_version, true};
    }
    
    // First write wins strategy
    template<typename Op>
    VersionedResult<Zipper> apply_first_write(Op&& operation, uint64_t expected_version) {
        std::unique_lock lock(state_mutex_);
        
        if (current_state_.version != expected_version) {
            metrics_.conflicts++;
            return {current_state_.zipper, current_state_.version, false};
        }
        
        Zipper new_zipper = operation(current_state_.zipper);
        uint64_t new_version = ++global_version_;
        
        current_state_ = State{
            new_zipper,
            new_version,
            std::chrono::steady_clock::now()
        };
        
        metrics_.writes++;
        
        lock.unlock();
        state_changed_.notify_all();
        notify_listeners(new_zipper, new_version);
        
        return {new_zipper, new_version, true};
    }
    
    // Merge strategy
    template<typename Op>
    VersionedResult<Zipper> apply_with_merge(Op&& operation, uint64_t expected_version) {
        std::unique_lock lock(state_mutex_);
        
        Zipper base_zipper = current_state_.zipper;
        uint64_t base_version = current_state_.version;
        
        if (base_version == expected_version) {
            // No conflict, apply directly
            Zipper new_zipper = operation(base_zipper);
            uint64_t new_version = ++global_version_;
            
            current_state_ = State{
                new_zipper,
                new_version,
                std::chrono::steady_clock::now()
            };
            
            metrics_.writes++;
            
            lock.unlock();
            state_changed_.notify_all();
            notify_listeners(new_zipper, new_version);
            
            return {new_zipper, new_version, true};
        }
        
        // Conflict detected, attempt merge
        if (!merge_function_) {
            metrics_.conflicts++;
            return {base_zipper, base_version, false};
        }
        
        lock.unlock();  // Release lock during operation
        
        Zipper proposed = operation(base_zipper);
        
        lock.lock();
        Zipper merged = merge_function_(current_state_.zipper, proposed);
        uint64_t new_version = ++global_version_;
        
        current_state_ = State{
            merged,
            new_version,
            std::chrono::steady_clock::now()
        };
        
        metrics_.writes++;
        metrics_.conflicts++;
        
        lock.unlock();
        state_changed_.notify_all();
        notify_listeners(merged, new_version);
        
        return {merged, new_version, true};
    }
    
    // Retry with exponential backoff
    template<typename Op>
    VersionedResult<Zipper> apply_with_retry(Op&& operation, uint64_t expected_version) {
        auto backoff = retry_config_.initial_backoff;
        
        for (size_t attempt = 0; attempt <= retry_config_.max_retries; ++attempt) {
            if (attempt > 0) {
                std::this_thread::sleep_for(backoff);
                backoff = std::chrono::milliseconds(
                    static_cast<long>(backoff.count() * retry_config_.backoff_multiplier)
                );
                metrics_.retries++;
            }
            
            std::unique_lock lock(state_mutex_);
            
            if (current_state_.version == expected_version || attempt == retry_config_.max_retries) {
                Zipper new_zipper = operation(current_state_.zipper);
                uint64_t new_version = ++global_version_;
                
                current_state_ = State{
                    new_zipper,
                    new_version,
                    std::chrono::steady_clock::now()
                };
                
                metrics_.writes++;
                
                lock.unlock();
                state_changed_.notify_all();
                notify_listeners(new_zipper, new_version);
                
                return {new_zipper, new_version, true};
            }
            
            // Update expected version for next attempt
            expected_version = current_state_.version;
        }
        
        metrics_.conflicts++;
        return {current_state_.zipper, current_state_.version, false};
    }
    
    // Notify change listeners
    void notify_listeners(const Zipper& z, uint64_t version) {
        std::lock_guard lock(listeners_mutex_);
        for (const auto& listener : change_listeners_) {
            // Run listeners asynchronously to avoid blocking
            std::thread([listener, z, version]() {
                listener(z, version);
            }).detach();
        }
    }
    
public:
    explicit ConcurrentZipper(const Zipper& initial)
        : current_state_{initial, 0, std::chrono::steady_clock::now()} {}
    
    // Configure conflict resolution
    void set_conflict_strategy(ConflictStrategy strategy) {
        conflict_strategy_ = strategy;
    }
    
    void set_merge_function(std::function<Zipper(const Zipper&, const Zipper&)> f) {
        merge_function_ = f;
        conflict_strategy_ = ConflictStrategy::Merge;
    }
    
    void configure_retry(size_t max_retries, std::chrono::milliseconds initial_backoff, double multiplier) {
        retry_config_.max_retries = max_retries;
        retry_config_.initial_backoff = initial_backoff;
        retry_config_.backoff_multiplier = multiplier;
    }
    
    // Read operations (lock-free with shared_mutex)
    VersionedResult<Zipper> read() const {
        std::shared_lock lock(state_mutex_);
        metrics_.reads++;
        return {current_state_.zipper, current_state_.version, true};
    }
    
    VersionedResult<node_type> read_focus() const {
        std::shared_lock lock(state_mutex_);
        metrics_.reads++;
        return {current_state_.zipper.focus(), current_state_.version, true};
    }
    
    VersionedResult<handle> read_root() const {
        std::shared_lock lock(state_mutex_);
        metrics_.reads++;
        return {current_state_.zipper.root(), current_state_.version, true};
    }
    
    // Write operations with optimistic concurrency
    template<typename Op>
    VersionedResult<Zipper> update(Op&& operation, std::optional<uint64_t> expected_version = std::nullopt) {
        uint64_t version = expected_version.value_or(read().version);
        return apply_with_strategy(std::forward<Op>(operation), version);
    }
    
    // Compare-and-swap operation
    VersionedResult<bool> compare_and_swap(
        const Zipper& expected,
        const Zipper& desired
    ) {
        std::unique_lock lock(state_mutex_);
        
        // Check if current matches expected (using root comparison)
        if (&current_state_.zipper.root().get() != &expected.root().get()) {
            return {false, current_state_.version, false};
        }
        
        uint64_t new_version = ++global_version_;
        current_state_ = State{
            desired,
            new_version,
            std::chrono::steady_clock::now()
        };
        
        metrics_.writes++;
        
        lock.unlock();
        state_changed_.notify_all();
        notify_listeners(desired, new_version);
        
        return {true, new_version, true};
    }
    
    // Async operations
    std::future<VersionedResult<Zipper>> update_async(
        std::function<Zipper(const Zipper&)> operation,
        std::optional<uint64_t> expected_version = std::nullopt
    ) {
        return std::async(std::launch::async, [this, operation, expected_version]() {
            return update(operation, expected_version);
        });
    }
    
    // Wait for specific version
    std::optional<Zipper> wait_for_version(
        uint64_t target_version,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(0)
    ) const {
        std::shared_lock lock(state_mutex_);
        
        auto predicate = [this, target_version]() {
            return current_state_.version >= target_version;
        };
        
        if (timeout.count() > 0) {
            if (!state_changed_.wait_for(lock, timeout, predicate)) {
                return std::nullopt;  // Timeout
            }
        } else {
            state_changed_.wait(lock, predicate);
        }
        
        return current_state_.zipper;
    }
    
    // Wait for any change
    Zipper wait_for_change(uint64_t after_version) const {
        std::shared_lock lock(state_mutex_);
        state_changed_.wait(lock, [this, after_version]() {
            return current_state_.version > after_version;
        });
        return current_state_.zipper;
    }
    
    // Subscribe to changes
    size_t add_listener(std::function<void(const Zipper&, uint64_t)> listener) {
        std::lock_guard lock(listeners_mutex_);
        change_listeners_.push_back(listener);
        return change_listeners_.size() - 1;
    }
    
    void remove_listener(size_t index) {
        std::lock_guard lock(listeners_mutex_);
        if (index < change_listeners_.size()) {
            change_listeners_.erase(change_listeners_.begin() + index);
        }
    }
    
    // Batch operations with single lock
    template<typename... Ops>
    VersionedResult<Zipper> batch_update(Ops&&... operations) {
        std::unique_lock lock(state_mutex_);
        
        Zipper result = current_state_.zipper;
        
        // Apply all operations in sequence
        ((result = operations(result)), ...);
        
        uint64_t new_version = ++global_version_;
        current_state_ = State{
            result,
            new_version,
            std::chrono::steady_clock::now()
        };
        
        metrics_.writes++;
        
        lock.unlock();
        state_changed_.notify_all();
        notify_listeners(result, new_version);
        
        return {result, new_version, true};
    }
    
    // Get metrics
    struct MetricsSnapshot {
        uint64_t reads;
        uint64_t writes;
        uint64_t conflicts;
        uint64_t retries;
        double conflict_rate;
        double retry_rate;
    };
    
    MetricsSnapshot get_metrics() const {
        uint64_t r = metrics_.reads.load();
        uint64_t w = metrics_.writes.load();
        uint64_t c = metrics_.conflicts.load();
        uint64_t rt = metrics_.retries.load();
        
        double conflict_rate = w > 0 ? (double)c / w : 0.0;
        double retry_rate = w > 0 ? (double)rt / w : 0.0;
        
        return {r, w, c, rt, conflict_rate, retry_rate};
    }
    
    // Reset metrics
    void reset_metrics() {
        metrics_.reads = 0;
        metrics_.writes = 0;
        metrics_.conflicts = 0;
        metrics_.retries = 0;
    }
    
    // Get current version
    uint64_t version() const {
        std::shared_lock lock(state_mutex_);
        return current_state_.version;
    }
};

// Convenience factory
template<typename Zipper>
ConcurrentZipper<Zipper> make_concurrent(const Zipper& z) {
    return ConcurrentZipper<Zipper>(z);
}

} // namespace zipper

#endif // ZIPPER_WITH_CONCURRENCY