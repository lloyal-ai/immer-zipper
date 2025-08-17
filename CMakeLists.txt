cmake_minimum_required(VERSION 3.14)
project(immer-zipper VERSION 0.1.0 LANGUAGES CXX)

# ============================================================================
# Options
# ============================================================================

# Only build tests/examples/benchmarks if this is the main project
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    option(ZIPPER_BUILD_TESTS "Build tests" ON)
    option(ZIPPER_BUILD_EXAMPLES "Build examples" ON)
    option(ZIPPER_BUILD_BENCHMARKS "Build benchmarks" OFF)
else()
    option(ZIPPER_BUILD_TESTS "Build tests" OFF)
    option(ZIPPER_BUILD_EXAMPLES "Build examples" OFF)
    option(ZIPPER_BUILD_BENCHMARKS "Build benchmarks" OFF)
endif()
option(ZIPPER_WITH_CONCURRENCY "Enable concurrency module" OFF)
option(ZIPPER_WITH_SERIALIZATION "Enable serialization module" OFF)
option(ZIPPER_WITH_SNAPSHOTS "Enable snapshots module" OFF)
option(ZIPPER_WITH_TRANSIENTS "Enable transients module" OFF)
option(ZIPPER_WITH_BRANCHING "Enable branching module" OFF)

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

# Optional: Catch2 for tests
if(ZIPPER_BUILD_TESTS)
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.4.0
    )
    FetchContent_MakeAvailable(Catch2)
endif()

# Optional: cereal for serialization
if(ZIPPER_WITH_SERIALIZATION)
    FetchContent_Declare(
        cereal
        GIT_REPOSITORY https://github.com/USCiLab/cereal.git
        GIT_TAG v1.3.2
    )
    FetchContent_MakeAvailable(cereal)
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
# Core header-only library (INTERFACE)
# ============================================================================

add_library(immer-zipper-core INTERFACE)
add_library(immer-zipper::core ALIAS immer-zipper-core)

