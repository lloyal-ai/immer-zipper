#pragma once

// Note: batch_helpers need to be updated for the new ImmutableImmerZipper/SharedImmerZipper split
// For now, these are commented out to avoid compilation errors

#include <functional>

namespace zipper {

// ============================================================================
// Batch/Value-Mode Helpers for Performance-Critical Code
// ============================================================================
// TODO: Update these helpers to work with both ImmutableImmerZipper and SharedImmerZipper
// These helpers implement the recommended patterns from performance analysis:
// 1. Navigate in value space, commit once
// 2. Use batch operations for multiple modifications at same focus
// ============================================================================

// Placeholder implementations - to be updated
// The actual batch operations are now methods on the facades themselves

} // namespace zipper