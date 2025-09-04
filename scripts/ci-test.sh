#!/bin/bash

# CI Test Validation Script
# Simulates GitHub Actions locally for testing

set -e

BUILD_DIR="build-ci-test"
echo "🚀 Starting CI validation..."

# Build the project
echo "Building project with tests..."
cmake --build $BUILD_DIR

cd $BUILD_DIR

# Track test results
TESTS_PASSED=0
TESTS_FAILED=0

# Function to run test and track results
run_test() {
    local test_name=$1
    echo "Running $test_name..."
    if ./$test_name; then
        echo "✅ $test_name PASSED"
        TESTS_PASSED=$((TESTS_PASSED + 1))
    else
        echo "❌ $test_name FAILED"
        TESTS_FAILED=$((TESTS_FAILED + 1))
    fi
    echo ""
}

# Run all available tests
echo "=== Running Correctness Tests ==="
if [ -f "test_navigation_boundaries" ]; then
    run_test "test_navigation_boundaries"
fi

if [ -f "test_overlay_operations" ]; then
    run_test "test_overlay_operations"  
fi

if [ -f "test_focus_preservation_comprehensive" ]; then
    run_test "test_focus_preservation_comprehensive"
fi

if [ -f "test_branching_operations" ]; then
    run_test "test_branching_operations"
fi

if [ -f "test_snapshot_ring" ]; then
    run_test "test_snapshot_ring"
fi

if [ -f "test_history_operations" ]; then
    run_test "test_history_operations"
fi

if [ -f "test_inlined_vector" ]; then
    run_test "test_inlined_vector"
fi

# Summary
echo "=== CI Validation Summary ==="
echo "✅ Tests Passed: $TESTS_PASSED"
echo "❌ Tests Failed: $TESTS_FAILED"

if [ $TESTS_FAILED -eq 0 ]; then
    echo "🎉 All tests passed! CI configuration is ready."
    exit 0
else
    echo "💥 Some tests failed. Please fix issues before CI deployment."
    exit 1
fi