cmake_minimum_required(VERSION 3.14)
project(immer-zipper VERSION 2.0.0 LANGUAGES CXX)

# Set C++ standard globally BEFORE any dependencies (required for Abseil 20250814.0+)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ============================================================================
# Options (only for tests/examples/benchmarks, NOT for modules!)
# ============================================================================

# Only build tests/examples/benchmarks if this is the main project
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    option(ZIPPER_BUILD_TESTS "Build tests" ON)
    option(ZIPPER_BUILD_EXAMPLES "Build examples" ON)
    option(ZIPPER_BUILD_BENCHMARKS "Build benchmarks" OFF)
    option(ZIPPER_ENABLE_COVERAGE "Enable code coverage reporting" OFF)
    option(IMZ_TRACK_ALLOCS "Enable allocation tracking for tests" OFF)
else()
    option(ZIPPER_BUILD_TESTS "Build tests" OFF)
    option(ZIPPER_BUILD_EXAMPLES "Build examples" OFF)
    option(ZIPPER_BUILD_BENCHMARKS "Build benchmarks" OFF)
    option(ZIPPER_ENABLE_COVERAGE "Enable code coverage reporting" OFF)
    option(IMZ_TRACK_ALLOCS "Enable allocation tracking for tests" OFF)
endif()

# ============================================================================
# Build Type Configuration
# ============================================================================

# Enforce Release mode for benchmarks to ensure valid performance measurements
if(ZIPPER_BUILD_BENCHMARKS)
    if(NOT CMAKE_BUILD_TYPE)
        message(STATUS "CMAKE_BUILD_TYPE not set - defaulting to Release for benchmarks")
        set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
    elseif(NOT CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
        message(WARNING 
            "\n===========================================================\n"
            "WARNING: Benchmarks built in ${CMAKE_BUILD_TYPE} mode!\n"
            "Performance measurements will be invalid.\n"
            "Recommend: cmake -DCMAKE_BUILD_TYPE=Release\n"
            "===========================================================\n")
    endif()
endif()

# Warn if no build type specified (except for multi-config generators)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    message(WARNING 
        "CMAKE_BUILD_TYPE not specified. Defaulting to Debug.\n"
        "For optimal performance use: cmake -DCMAKE_BUILD_TYPE=Release")
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Build type" FORCE)
endif()

# ============================================================================
# Sanitizer Configuration - ONLY for debugging specific tests
# ============================================================================
option(ZIPPER_ENABLE_SANITIZERS "Enable sanitizers for correctness tests ONLY (incompatible with benchmarks)" OFF)

# CRITICAL SAFETY: Sanitizers and benchmarks are mutually exclusive
if(ZIPPER_ENABLE_SANITIZERS AND ZIPPER_BUILD_BENCHMARKS)
    message(FATAL_ERROR 
        "\nFATAL: Cannot enable sanitizers and benchmarks in the same build!\n"
        "Sanitizers cause 2-5x performance degradation and invalidate benchmark results.\n\n"
        "Use separate build directories:\n"
        "  cmake -B build          -DZIPPER_BUILD_BENCHMARKS=ON   # For benchmarks\n"
        "  cmake -B build_sanitized -DZIPPER_ENABLE_SANITIZERS=ON # For sanitized tests\n")
endif()

# SAFETY: No sanitizers in Release builds
if(ZIPPER_ENABLE_SANITIZERS AND CMAKE_BUILD_TYPE STREQUAL "Release")
    message(FATAL_ERROR 
        "\nFATAL: Sanitizers cannot be enabled in Release builds!\n"
        "Sanitizers are for debugging only and severely impact performance.\n")
endif()

# NO MORE MODULE FLAGS! Everything is always included.

# ============================================================================
# Dependencies
# ============================================================================

include(FetchContent)

# Fetch immer if not available
# Disable immer's tests and tools to avoid dependency issues
set(immer_BUILD_TESTS OFF CACHE BOOL "")
set(immer_BUILD_EXAMPLES OFF CACHE BOOL "")
set(immer_BUILD_DOCS OFF CACHE BOOL "")
set(immer_BUILD_EXTRAS OFF CACHE BOOL "")
set(DISABLE_FREE_LIST_TESTS ON CACHE BOOL "")

FetchContent_Declare(
    immer
    GIT_REPOSITORY https://github.com/arximboldi/immer.git
    GIT_TAG v0.8.1
)
FetchContent_MakeAvailable(immer)

