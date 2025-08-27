cmake_minimum_required(VERSION 3.14)
project(immer-zipper VERSION 2.0.0 LANGUAGES CXX)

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
# Sprint 0 - v2 Tests
# ============================================================================

if(ZIPPER_BUILD_TESTS)
    # # Sprint 0: Memory policy validation (removed - consolidated)
    # add_executable(test_memory_policies_v2 tests/v2/test_memory_policies.cpp)
    # target_link_libraries(test_memory_policies_v2 PRIVATE 
    #     immer-zipper
    #     benchmark::benchmark
    # )
    # target_compile_features(test_memory_policies_v2 PRIVATE cxx_std_17)
    # add_test(NAME sprint0_memory_policies COMMAND test_memory_policies_v2)
    # set_tests_properties(sprint0_memory_policies PROPERTIES LABELS "v2;sprint0")
    
    # # Sprint 0: Complete validation suite (removed - consolidated)
    # add_executable(test_sprint0_validation tests/v2/test_sprint0_validation.cpp)
    # target_link_libraries(test_sprint0_validation PRIVATE 
    #     immer-zipper
    #     benchmark::benchmark
    # )
    # target_compile_features(test_sprint0_validation PRIVATE cxx_std_17)
    # add_test(NAME sprint0_validation COMMAND test_sprint0_validation)
    # set_tests_properties(sprint0_validation PROPERTIES LABELS "v2;sprint0;validation")
    
    # ========================================================================
    # Correctness Tests
    # ========================================================================
    
    # Navigation boundary tests
    add_executable(test_navigation_boundaries tests/correctness/navigation/test_navigation_boundaries.cpp)
    target_link_libraries(test_navigation_boundaries PRIVATE immer-zipper)
    target_compile_features(test_navigation_boundaries PRIVATE cxx_std_17)
    add_test(NAME navigation_boundaries COMMAND test_navigation_boundaries)
    set_tests_properties(navigation_boundaries PROPERTIES LABELS "correctness;navigation")
    
    # Overlay operation tests  
    add_executable(test_overlay_operations tests/correctness/editing/test_overlay_operations.cpp)
    target_link_libraries(test_overlay_operations PRIVATE immer-zipper)
    target_compile_features(test_overlay_operations PRIVATE cxx_std_17)
    add_test(NAME overlay_operations COMMAND test_overlay_operations)
    set_tests_properties(overlay_operations PROPERTIES LABELS "correctness;editing")
    
    # InlinedVector exception safety test
    add_executable(test_inlined_vector_exception_safety tests/correctness/safety/test_inlined_vector_exception_safety.cpp)
    target_link_libraries(test_inlined_vector_exception_safety PRIVATE immer-zipper)
    target_compile_features(test_inlined_vector_exception_safety PRIVATE cxx_std_17)
    add_test(NAME inlined_vector_exception_safety COMMAND test_inlined_vector_exception_safety)
    set_tests_properties(inlined_vector_exception_safety PROPERTIES LABELS "correctness;safety;critical")
    
    # ========================================================================
    # Performance Benchmarks
    # ========================================================================
    
    # Sprint 1 navigation benchmarks
    add_executable(bench_navigation tests/performance/sprint1/bench_navigation.cpp)
    target_link_libraries(bench_navigation PRIVATE 
        immer-zipper
        benchmark::benchmark
    )
    target_compile_features(bench_navigation PRIVATE cxx_std_17)
    
    # ========================================================================
    # Integration Tests (Full Sprint Validation)
    # ========================================================================
    
    # Sprint 0 complete validation suite
    add_executable(test_sprint0_complete tests/integration/test_sprint0_complete.cpp)
    target_link_libraries(test_sprint0_complete PRIVATE 
        immer-zipper
        benchmark::benchmark
    )
    target_compile_features(test_sprint0_complete PRIVATE cxx_std_17)
    add_test(NAME sprint0_complete COMMAND test_sprint0_complete)
    set_tests_properties(sprint0_complete PROPERTIES LABELS "integration;sprint0")
    
    # Sprint 1 complete validation suite
    add_executable(test_sprint1_complete tests/integration/test_sprint1_complete.cpp)
    target_link_libraries(test_sprint1_complete PRIVATE 
        immer-zipper
        benchmark::benchmark
    )
    target_compile_features(test_sprint1_complete PRIVATE cxx_std_17)
    add_test(NAME sprint1_complete COMMAND test_sprint1_complete)
    set_tests_properties(sprint1_complete PROPERTIES LABELS "integration;sprint1")
endif()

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
    # target_compile_features(bench_baseline PRIVATE cxx_std_17)
    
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

