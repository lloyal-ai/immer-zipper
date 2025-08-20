#pragma once

// ============================================================================
// Calibrate: Agentic Decoding with Type-0 Semantic Validation
// ============================================================================
//
// This header provides everything needed for Calibrate integration:
// - CalSession: Persistent state kernel with O(depth) edits
// - Session helpers: Performance-optimized batch operations
// - All ImmerZipper functionality via transitive includes
//
// Usage:
//   #include <calibrate/calibrate.hpp>
//
//   using S = calibrate::CalSession<MyNode>;
//   auto session = S::from_root(root);
//   
//   // Hot-path optimized for CalKernel validators
//   auto sv = session.fork_value();  // Lock-free
//   auto sx = calibrate::value_mode(session, [](auto z) {
//       return z.apply(proposal).validate();
//   });
//
// ============================================================================

// Core ImmerZipper functionality
#include "../zipper/zipper.hpp"

// CalSession: Persistent state kernel for Calibrate
#include "session/cal_session.hpp"

// Performance helpers for CalKernel hot-path
#include "session/session_helpers.hpp"

namespace calibrate {

// Version information for Calibrate integration
constexpr const char* version() { return "0.1.0-calibrate"; }
constexpr const char* description() { 
    return "CalSession: Persistent state kernel for Calibrate agentic decoding"; 
}

// CalSession is the primary interface for Calibrate
// Use CS<T> for convenience or CalSession<T> for clarity

} // namespace calibrate