# ALWAYS include cereal for serialization (no longer optional!)
set(SKIP_PERFORMANCE_COMPARISON ON CACHE BOOL "")
set(BUILD_SANDBOX OFF CACHE BOOL "")
set(BUILD_DOC OFF CACHE BOOL "")
set(BUILD_TESTS OFF CACHE BOOL "")
FetchContent_Declare(
    cereal
    GIT_REPOSITORY https://github.com/USCiLab/cereal.git
    GIT_TAG v1.3.2
)
FetchContent_MakeAvailable(cereal)

# Optional: Catch2 for tests
if(ZIPPER_BUILD_TESTS)
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.4.0
    )
    FetchContent_MakeAvailable(Catch2)
endif()

# Abseil is now required for InlinedVector in the main library
# Use latest Abseil LTS compatible with modern C++17/20 compilers
set(ABSL_PROPAGATE_CXX_STD ON CACHE BOOL "" FORCE)
set(ABSL_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(ABSL_BUILD_TEST_HELPERS OFF CACHE BOOL "" FORCE)
# Ensure C++20 for Abseil - force via compiler flags for Apple Clang compatibility
set(CMAKE_CXX_STANDARD 20 CACHE STRING "" FORCE)
set(CMAKE_CXX_STANDARD_REQUIRED ON CACHE BOOL "" FORCE)
if(CMAKE_CXX_COMPILER_ID MATCHES "AppleClang")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c++20")
endif()

FetchContent_Declare(
    absl
    GIT_REPOSITORY https://github.com/abseil/abseil-cpp.git
    GIT_TAG 20250814.0  # Latest LTS (Aug 2025) - requires C++17, compatible with GCC-13/Clang-18
)


FetchContent_MakeAvailable(absl)

# Optional: Google Benchmark for performance testing
if(ZIPPER_BUILD_BENCHMARKS)
    FetchContent_Declare(
        benchmark
        GIT_REPOSITORY https://github.com/google/benchmark.git
        GIT_TAG v1.8.3
    )
    set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(benchmark)
endif()

# ============================================================================
# Protected Sanitizer Configuration
# ============================================================================
if(ZIPPER_ENABLE_SANITIZERS)
    # Verify compiler support
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU|AppleClang")
        message(FATAL_ERROR 
            "\nSanitizers require Clang or GCC compiler.\n"
            "Current compiler: ${CMAKE_CXX_COMPILER_ID}\n")
    endif()
    
    # Define sanitizer flags
    set(SANITIZER_COMPILE_FLAGS 
        -fsanitize=address,undefined
        -fno-omit-frame-pointer
        -fno-optimize-sibling-calls
        -g
        -O1  # Lower optimization for better stack traces
    )
    
    set(SANITIZER_LINK_FLAGS
        -fsanitize=address,undefined
    )
    
    # CRITICAL: Whitelist of targets allowed to have sanitizers
    # Benchmarks are NEVER in this list
    set(SANITIZER_ALLOWED_TARGETS
        test_navigation_boundaries
        test_overlay_operations
        test_branching_operations
        test_snapshot_ring
        test_focus_preservation_comprehensive
        test_guard_clamped_telemetry
        test_structural_sharing_validation
        test_history_operations
        # NEVER: test_sprint0_complete, test_sprint1_complete, test_sprint3*_complete (contain benchmarks!)
        # NEVER: bench_navigation, bench_* or anything with benchmarks
    )
    
    # Protected function to apply sanitizers with safety checks
    function(apply_sanitizers_safe target)
        # SAFETY CHECK 1: Target must be in whitelist
        list(FIND SANITIZER_ALLOWED_TARGETS ${target} target_index)
        if(${target_index} EQUAL -1)
            message(FATAL_ERROR 
                "\nFATAL: Target '${target}' is not in the sanitizer whitelist!\n"
                "Only these targets can have sanitizers: ${SANITIZER_ALLOWED_TARGETS}\n")
        endif()
        
        # SAFETY CHECK 2: Target name cannot contain "bench"
        string(TOLOWER ${target} target_lower)
        if(${target_lower} MATCHES "bench")
            message(FATAL_ERROR 
                "\nFATAL: Attempted to apply sanitizers to benchmark target '${target}'!\n"
                "Benchmarks must NEVER have sanitizers applied.\n")
        endif()
        
        # Apply sanitizer flags to the target
        target_compile_options(${target} PRIVATE ${SANITIZER_COMPILE_FLAGS})
        target_link_options(${target} PRIVATE ${SANITIZER_LINK_FLAGS})
        
        # Add compile definition for runtime checks
        target_compile_definitions(${target} PRIVATE SANITIZERS_ENABLED=1)
        
        message(STATUS "✓ Sanitizers enabled for: ${target}")
    endfunction()
    
    message(STATUS "Sanitizer build enabled - benchmarks disabled for safety")
    message(STATUS "Compiler: ${CMAKE_CXX_COMPILER_ID}")
    message(STATUS "Sanitizer flags: ${SANITIZER_COMPILE_FLAGS}")
else()
    # No-op function when sanitizers are disabled
    function(apply_sanitizers_safe target)
        # Do nothing - sanitizers are disabled
    endfunction()
endif()

# ============================================================================
# Single unified library with ALL patterns (INTERFACE)
# ============================================================================

add_library(immer-zipper INTERFACE)
add_library(immer-zipper::immer-zipper ALIAS immer-zipper)

target_include_directories(immer-zipper INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

# Link ALL dependencies (no longer conditional!)
target_link_libraries(immer-zipper INTERFACE 
    immer
    $<BUILD_INTERFACE:absl::inlined_vector>
    $<BUILD_INTERFACE:cereal>
)

# All patterns are always available - no compile definitions needed!
target_compile_features(immer-zipper INTERFACE cxx_std_20)

# C++ standard is set above before Abseil dependency

# ============================================================================
# Coverage Configuration
# ============================================================================

if(ZIPPER_ENABLE_COVERAGE)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(STATUS "Enabling code coverage reporting")
        
        # Add coverage flags
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} --coverage -g -O0")
        set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} --coverage -g -O0")
        set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} --coverage")
        set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} --coverage")
        
        # Find required tools
        find_program(LCOV lcov)
        find_program(GENHTML genhtml)
        
        if(LCOV AND GENHTML)
            # Add custom target for coverage report
            add_custom_target(coverage
                COMMAND ${LCOV} --directory . --zerocounters
                COMMAND ctest --output-on-failure
                COMMAND ${LCOV} --directory . --capture --output-file coverage.info
                COMMAND ${LCOV} --remove coverage.info '/usr/*' '*/build/_deps/*' --output-file coverage.info
                COMMAND ${GENHTML} coverage.info --output-directory coverage_report
                WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
                COMMENT "Generating coverage report in ${CMAKE_BINARY_DIR}/coverage_report"
            )
        else()
            message(WARNING "lcov/genhtml not found - coverage reports will not be available")
        endif()
    else()
        message(WARNING "Coverage is only supported with GCC or Clang")
    endif()
