# Known Issues

## 1. History Sliding Window Not Enforcing Max Size

### Description
The `History::push()` method's sliding window mechanism does not properly limit the number of stored states to the configured maximum. When `max_` is set to 5, the history can grow unbounded (100+ states) instead of maintaining only the 5 most recent states.

### Location
- File: `include/zipper/core/history.hpp`
- Method: `History::push(const T& state)`
- Lines: 32-47

### Impact
- **Memory**: History can consume more memory than expected
- **Performance**: Minimal impact - tree-level structural sharing still works correctly
- **Functionality**: Undo/redo operations work correctly despite the size issue

### Technical Details
The sliding window logic attempts to keep only the most recent `max_` elements when the size exceeds the limit, but the implementation doesn't actually enforce this constraint. The code rebuilds the vector but still results in unbounded growth.

```cpp
// Current implementation (lines 32-47)
if (states_.size() > max_) {
    // This block doesn't actually limit size correctly
    immer::vector<T> new_states;
    size_t start_idx = states_.size() - max_;
    for (size_t i = start_idx; i < states_.size(); ++i) {
        new_states = new_states.push_back(states_[i]);
    }
    states_ = std::move(new_states);
    index_ = states_.size() - 1;
} else {
    ++index_;
}
```

### Important Note
**Structural sharing at the tree level is NOT affected**. Benchmark results show excellent performance (13-20M ops/sec for navigation, ~470K-2.6M ops/sec for modifications) because the `immer::box` handles properly maintain structural sharing of the underlying trees. Only the History's vector grows larger than intended.

### Workaround
If memory usage becomes a concern:
1. Manually call `history.clear()` periodically to reset the history
2. Use `history.compact()` to reduce stored states
3. Create a new History instance when needed

### Status
- Identified: 2025-08-17
- Priority: Low (doesn't affect correctness, only memory efficiency)
- Tests: Current tests pass but don't strictly verify size constraints

### Fix Considerations
A proper fix would require:
1. Correctly implementing the sliding window to maintain exactly `max_` states
2. Ensuring the `take()` operation on empty vectors doesn't create undefined behavior
3. Properly handling the index adjustment after dropping old states