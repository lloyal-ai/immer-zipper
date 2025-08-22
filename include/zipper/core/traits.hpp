#pragma once

#include "concepts.hpp"
#include <optional>
#include <cstddef>
#include <string>

// Forward declaration to avoid pulling <immer/box.hpp> here
// Note: immer::box actually has 2 template parameters
namespace immer { 
    template<class T, class MemoryPolicy> struct box; 
}

namespace zipper {

// ============================================================================
// NodeTraits - Extensibility point for node-specific behavior
// ============================================================================

// Default traits; specialize per Node for advanced modules (serialization/snapshots).
template<class Node>
struct NodeTraits {
    using model = NodeModel<Node>;
    
    // CRITICAL: Only true if handle is stable (e.g., immer::box, shared_ptr)
    static constexpr bool supports_pointer_identity = false;
    
    // Feature detection
    static constexpr bool has_id = false;
    static constexpr bool has_hash = false;
    static constexpr bool has_type = false;
    static constexpr bool has_structural_equality = false;

    // Optional stable ID for persistence; default: none.
    static std::optional<std::string> get_id(const Node&) { 
        return std::nullopt; 
    }
    
    static std::optional<std::size_t> get_hash(const Node&) { 
        return std::nullopt; 
    }
    
    static std::optional<std::string> get_type(const Node&) { 
        return std::nullopt; 
    }

    // The following are required by the serialization/snapshots modules.
    // Provide weak defaults so core compiles even if not specialized.
    static std::size_t get_structural_hash(const Node&) { 
        return 0; 
    }
    
    static bool structurally_equal(const Node&, const Node&) { 
        return false; 
    }
    
    // For hash collision handling - only valid if supports_pointer_identity
    static bool pointer_equal(const Node& a, const Node& b) {
        if constexpr (supports_pointer_identity) {
            return std::addressof(a) == std::addressof(b);
        } else {
            return false;  // Fall back to structural equality
        }
    }
    
    // Unified handle equality that works with any handle type
    template<typename Handle>
    static bool handle_equal(const Handle& a, const Handle& b) {
        if constexpr (supports_pointer_identity) {
            // Use pointer comparison if stable
            return HandleAccess<Node>::pointer_equal(a, b);
        } else {
            // Fall back to structural equality
            return structurally_equal(
                HandleAccess<Node>::deref(a),
                HandleAccess<Node>::deref(b)
            );
        }
    }
};

// ============================================================================
// Example specialization for immer::box nodes (DEBUG ONLY)
// ============================================================================

// NOTE: This is a basic example that uses pointer identity for hashing.
// For production use with serialization/snapshots, you MUST specialize
// NodeTraits for your specific Node type (not the box wrapper) with proper
// structural_hash and structurally_equal that reflect actual content.

#ifdef ZIPPER_DEBUG_TRAITS
template<typename T>
struct NodeTraits<immer::box<T>> {
    using model = NodeModel<immer::box<T>>;
    
    // immer::box provides stable pointer identity
    static constexpr bool supports_pointer_identity = true;
    
    // Delegate to inner type's traits if available
    static constexpr bool has_id = false;  // Override as needed
    static constexpr bool has_hash = false;
    static constexpr bool has_type = false;
    static constexpr bool has_structural_equality = false;
    
    static std::optional<std::string> get_id(const immer::box<T>& box) {
        // Could delegate to T's id if it has one
        return std::nullopt;
    }
    
    // WARNING: This uses pointer address which breaks serialization/snapshots!
    // Override with proper structural hash for production use.
    static std::size_t get_structural_hash(const immer::box<T>& box) {
        return std::hash<void*>{}(box.get());
    }
    
    static bool structurally_equal(const immer::box<T>& a, const immer::box<T>& b) {
        // For boxes, pointer equality is sufficient for debugging
        return a.get() == b.get();
    }
    
    static bool pointer_equal(const immer::box<T>& a, const immer::box<T>& b) {
        return a.get() == b.get();
    }
};
#endif // ZIPPER_DEBUG_TRAITS

} // namespace zipper