endif()

# ============================================================================
# Sprint 0 - v2 Tests
# ============================================================================

if(ZIPPER_BUILD_TESTS)
    # # Sprint 0: Memory policy validation (removed - consolidated)
    # add_executable(test_memory_policies_v2 tests/v2/test_memory_policies.cpp)
    # target_link_libraries(test_memory_policies_v2 PRIVATE 
    #     immer-zipper
    #     benchmark::benchmark
    # )
    # target_compile_features(test_memory_policies_v2 PRIVATE cxx_std_20)
    # add_test(NAME sprint0_memory_policies COMMAND test_memory_policies_v2)
    # set_tests_properties(sprint0_memory_policies PROPERTIES LABELS "v2;sprint0")
    
    # # Sprint 0: Complete validation suite (removed - consolidated)
    # add_executable(test_sprint0_validation tests/v2/test_sprint0_validation.cpp)
    # target_link_libraries(test_sprint0_validation PRIVATE 
    #     immer-zipper
    #     benchmark::benchmark
    # )
    # target_compile_features(test_sprint0_validation PRIVATE cxx_std_20)
    # add_test(NAME sprint0_validation COMMAND test_sprint0_validation)
    # set_tests_properties(sprint0_validation PROPERTIES LABELS "v2;sprint0;validation")
    
    # ========================================================================
    # Correctness Tests
    # ========================================================================
    
    # Navigation boundary tests
    add_executable(test_navigation_boundaries tests/correctness/navigation/test_navigation_boundaries.cpp)
    target_link_libraries(test_navigation_boundaries PRIVATE immer-zipper)
    target_compile_features(test_navigation_boundaries PRIVATE cxx_std_20)
    add_test(NAME navigation_boundaries COMMAND test_navigation_boundaries)
    set_tests_properties(navigation_boundaries PROPERTIES LABELS "correctness;navigation")
    
    # Apply sanitizers if enabled (safe - in whitelist)
    apply_sanitizers_safe(test_navigation_boundaries)
    
    # Overlay operation tests  
    add_executable(test_overlay_operations tests/correctness/editing/test_overlay_operations.cpp)
    target_link_libraries(test_overlay_operations PRIVATE immer-zipper)
    target_compile_features(test_overlay_operations PRIVATE cxx_std_20)
    add_test(NAME overlay_operations COMMAND test_overlay_operations)
    set_tests_properties(overlay_operations PROPERTIES LABELS "correctness;editing")
    
    # Apply sanitizers if enabled (safe - in whitelist)
    apply_sanitizers_safe(test_overlay_operations)
    
    # Sprint 3A: Branching correctness tests
    add_executable(test_branching_operations tests/correctness/branching/test_branching_operations.cpp)
    target_link_libraries(test_branching_operations PRIVATE immer-zipper)
    target_compile_features(test_branching_operations PRIVATE cxx_std_20)
    add_test(NAME branching_operations COMMAND test_branching_operations)
    set_tests_properties(branching_operations PROPERTIES LABELS "correctness;branching;sprint3a")
    
    # Apply sanitizers if enabled (safe - correctness test)
    apply_sanitizers_safe(test_branching_operations)
    
    # Sprint 3B: Snapshot ring buffer correctness tests
    add_executable(test_snapshot_ring tests/correctness/snapshots/test_snapshot_ring.cpp)
    target_link_libraries(test_snapshot_ring PRIVATE immer-zipper)
    target_compile_features(test_snapshot_ring PRIVATE cxx_std_20)
    add_test(NAME snapshot_ring COMMAND test_snapshot_ring)
    set_tests_properties(snapshot_ring PROPERTIES LABELS "correctness;snapshots;sprint3b")
    
    # Apply sanitizers if enabled (safe - correctness test)
    apply_sanitizers_safe(test_snapshot_ring)
    
    
    # Focus preservation comprehensive test suite
    add_executable(test_focus_preservation_comprehensive tests/correctness/focus_preservation/test_focus_preservation_comprehensive.cpp)
    target_link_libraries(test_focus_preservation_comprehensive PRIVATE immer-zipper)
    target_compile_features(test_focus_preservation_comprehensive PRIVATE cxx_std_20)
    add_test(NAME focus_preservation_comprehensive COMMAND test_focus_preservation_comprehensive)
    set_tests_properties(focus_preservation_comprehensive PROPERTIES LABELS "correctness;focus_preservation;comprehensive")

    # Guard clamped telemetry validation test
    add_executable(test_guard_clamped_telemetry tests/correctness/focus_preservation/test_guard_clamped_telemetry.cpp)
    target_link_libraries(test_guard_clamped_telemetry PRIVATE immer-zipper)
    target_compile_features(test_guard_clamped_telemetry PRIVATE cxx_std_20)
    add_test(NAME guard_clamped_telemetry COMMAND test_guard_clamped_telemetry)
    set_tests_properties(guard_clamped_telemetry PROPERTIES LABELS "correctness;telemetry;bugfix")

    # Apply sanitizers if enabled (safe - correctness tests)
    apply_sanitizers_safe(test_focus_preservation_comprehensive)
    apply_sanitizers_safe(test_guard_clamped_telemetry)
    
    # ========================================================================
    # Performance Benchmarks (only built when benchmarks are enabled)
    # ========================================================================
    
    if(ZIPPER_BUILD_BENCHMARKS)
        # Sprint 1 navigation benchmarks - PROTECTED FROM SANITIZERS
        add_executable(bench_navigation tests/performance/sprint1/bench_navigation.cpp)
        target_link_libraries(bench_navigation PRIVATE 
            immer-zipper
            benchmark::benchmark
        )
        target_compile_features(bench_navigation PRIVATE cxx_std_20)
    
    # SAFETY: Mark as benchmark to prevent sanitizer contamination
    set_target_properties(bench_navigation PROPERTIES
        IS_BENCHMARK TRUE
        EXCLUDE_FROM_SANITIZERS TRUE
    )
    
        # Add compile-time protection
        target_compile_definitions(bench_navigation PRIVATE
            IS_BENCHMARK_BUILD=1
            NDEBUG  # Ensure assertions are off for accurate measurements
        )
        
        # Sprint 1 production payload benchmarks - PROTECTED FROM SANITIZERS
        add_executable(bench_navigation_production_payloads tests/performance/sprint1/bench_navigation_production_payloads.cpp)
        target_link_libraries(bench_navigation_production_payloads PRIVATE 
            immer-zipper
            benchmark::benchmark
        )
        target_compile_features(bench_navigation_production_payloads PRIVATE cxx_std_20)
        
        # SAFETY: Mark as benchmark to prevent sanitizer contamination
        set_target_properties(bench_navigation_production_payloads PROPERTIES
            IS_BENCHMARK TRUE
            EXCLUDE_FROM_SANITIZERS TRUE
        )
        
        # Add compile-time protection
        target_compile_definitions(bench_navigation_production_payloads PRIVATE
            IS_BENCHMARK_BUILD=1
            NDEBUG  # Ensure assertions are off for accurate measurements
        )
        
        # Sprint 1 update operations benchmarks (exact copy from test_sprint1_complete.cpp)
        add_executable(bench_updates_production_patterns tests/performance/sprint1/bench_updates_production_patterns.cpp)
        target_link_libraries(bench_updates_production_patterns PRIVATE 
            immer-zipper
            benchmark::benchmark
        )
        target_compile_features(bench_updates_production_patterns PRIVATE cxx_std_20)
        
        # SAFETY: Mark as benchmark to prevent sanitizer contamination
        set_target_properties(bench_updates_production_patterns PROPERTIES
            IS_BENCHMARK TRUE
            EXCLUDE_FROM_SANITIZERS TRUE
        )
        
        # Add compile-time protection
        target_compile_definitions(bench_updates_production_patterns PRIVATE
            IS_BENCHMARK_BUILD=1
            NDEBUG  # Ensure assertions are off for accurate measurements
        )
        
        # Focus Preservation Benchmark
        add_executable(bench_focus_preservation_overhead tests/performance/focus_preservation/bench_focus_preservation_overhead.cpp)
        target_link_libraries(bench_focus_preservation_overhead PRIVATE 
            immer-zipper
            benchmark::benchmark
        )
        target_compile_features(bench_focus_preservation_overhead PRIVATE cxx_std_20)
        
        # SAFETY: Mark as benchmark to prevent sanitizer contamination
        set_target_properties(bench_focus_preservation_overhead PROPERTIES
            IS_BENCHMARK TRUE
            EXCLUDE_FROM_SANITIZERS TRUE
        )
        
        # Add compile-time protection
        target_compile_definitions(bench_focus_preservation_overhead PRIVATE
            IS_BENCHMARK_BUILD=1
            NDEBUG  # Ensure assertions are off for accurate measurements
        )
        
        # Sprint 3A: Branching Performance Benchmarks
        add_executable(bench_branching tests/performance/sprint3/bench_branching.cpp)
        target_link_libraries(bench_branching PRIVATE 
            immer-zipper
            benchmark::benchmark
        )
        target_compile_features(bench_branching PRIVATE cxx_std_20)
        
        # SAFETY: Mark as benchmark to prevent sanitizer contamination
        set_target_properties(bench_branching PROPERTIES
            IS_BENCHMARK TRUE
            EXCLUDE_FROM_SANITIZERS TRUE
        )
        
        # Add compile-time protection
        target_compile_definitions(bench_branching PRIVATE
            IS_BENCHMARK_BUILD=1
            NDEBUG  # Ensure assertions are off for accurate measurements
        )
        
        # Sprint 3B: Snapshot Performance Benchmarks  
        add_executable(bench_snapshots tests/performance/sprint3/bench_snapshots.cpp)
        target_link_libraries(bench_snapshots PRIVATE 
            immer-zipper
            benchmark::benchmark
        )
        target_compile_features(bench_snapshots PRIVATE cxx_std_20)
        
        # SAFETY: Mark as benchmark to prevent sanitizer contamination
        set_target_properties(bench_snapshots PROPERTIES
            IS_BENCHMARK TRUE
            EXCLUDE_FROM_SANITIZERS TRUE
        )
        
        # Add compile-time protection
        target_compile_definitions(bench_snapshots PRIVATE
            IS_BENCHMARK_BUILD=1
            NDEBUG  # Ensure assertions are off for accurate measurements
        )
    endif()  # ZIPPER_BUILD_BENCHMARKS
    
    # ========================================================================
    # Integration Tests (Full Sprint Validation)
    # ========================================================================
    
    # Sprint tests contain benchmarks - only build when benchmarks are enabled
    if(ZIPPER_BUILD_BENCHMARKS)
        # Sprint 0 complete validation suite (contains benchmarks - NO SANITIZERS)
        add_executable(test_sprint0_complete tests/integration/test_sprint0_complete.cpp)
    target_link_libraries(test_sprint0_complete PRIVATE 
        immer-zipper
        benchmark::benchmark
    )
    target_compile_features(test_sprint0_complete PRIVATE cxx_std_20)
    add_test(NAME sprint0_complete COMMAND test_sprint0_complete)
    set_tests_properties(sprint0_complete PROPERTIES LABELS "integration;sprint0")
    
    # SAFETY: This test contains benchmarks - NEVER apply sanitizers
    set_target_properties(test_sprint0_complete PROPERTIES
        IS_BENCHMARK TRUE
        EXCLUDE_FROM_SANITIZERS TRUE
    )
    
    # Add compile-time protection
    target_compile_definitions(test_sprint0_complete PRIVATE
        IS_BENCHMARK_BUILD=1
        NDEBUG  # Ensure assertions are off for accurate measurements
    )
    
    # Sprint 1 complete validation suite (contains benchmarks - NO SANITIZERS)
    add_executable(test_sprint1_complete tests/integration/test_sprint1_complete.cpp)
    target_link_libraries(test_sprint1_complete PRIVATE 
        immer-zipper
        benchmark::benchmark
    )
    target_compile_features(test_sprint1_complete PRIVATE cxx_std_20)
    add_test(NAME sprint1_complete COMMAND test_sprint1_complete)
    set_tests_properties(sprint1_complete PROPERTIES LABELS "integration;sprint1")
    
    # SAFETY: This test contains benchmarks - protect from sanitizers
    set_target_properties(test_sprint1_complete PROPERTIES
        IS_BENCHMARK TRUE
        EXCLUDE_FROM_SANITIZERS TRUE
    )
    
        # Add compile-time protection
        target_compile_definitions(test_sprint1_complete PRIVATE
            IS_BENCHMARK_BUILD=1
            NDEBUG  # Ensure assertions are off for accurate measurements
        )
        
        # Sprint 3A complete validation suite (contains benchmarks - NO SANITIZERS)
        add_executable(test_sprint3a_complete tests/integration/test_sprint3a_complete.cpp)
        target_link_libraries(test_sprint3a_complete PRIVATE 
            immer-zipper
            benchmark::benchmark
        )
        target_compile_features(test_sprint3a_complete PRIVATE cxx_std_20)
        add_test(NAME sprint3a_complete COMMAND test_sprint3a_complete)
        set_tests_properties(sprint3a_complete PROPERTIES LABELS "integration;sprint3a")
        
        # SAFETY: This test contains benchmarks - protect from sanitizers
        set_target_properties(test_sprint3a_complete PROPERTIES
            IS_BENCHMARK TRUE
            EXCLUDE_FROM_SANITIZERS TRUE
        )
        
        # Add compile-time protection
        target_compile_definitions(test_sprint3a_complete PRIVATE
            IS_BENCHMARK_BUILD=1
            NDEBUG  # Ensure assertions are off for accurate measurements
        )
        
        # Sprint 3B complete validation suite (contains benchmarks - NO SANITIZERS)
        add_executable(test_sprint3b_complete tests/integration/test_sprint3b_complete.cpp)
        target_link_libraries(test_sprint3b_complete PRIVATE 
            immer-zipper
            benchmark::benchmark
        )
        target_compile_features(test_sprint3b_complete PRIVATE cxx_std_20)
        add_test(NAME sprint3b_complete COMMAND test_sprint3b_complete)
        set_tests_properties(sprint3b_complete PROPERTIES LABELS "integration;sprint3b")
        
        # SAFETY: This test contains benchmarks - protect from sanitizers
        set_target_properties(test_sprint3b_complete PROPERTIES
            IS_BENCHMARK TRUE
            EXCLUDE_FROM_SANITIZERS TRUE
        )
        
        # Add compile-time protection
        target_compile_definitions(test_sprint3b_complete PRIVATE
            IS_BENCHMARK_BUILD=1
            NDEBUG  # Ensure assertions are off for accurate measurements
        )
    endif()  # ZIPPER_BUILD_BENCHMARKS
