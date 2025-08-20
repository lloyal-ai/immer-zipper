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

// Note: For Calibrate users, use #include <calibrate/calibrate.hpp>
// which provides CalSession - the persistent state kernel for agentic decoding

namespace zipper {

// Version information
constexpr const char* version() { return "0.1.0"; }
constexpr const char* description() { 
    return "immer-zipper: Complete zipper with all essential patterns"; 
}

// Core zipper types are available directly:
//   zipper::Zipper<YourNodeType> - Core immutable zipper
//   zipper::History<T> - Undo/redo functionality
//   zipper::ConcurrentZipper<T> - Thread-safe wrapper
//   zipper::SnapshotManager<T> - Snapshot management
//   zipper::TransientZipper<T> - Batch operations
//
// For Calibrate integration with CalSession, use:
//   #include <calibrate/calibrate.hpp>

} // namespace zipper