target_include_directories(immer-zipper-core INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_link_libraries(immer-zipper-core INTERFACE immer)

target_compile_features(immer-zipper-core INTERFACE cxx_std_20)

# Set C++ standard explicitly for better compatibility
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ============================================================================
# Optional modules as INTERFACE libraries
# ============================================================================

# Concurrency module
if(ZIPPER_WITH_CONCURRENCY)
    add_library(immer-zipper-concurrency INTERFACE)
    add_library(immer-zipper::concurrency ALIAS immer-zipper-concurrency)
    
    target_link_libraries(immer-zipper-concurrency INTERFACE immer-zipper-core)
    target_compile_definitions(immer-zipper-concurrency INTERFACE ZIPPER_WITH_CONCURRENCY=1)
endif()

# Serialization module
if(ZIPPER_WITH_SERIALIZATION)
    add_library(immer-zipper-serialization INTERFACE)
    add_library(immer-zipper::serialization ALIAS immer-zipper-serialization)
    
    target_link_libraries(immer-zipper-serialization INTERFACE 
        immer-zipper-core
        cereal
    )
    target_compile_definitions(immer-zipper-serialization INTERFACE 
        ZIPPER_WITH_SERIALIZATION=1
        ZIPPER_WITH_CEREAL=1
    )
endif()

# Snapshots module
if(ZIPPER_WITH_SNAPSHOTS)
    add_library(immer-zipper-snapshots INTERFACE)
    add_library(immer-zipper::snapshots ALIAS immer-zipper-snapshots)
    
    target_link_libraries(immer-zipper-snapshots INTERFACE immer-zipper-core)
    target_compile_definitions(immer-zipper-snapshots INTERFACE ZIPPER_WITH_SNAPSHOTS=1)
endif()

# Transients module
if(ZIPPER_WITH_TRANSIENTS)
    add_library(immer-zipper-transients INTERFACE)
    add_library(immer-zipper::transients ALIAS immer-zipper-transients)
    
    target_link_libraries(immer-zipper-transients INTERFACE immer-zipper-core)
    target_compile_definitions(immer-zipper-transients INTERFACE ZIPPER_WITH_TRANSIENTS=1)
endif()

# Branching module
if(ZIPPER_WITH_BRANCHING)
    add_library(immer-zipper-branching INTERFACE)
    add_library(immer-zipper::branching ALIAS immer-zipper-branching)
    
    target_link_libraries(immer-zipper-branching INTERFACE immer-zipper-core)
    target_compile_definitions(immer-zipper-branching INTERFACE ZIPPER_WITH_BRANCHING=1)
endif()

# ============================================================================
# Convenience target with all enabled modules
# ============================================================================

add_library(immer-zipper-all INTERFACE)
add_library(immer-zipper::all ALIAS immer-zipper-all)

target_link_libraries(immer-zipper-all INTERFACE immer-zipper-core)

if(ZIPPER_WITH_CONCURRENCY)
    target_link_libraries(immer-zipper-all INTERFACE immer-zipper-concurrency)
endif()
if(ZIPPER_WITH_SERIALIZATION)
    target_link_libraries(immer-zipper-all INTERFACE immer-zipper-serialization)
endif()
if(ZIPPER_WITH_SNAPSHOTS)
    target_link_libraries(immer-zipper-all INTERFACE immer-zipper-snapshots)
endif()
if(ZIPPER_WITH_TRANSIENTS)
    target_link_libraries(immer-zipper-all INTERFACE immer-zipper-transients)
endif()
if(ZIPPER_WITH_BRANCHING)
    target_link_libraries(immer-zipper-all INTERFACE immer-zipper-branching)
endif()

# ============================================================================
# Tests
# ============================================================================

if(ZIPPER_BUILD_TESTS)
    enable_testing()
    include(CTest)
    
    # Catch2 unit tests
    if(TARGET Catch2::Catch2WithMain)
        add_executable(zipper_unit_tests
            tests/unit/test_invariants.cpp
        )
        target_link_libraries(zipper_unit_tests PRIVATE 
            immer-zipper-core
            Catch2::Catch2WithMain
        )
        add_test(NAME unit_tests COMMAND zipper_unit_tests)
    endif()
    
    # Module tests (standalone)
    if(ZIPPER_WITH_SERIALIZATION)
        add_executable(test_serialization tests/modules/test_serialization.cpp)
        target_compile_definitions(test_serialization PRIVATE ZIPPER_WITH_SERIALIZATION=1)
        target_link_libraries(test_serialization PRIVATE immer-zipper-serialization)
        if(TARGET cereal::cereal)
            target_link_libraries(test_serialization PRIVATE cereal::cereal)
            target_compile_definitions(test_serialization PRIVATE ZIPPER_WITH_CEREAL=1)
        endif()
        add_test(NAME serialization COMMAND test_serialization)
    endif()
    
    if(ZIPPER_WITH_SNAPSHOTS)
        add_executable(test_snapshots tests/modules/test_snapshots.cpp)
        target_compile_definitions(test_snapshots PRIVATE ZIPPER_WITH_SNAPSHOTS=1)
        target_link_libraries(test_snapshots PRIVATE immer-zipper-snapshots)
        add_test(NAME snapshots COMMAND test_snapshots)
    endif()
    
    # Integration tests
    add_executable(test_smoke tests/integration/test_smoke.cpp)
    target_link_libraries(test_smoke PRIVATE immer-zipper-core)
    add_test(NAME smoke_test COMMAND test_smoke)
    
    add_executable(test_all_modules tests/integration/test_all_modules.cpp)
    target_compile_definitions(test_all_modules PRIVATE
        ZIPPER_WITH_SERIALIZATION=1
        ZIPPER_WITH_SNAPSHOTS=1
        ZIPPER_WITH_TRANSIENTS=1
        ZIPPER_WITH_CONCURRENCY=1
        ZIPPER_WITH_BRANCHING=1
        ZIPPER_MEMORY_THREADSAFE=1
    )
    target_link_libraries(test_all_modules PRIVATE immer-zipper-all)
    if(TARGET cereal::cereal)
        target_link_libraries(test_all_modules PRIVATE cereal::cereal)
        target_compile_definitions(test_all_modules PRIVATE ZIPPER_WITH_CEREAL=1)
    endif()
    add_test(NAME integration COMMAND test_all_modules)
    
    # Performance tests
    add_executable(test_deep_trees tests/performance/test_deep_trees.cpp)
    target_link_libraries(test_deep_trees PRIVATE immer-zipper-core)
    add_test(NAME deep_trees COMMAND test_deep_trees)
    
    add_executable(test_complex_trees tests/performance/test_complex_trees.cpp)
    target_link_libraries(test_complex_trees PRIVATE immer-zipper-core)
    add_test(NAME complex_trees COMMAND test_complex_trees)
endif()

# ============================================================================
# Examples
# ============================================================================

if(ZIPPER_BUILD_EXAMPLES)
    add_executable(minimal_example examples/minimal.cpp)
    target_link_libraries(minimal_example PRIVATE immer-zipper-core)
endif()

# ============================================================================
# Benchmarks
# ============================================================================

if(ZIPPER_BUILD_BENCHMARKS)
    # Navigation benchmarks
    add_executable(bench_navigation bench/bench_navigation.cpp)
    target_link_libraries(bench_navigation PRIVATE immer-zipper-core benchmark::benchmark)
    
    # Modification benchmarks
    add_executable(bench_modifications bench/bench_modifications.cpp)
    target_link_libraries(bench_modifications PRIVATE immer-zipper-core benchmark::benchmark)
    
    # Structural sharing benchmarks
    add_executable(bench_structural bench/bench_structural.cpp)
    target_link_libraries(bench_structural PRIVATE immer-zipper-core benchmark::benchmark)
    
    # Depth performance benchmarks
    add_executable(bench_depth bench/bench_depth.cpp)
    target_link_libraries(bench_depth PRIVATE immer-zipper-core benchmark::benchmark)
    
    # Complex tree benchmarks
    add_executable(bench_complex bench/bench_complex.cpp)
    target_link_libraries(bench_complex PRIVATE immer-zipper-core benchmark::benchmark)
    
    # Main benchmark suite
    add_executable(bench_main bench/bench_main.cpp)
    target_link_libraries(bench_main PRIVATE immer-zipper-core benchmark::benchmark)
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

# Install targets
install(TARGETS 
    immer-zipper-core
    EXPORT immer-zipper-targets
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

# Install optional targets if they exist
if(TARGET immer-zipper-concurrency)
    install(TARGETS immer-zipper-concurrency EXPORT immer-zipper-targets)
endif()
# Note: Don't install serialization target if it depends on cereal
# as cereal is not exported. Users should handle cereal dependency themselves.
if(TARGET immer-zipper-serialization AND NOT TARGET cereal::cereal)
    install(TARGETS immer-zipper-serialization EXPORT immer-zipper-targets)
endif()
if(TARGET immer-zipper-snapshots)
    install(TARGETS immer-zipper-snapshots EXPORT immer-zipper-targets)
endif()
if(TARGET immer-zipper-transients)
    install(TARGETS immer-zipper-transients EXPORT immer-zipper-targets)
endif()
if(TARGET immer-zipper-branching)
    install(TARGETS immer-zipper-branching EXPORT immer-zipper-targets)
endif()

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