endif()  # ZIPPER_BUILD_TESTS

# ============================================================================
# Sprint 0 - v2 Benchmarks  
# ============================================================================

if(ZIPPER_BUILD_BENCHMARKS)
    # # Sprint 0: Baseline benchmarks (removed - file missing)
    # add_executable(bench_baseline bench/v2/bench_baseline.cpp)
    # target_link_libraries(bench_baseline PRIVATE 
    #     immer-zipper
    #     benchmark::benchmark
    # )
    # target_compile_features(bench_baseline PRIVATE cxx_std_20)
    
    # # Custom target for Sprint 0 exit criteria
    # add_custom_target(sprint0_exit_criteria
    #     COMMAND bench_baseline --benchmark_format=console --benchmark_repetitions=10
    #     DEPENDS bench_baseline
    #     WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    #     COMMENT "Running Sprint 0 exit criteria benchmarks"
    # )
endif()

# ============================================================================
# Tests - v2 only (v1 has been removed)
# ============================================================================

if(ZIPPER_BUILD_TESTS)
    enable_testing()
    include(CTest)
    
    # Structural Sharing Validation (validate current commit architecture)
    add_executable(test_structural_sharing_validation tests/correctness/sharing/test_structural_sharing_validation.cpp)
    target_link_libraries(test_structural_sharing_validation PRIVATE 
        immer-zipper
    )
    target_compile_features(test_structural_sharing_validation PRIVATE cxx_std_20)
    add_test(NAME structural_sharing_validation COMMAND test_structural_sharing_validation)
    set_tests_properties(structural_sharing_validation PROPERTIES LABELS "correctness;sharing")
    
    # Apply sanitizers to correctness tests (performance is not critical)
    apply_sanitizers_safe(test_structural_sharing_validation)
    
    # History Operations Test Suite (validates all 6 history enabler features)
    add_executable(test_history_operations tests/correctness/history/test_history_operations.cpp)
    target_link_libraries(test_history_operations PRIVATE 
        immer-zipper
    )
    target_compile_features(test_history_operations PRIVATE cxx_std_20)
    add_test(NAME history_operations COMMAND test_history_operations)
    set_tests_properties(history_operations PROPERTIES LABELS "correctness;history;calsession")
    apply_sanitizers_safe(test_history_operations)
    
    # v2 tests will be added in subsequent sprints
    # Sprint 1: Navigation tests
    # Sprint 2: Overlay tests  
    # Sprint 3: Branching tests
    # Sprint 4: Snapshot tests
    # Sprint 5: Persistence tests
