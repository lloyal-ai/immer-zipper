/**
 * immer-zipper v2.0
 * 
 * Breadcrumb - Simple navigation history element for path tracking
 * Part of Sprint 0 foundation
 */

#pragma once

#include <cstddef>

namespace imz {

/**
 * Breadcrumb tracks the navigation path from root to focus
 * Stored in InlinedVector for zero allocation at shallow depths
 */
template<typename Handle>
struct Breadcrumb {
    Handle parent;      // Parent node reference
    size_t index;       // Index in parent's children
    
    // Default constructor for container compatibility
    Breadcrumb() : parent{}, index(0) {}
    
    Breadcrumb(Handle p, size_t i) 
        : parent(std::move(p))
        , index(i) {}
};

} // namespace imz