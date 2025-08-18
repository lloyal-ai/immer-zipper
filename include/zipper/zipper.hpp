#pragma once

// ============================================================================
// immer-zipper: A Complete Zipper Implementation with All Essential Patterns
// ============================================================================
// 
// This is the ONLY header you need to include. It provides:
// - Core zipper with auto-commit semantics
// - History/undo/redo functionality
// - Snapshots for efficient versioning
// - Serialization for persistence
// - Transients for batch operations
// - Concurrency support
// - Branching for counterfactual exploration
//
// ALL patterns are ALWAYS available. There are no optional modules.
// ============================================================================

// Core functionality (always included)
#include "core/zipper.hpp"
#include "core/history.hpp"
#include "core/breadcrumb.hpp"
#include "core/traits.hpp"
#include "core/concepts.hpp"
#include "core/zipper_config.hpp"

// All patterns (always included - they're the whole point!)
#include "modules/serialization.hpp"
#include "modules/snapshots.hpp"
#include "modules/transients.hpp"
#include "modules/concurrency.hpp"
#include "modules/branching.hpp"

// Need to include variant for std::monostate
#include <variant>

// Unified facade for simplified usage
// This provides a single handle with all functionality in one object
#include "facade/immer_zipper.hpp"

// Performance helpers for batch operations and value-mode blocks
// Use these for tight loops and performance-critical code
#include "facade/batch_helpers.hpp"

namespace zipper {

// Version information
constexpr const char* version() { return "0.1.0"; }
constexpr const char* description() { 
    return "immer-zipper: Complete zipper with all essential patterns"; 
}

// All types are already in the zipper namespace from the includes above
// No need for aliases - just use them directly!
//
// For simplified usage with a single unified handle, use:
//   zipper::ImmerZipper<YourNodeType>
// or the convenience alias:
//   zipper::IZ<YourNodeType>

} // namespace zipper