endif()

# ============================================================================
# Examples - v2 examples will be added with each sprint
# ============================================================================

if(ZIPPER_BUILD_EXAMPLES)
    # Sprint 1: Navigation example
    # Sprint 2: Overlay/modification example
    # Sprint 3: Branching example
    # Sprint 4: Snapshot/time-travel example
    # Sprint 5: Persistence example
endif()

# ============================================================================
# Benchmarks - v2 benchmarks for each sprint
# ============================================================================

if(ZIPPER_BUILD_BENCHMARKS)
    # Sprint 1: Navigation benchmarks (zero-alloc verification)
    # Sprint 2: Overlay benchmarks (O(n) rebuild verification)
    # Sprint 3: Branching benchmarks (cheap fork verification)
    # Sprint 4: Snapshot benchmarks (ring buffer performance)
    # Sprint 5: Persistence benchmarks (structural sharing preservation)
endif()

# ============================================================================
# Installation
# ============================================================================

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# Install headers
install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

# Install target
install(TARGETS immer-zipper
    EXPORT immer-zipper-targets
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

# Export targets
install(EXPORT immer-zipper-targets
    FILE immer-zipper-targets.cmake
    NAMESPACE immer-zipper::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/immer-zipper
)

# Create config file
configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/immer-zipper-config.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/immer-zipper-config.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/immer-zipper
)

# Create version file
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/immer-zipper-config-version.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

# Install config files
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/immer-zipper-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/immer-zipper-config-version.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/immer-zipper
)

