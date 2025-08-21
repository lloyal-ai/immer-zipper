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

// ============================================================================
// Facade Pattern - Two Modes for Different Use Cases
// ============================================================================
// ImmutableImmerZipper (default): Simple, immutable semantics - every operation
//                                  returns a new instance, no shared state
// SharedImmerZipper (opt-in): Collaborative editing - multiple handles share
//                             the same state, changes visible across handles
//
// Choose based on your needs:
// - Use ImmutableImmerZipper (ImmerZipper alias) for most cases
// - Use SharedImmerZipper when you need shared/collaborative semantics

#include "facade/immutable_immer_zipper.hpp"
#include "facade/shared_immer_zipper.hpp"

// Old ImmerZipper is now deprecated - use ImmutableImmerZipper or SharedImmerZipper
// Keeping the include for now but it should not be used
// #include "facade/immer_zipper.hpp"  // DEPRECATED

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