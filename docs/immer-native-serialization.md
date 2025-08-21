# Immer Native Serialization Plan

## Executive Summary

Our current `serialization.hpp` module is fundamentally broken - it saves tree structure but NOT node data. We need to completely rewrite it using immer's built-in persistence features (`immer::persist`) which properly handles structural sharing, pools, and actual data serialization.

## Current Problems

### 1. **Critical Data Loss Bug**
- `serialization.hpp` line 266: Creates empty nodes during deserialization
- No `deserialize_node` method in NodeTraits means ALL node data is lost
- Test failure: Node with value 999 comes back as default-constructed (value 0)

### 2. **Reinventing the Wheel**
- Manually implementing node deduplication (lines 107-136)
- Custom ID mapping system instead of immer's pools
- Not preserving structural sharing properly
- ~500 lines of broken code when immer already provides this

### 3. **Missing Immer Features**
- Not using `immer::persist::cereal_save_with_pools`
- Not using `immer::persist::cereal_load_with_pools`
- Not leveraging automatic pool generation
- Missing policy-based customization

## Immer's Native Serialization Features

### Core Components (from immer docs)

1. **Pools**
   - Automatically deduplicate shared nodes
   - Preserve structural sharing across sessions
   - Generated during serialization

2. **Policies**
   - Control which containers to serialize
   - Define pool naming strategies
   - Customize save/load behaviors

3. **Cereal Integration**
   - Built-in support for JSON/Binary archives
   - Automatic handling of complex structures
   - Type-safe serialization

## Implementation Plan

### Phase 1: Create New `persistence.hpp` Module

```cpp
#pragma once

#include <immer/persist/cereal/cereal.hpp>
#include <immer/persist/xxhash/xxhash.hpp>
#include <cereal/archives/json.hpp>
#include <cereal/archives/binary.hpp>

namespace zipper {

// Custom policy for zipper serialization
template<typename Node>
struct ZipperPersistPolicy {
    // Define which containers get pooled
    template<typename T>
    static constexpr bool should_pool = 
        std::is_same_v<T, immer::vector<immer::box<Node>>> ||
        std::is_same_v<T, immer::box<Node>>;
    
    // Pool naming strategy
    static std::string pool_name(const std::type_info& type) {
        if (type == typeid(immer::vector<immer::box<Node>>)) {
            return "node_children";
        }
        if (type == typeid(immer::box<Node>)) {
            return "nodes";
        }
        return "unknown";
    }
};

// Zipper state for persistence
template<typename Zipper>
struct PersistentZipperState {
    using Node = typename Zipper::node_type;
    
    // The actual data we need to persist
    immer::box<Node> root;
    immer::box<Node> focus;
    immer::vector<size_t> path;  // Index path from root to focus
    std::string session_id;
    
    // Cereal serialization
    template<class Archive>
    void serialize(Archive& ar) {
        ar(CEREAL_NVP(root),
           CEREAL_NVP(focus),
           CEREAL_NVP(path),
           CEREAL_NVP(session_id));
    }
};

}
```

### Phase 2: Implement Save/Load Functions

```cpp
template<typename Zipper>
class PersistentSession {
public:
    using Node = typename Zipper::node_type;
    using Policy = ZipperPersistPolicy<Node>;
    
    static void save(const Zipper& zipper, 
                     const std::string& path,
                     const std::string& session_id) {
        
        // Create state object
        PersistentZipperState<Zipper> state;
        state.root = zipper.root();
        state.focus = zipper.focus_handle();
        state.path = zipper.index_path();
        state.session_id = session_id;
        
        // Use immer's native serialization with pools
        std::ofstream os(path, std::ios::binary);
        auto archives = immer::persist::cereal_save_with_pools<Policy>(
            os, 
            state
        );
        
        // Pools are automatically handled!
    }
    
    static Zipper load(const std::string& path) {
        std::ifstream is(path, std::ios::binary);
        
        // Load with pools - structural sharing preserved!
        auto [state, pools] = immer::persist::cereal_load_with_pools<
            PersistentZipperState<Zipper>,
            Policy
        >(is);
        
        // Reconstruct zipper from loaded state
        Zipper result{state.root};
        
        // Navigate to saved focus position
        for (size_t idx : state.path) {
            result = result.down(idx);
        }
        
        return result;
    }
};
```

### Phase 3: Node Serialization Requirements

For nodes to work with immer::persist, they need:

