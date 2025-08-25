cmake_minimum_required(VERSION 3.14)
project(immer-zipper VERSION 0.1.0 LANGUAGES CXX)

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
    $<BUILD_INTERFACE:cereal>
)

# All patterns are always available - no compile definitions needed!
target_compile_features(immer-zipper INTERFACE cxx_std_20)

# Set C++ standard explicitly for better compatibility
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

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
# Tests (simplified - no module combinations!)
# ============================================================================

if(ZIPPER_BUILD_TESTS)
    enable_testing()
    include(CTest)
    
    # Unit tests with Catch2
    if(TARGET Catch2::Catch2WithMain)
        # Main unit test suite
        add_executable(zipper_tests
            tests/test_main.cpp
            tests/unit/test_invariants.cpp
        )
        target_link_libraries(zipper_tests PRIVATE 
            immer-zipper
            Catch2::Catch2WithMain
        )
        target_compile_features(zipper_tests PRIVATE cxx_std_20)
        add_test(NAME zipper_tests COMMAND zipper_tests)
        set_tests_properties(zipper_tests PROPERTIES LABELS "unit;catch2")
    endif()
    
    # Integration Tests
    # Integration smoke test - verifies all patterns are available (Catch2)
    add_executable(test_integration_smoke tests/integration/test_smoke_catch2.cpp)
    target_link_libraries(test_integration_smoke PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_integration_smoke PRIVATE cxx_std_20)
    add_test(NAME integration_smoke COMMAND test_integration_smoke)
    set_tests_properties(integration_smoke PROPERTIES LABELS "integration;smoke;catch2")
    
    # Comprehensive test - OUTDATED API (TransientZipper/BranchingZipper navigation)
    # add_executable(test_integration_comprehensive tests/integration/test_comprehensive.cpp)
    # target_link_libraries(test_integration_comprehensive PRIVATE immer-zipper)
    # add_test(NAME integration_comprehensive COMMAND test_integration_comprehensive)
    
    # Session semantics test - REQUIRES GTEST
    # add_executable(test_session_semantics tests/integration/test_session_semantics.cpp)
    # target_link_libraries(test_session_semantics PRIVATE immer-zipper)
    # add_test(NAME session_semantics COMMAND test_session_semantics)
    
    # Batch helpers test is already using Catch2
    add_executable(test_batch_helpers tests/integration/test_batch_helpers.cpp)
    target_link_libraries(test_batch_helpers PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_batch_helpers PRIVATE cxx_std_20)
    add_test(NAME batch_helpers COMMAND test_batch_helpers)
    set_tests_properties(batch_helpers PROPERTIES LABELS "integration;performance;catch2")
    
    # Micro-beam performance test for Calibrate (simplified Catch2)
    add_executable(test_microbeam tests/performance/test_microbeam_catch2.cpp)
    target_link_libraries(test_microbeam PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_microbeam PRIVATE cxx_std_20)
    add_test(NAME microbeam_performance COMMAND test_microbeam)
    set_tests_properties(microbeam_performance PROPERTIES LABELS "performance;calibrate;catch2")
    
    # Full microbeam performance test (matches original)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/performance/test_microbeam_performance_catch2.cpp)
        add_executable(test_microbeam_full tests/performance/test_microbeam_performance_catch2.cpp)
        target_link_libraries(test_microbeam_full PRIVATE 
            immer-zipper
            Catch2::Catch2WithMain
        )
        target_compile_features(test_microbeam_full PRIVATE cxx_std_20)
        add_test(NAME microbeam_full COMMAND test_microbeam_full)
        set_tests_properties(microbeam_full PROPERTIES LABELS "performance;calibrate;catch2;full")
    endif()
    
    # API Contract Test - verifies exact API surface (Catch2)
    add_executable(test_api_contract tests/api_contract_test_catch2.cpp)
    target_link_libraries(test_api_contract PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_api_contract PRIVATE cxx_std_20)
    add_test(NAME api_contract COMMAND test_api_contract)
    set_tests_properties(api_contract PROPERTIES LABELS "unit;contract;catch2")
    
    # Smoke test - verifies all modules compile and work (Catch2)
    add_executable(test_smoke tests/smoke_test_catch2.cpp)
    target_link_libraries(test_smoke PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_smoke PRIVATE cxx_std_20)
    add_test(NAME smoke_test COMMAND test_smoke)
    set_tests_properties(smoke_test PROPERTIES LABELS "smoke;catch2")
    
    # Persistence test - verifies new persistence module (Catch2)
    add_executable(test_persistence_simple tests/integration/test_persistence_simple_catch2.cpp)
    target_link_libraries(test_persistence_simple PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_persistence_simple PRIVATE cxx_std_20)
    add_test(NAME persistence_simple COMMAND test_persistence_simple)
    set_tests_properties(persistence_simple PROPERTIES LABELS "integration;persistence;catch2")
    
    # Performance tests (Catch2)
    add_executable(test_deep_trees tests/performance/test_deep_trees_catch2.cpp)
    target_link_libraries(test_deep_trees PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_deep_trees PRIVATE cxx_std_20)
    add_test(NAME deep_trees COMMAND test_deep_trees)
    set_tests_properties(deep_trees PROPERTIES LABELS "performance;catch2")
    
    add_executable(test_complex_trees tests/performance/test_complex_trees_catch2.cpp)
    target_link_libraries(test_complex_trees PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_complex_trees PRIVATE cxx_std_20)
    add_test(NAME complex_trees COMMAND test_complex_trees)
    set_tests_properties(complex_trees PROPERTIES LABELS "performance;catch2")
    
    # Benchmark smoke test (only if benchmarks are built) - Catch2
    if(ZIPPER_BUILD_BENCHMARKS)
        add_executable(test_benchmark_smoke tests/integration/test_benchmark_smoke_catch2.cpp)
        target_link_libraries(test_benchmark_smoke PRIVATE 
            immer-zipper
            Catch2::Catch2WithMain
        )
        target_compile_features(test_benchmark_smoke PRIVATE cxx_std_20)
        add_test(NAME benchmark_smoke 
                 COMMAND test_benchmark_smoke
                 WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
        set_tests_properties(benchmark_smoke PROPERTIES LABELS "benchmark;smoke;catch2")
    endif()
    
    # ========================================================================
    # Phase 0 Critical Bug Tests (Expected to FAIL)
    # ========================================================================
    
    # CalSession-style smoke test
    add_executable(test_simulate_cal_session_smoke tests/unit/test_simulate_cal_session_smoke.cpp)
    target_link_libraries(test_simulate_cal_session_smoke PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_simulate_cal_session_smoke PRIVATE cxx_std_20)
    if(IMZ_TRACK_ALLOCS)
        target_compile_definitions(test_simulate_cal_session_smoke PRIVATE IMZ_TRACK_ALLOCS)
    endif()
    add_test(NAME cal_session_smoke COMMAND test_simulate_cal_session_smoke)
    set_tests_properties(cal_session_smoke PROPERTIES 
        LABELS "cal-sim;smoke;phase2"
    )
    
    # Phase 1 SUCCESS: Navigation allocations FIXED
    add_executable(test_zero_alloc tests/performance/test_zero_alloc.cpp)
    target_link_libraries(test_zero_alloc PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_zero_alloc PRIVATE cxx_std_20)
    if(IMZ_TRACK_ALLOCS)
        target_compile_definitions(test_zero_alloc PRIVATE IMZ_TRACK_ALLOCS)
    endif()
    add_test(NAME zero_alloc_navigation COMMAND test_zero_alloc)
    set_tests_properties(zero_alloc_navigation PROPERTIES 
        LABELS "phase1;success"
        # NO LONGER FAILING - Phase 1 fixes this!
    )
    
    # Critical Bug: LeafPatch children() allocation
    add_executable(test_children_contract tests/unit/test_children_contract.cpp)
    target_link_libraries(test_children_contract PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_children_contract PRIVATE cxx_std_20)
    if(IMZ_TRACK_ALLOCS)
        target_compile_definitions(test_children_contract PRIVATE IMZ_TRACK_ALLOCS)
    endif()
    add_test(NAME critical_leafpatch_bug COMMAND test_children_contract)
    set_tests_properties(critical_leafpatch_bug PROPERTIES 
        LABELS "critical;bug;phase0"
        WILL_FAIL TRUE  # Expected to fail in Phase 0
    )
    
    # Performance baseline test
    add_executable(test_baseline tests/performance/test_baseline.cpp)
    target_link_libraries(test_baseline PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_baseline PRIVATE cxx_std_20)
    if(IMZ_TRACK_ALLOCS)
        target_compile_definitions(test_baseline PRIVATE IMZ_TRACK_ALLOCS)
    endif()
    add_test(NAME performance_baseline COMMAND test_baseline)
    set_tests_properties(performance_baseline PROPERTIES LABELS "baseline;performance;phase0")
    
    # Phase 1 Test: Deep navigation (beyond inline capacity)
    add_executable(test_deep_navigation tests/performance/test_deep_navigation.cpp)
    target_link_libraries(test_deep_navigation PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain
    )
    target_compile_features(test_deep_navigation PRIVATE cxx_std_20)
    if(IMZ_TRACK_ALLOCS)
        target_compile_definitions(test_deep_navigation PRIVATE IMZ_TRACK_ALLOCS)
    endif()
    add_test(NAME deep_navigation COMMAND test_deep_navigation)
    set_tests_properties(deep_navigation PROPERTIES LABELS "phase1;overflow;stress")
endif()

# ============================================================================
# Examples
# ============================================================================

if(ZIPPER_BUILD_EXAMPLES)
    add_executable(minimal_example examples/minimal.cpp)
    target_link_libraries(minimal_example PRIVATE immer-zipper)
    
    add_executable(facade_example examples/facade_example.cpp)
    target_link_libraries(facade_example PRIVATE immer-zipper)
endif()

# ============================================================================
# Benchmarks
# ============================================================================

if(ZIPPER_BUILD_BENCHMARKS)
    # Navigation benchmarks
    add_executable(bench_navigation bench/bench_navigation.cpp)
    target_link_libraries(bench_navigation PRIVATE immer-zipper benchmark::benchmark)
    
    # Modification benchmarks
    add_executable(bench_modifications bench/bench_modifications.cpp)
    target_link_libraries(bench_modifications PRIVATE immer-zipper benchmark::benchmark)
    
    # Structural sharing benchmarks
    add_executable(bench_structural bench/bench_structural.cpp)
    target_link_libraries(bench_structural PRIVATE immer-zipper benchmark::benchmark)
    
    # Depth performance benchmarks
    add_executable(bench_depth bench/bench_depth.cpp)
    target_link_libraries(bench_depth PRIVATE immer-zipper benchmark::benchmark)
    
    # Complex tree benchmarks
    add_executable(bench_complex bench/bench_complex.cpp)
    target_link_libraries(bench_complex PRIVATE immer-zipper benchmark::benchmark)
    
    # Main benchmark suite
    add_executable(bench_main bench/bench_main.cpp)
    target_link_libraries(bench_main PRIVATE immer-zipper benchmark::benchmark)
    
    # Structural equality optimization benchmarks
    add_executable(bench_structural_equality bench/bench_structural_equality.cpp)
    target_link_libraries(bench_structural_equality PRIVATE immer-zipper benchmark::benchmark)
    
    # TransientZipper performance benchmarks
    add_executable(bench_transient bench/bench_transient.cpp)
    target_link_libraries(bench_transient PRIVATE immer-zipper benchmark::benchmark)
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

# Phase 2 tests  
if(BUILD_TESTING)
    add_executable(test_focus_preservation tests/unit/test_focus_preservation.cpp)
    target_link_libraries(test_focus_preservation PRIVATE 
        immer-zipper
        Catch2::Catch2WithMain)
    target_compile_features(test_focus_preservation PRIVATE cxx_std_20)
    add_test(NAME focus_preservation COMMAND test_focus_preservation)
    set_tests_properties(focus_preservation PROPERTIES 
        LABELS "phase2;focus;anchor")
endif()