```cpp
struct CalNode {
    std::string id;
    int value;
    immer::vector<immer::box<CalNode>> children_;
    
    // Required for immer
    auto children() const { return children_; }
    auto with_children(auto ch) const { 
        return CalNode{id, value, std::move(ch)}; 
    }
    
    // Required for cereal
    template<class Archive>
    void serialize(Archive& ar) {
        ar(CEREAL_NVP(id), 
           CEREAL_NVP(value),
           CEREAL_NVP(children_));
    }
};
```

### Phase 4: Advanced Pool Customization

```cpp
// Custom pool transformation for optimization
template<typename Node>
struct OptimizedPoolPolicy {
    // Use xxhash for better performance
    using hash_t = immer::persist::xxhash;
    
    // Custom container transformation
    template<typename Container>
    auto transform_container(const Container& c) {
        // Could compress, encrypt, or transform containers
        return c;
    }
    
    // Control pool granularity
    static constexpr size_t min_pool_size = 10;
    static constexpr size_t max_pool_depth = 100;
};
```

### Phase 5: Integration with Calibrate (FUTURE WORK ONLY)

```cpp
namespace calibrate {

// CalSession persistence using immer native features
class CalSessionPersistence {
public:
    template<typename Node>
    static void checkpoint(const CalSession<Node>& session, 
                          const std::string& path) {
        // Create snapshot of current state
        auto snapshot = session.current();
        
        // Prepare for serialization
        struct CalState {
            immer::box<zipper::Zipper<Node>> zipper;
            uint64_t version;
            std::string checkpoint_id;
            
            template<class Archive>
            void serialize(Archive& ar) {
                ar(zipper, version, checkpoint_id);
            }
        };
        
        CalState state{
            immer::box<zipper::Zipper<Node>>(snapshot),
            session.version(),
            generate_checkpoint_id()
        };
        
        // Save with full structural sharing preservation
        auto json_out = std::ofstream(path);
        auto archives = immer::persist::cereal_save_with_pools<
            immer::persist::hana_struct_auto_policy
        >(json_out, state);
    }
    
    template<typename Node>
    static CalSession<Node> restore(const std::string& path) {
        // Load with pools to maintain structural sharing
        auto json_in = std::ifstream(path);
        auto [state, pools] = immer::persist::cereal_load_with_pools<
            CalState,
            immer::persist::hana_struct_auto_policy
        >(json_in);
        
        // Reconstruct session with loaded state
        return CalSession<Node>(*state.zipper, state.version);
    }
};

}
```

## Benefits of Native Approach

1. **Actually Works** - Node data is properly serialized/deserialized
2. **Structural Sharing** - Preserved across sessions (huge memory savings)
3. **Performance** - Pools deduplicate automatically
4. **Less Code** - ~50 lines vs ~500 lines of broken custom code
5. **Maintained** - Part of immer library, not our responsibility
6. **Type Safety** - Cereal provides compile-time checking

## Migration Strategy

1. **Keep old module temporarily** - Mark as deprecated
2. **Create new `persistence.hpp`** - Using immer::persist
3. **Fix TestNode** - Add proper serialize() method
4. **Update tests** - Use new persistence API
5. **Verify Calibrate integration** - CalSession checkpointing
6. **Remove old module** - Once all tests pass

## Testing Requirements

1. **Round-trip test** - Save and load preserves all data
2. **Structural sharing test** - Verify pools work correctly
3. **Large tree test** - Performance with deep structures
4. **Version compatibility** - Schema evolution handling
5. **Calibrate integration** - CalSession checkpoint/restore

## Success Criteria

- [ ] TestNode with value 999 loads back as 999 (not 0!)
- [ ] Structural sharing verified via pointer comparison
- [ ] File size reduced via pool deduplication
- [ ] CalSession can checkpoint/restore mid-computation
- [ ] Performance metrics: <100ms for 10MB trees

## References

- [Immer Persistence Docs](https://sinusoid.es/immer/persist-serialization.html)
- [Cereal Serialization](https://uscilab.github.io/cereal/)
- [Immer Persist API](https://github.com/arximboldi/immer/tree/master/immer/persist)

## Note for Context Recovery

If context is lost, this plan shows:
1. Current serialization is BROKEN (creates empty nodes)
2. Solution: Use immer::persist native features
3. Key APIs: `cereal_save_with_pools`, `cereal_load_with_pools`
4. Calibrate needs this for CalSession persistence
5. ~10x less code, actually works