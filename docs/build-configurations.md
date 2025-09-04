# Build Configurations Guide

This document provides comprehensive guidance for building immer-zipper with different configurations optimized for specific use cases.

## Quick Reference

| Configuration | Build Type | Use Case | Performance Impact | Command |
|--------------|------------|----------|-------------------|---------|
| **Production** | Release | Deployment | Optimal | `cmake -B build -DCMAKE_BUILD_TYPE=Release` |
| **Benchmarks** | Release | Performance Testing | Optimal | `cmake -B build_bench -DCMAKE_BUILD_TYPE=Release -DZIPPER_BUILD_BENCHMARKS=ON` |
| **Debug** | Debug | Development | 10-100x slower | `cmake -B build_debug -DCMAKE_BUILD_TYPE=Debug` |
| **Sanitized** | Debug | Memory Safety | 2-5x slower | `cmake -B build_sanitized -DZIPPER_ENABLE_SANITIZERS=ON` |
| **Coverage** | Debug | Test Coverage | 3-4x slower | `cmake -B build_coverage -DZIPPER_ENABLE_COVERAGE=ON` |

> ⚠️ **WARNING**: Running benchmarks in Debug mode will show "Library was built as DEBUG" warning and produce invalid performance measurements.

## Build Configurations

### 1. Production Build

For release deployments and production use:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

**Characteristics:**
- Full optimizations (`-O3`)
- No debug symbols
- Assertions disabled (`NDEBUG` defined)
- Smallest binary size
- Best runtime performance

**CMake References:**
- Standard C++20 requirement: `CMakeLists.txt:196-198`

### 2. Benchmark Build

For accurate performance measurements:

```bash
cmake -B build_bench \
    -DCMAKE_BUILD_TYPE=Release \
    -DZIPPER_BUILD_BENCHMARKS=ON \
    -DZIPPER_BUILD_TESTS=ON
cmake --build build_bench
```

**Characteristics:**
- **MUST** use Release mode for valid measurements
- Includes Google Benchmark targets
- Protected from sanitizer contamination
- `IS_BENCHMARK_BUILD` compile definition set
- `NDEBUG` defined to disable assertions

**Protected Targets:**
- `bench_navigation` - Sprint 1 navigation benchmarks (`CMakeLists.txt:301-319`)
- `test_sprint0_complete` - Sprint 0 validation suite (`CMakeLists.txt:329-344`)
- `test_sprint1_complete` - Sprint 1 validation suite (`CMakeLists.txt:347-370`)

**CMake References:**
- Benchmark option: `CMakeLists.txt:12`
- Google Benchmark integration: `CMakeLists.txt:91-100`
- Runtime protection: `CMakeLists.txt:315-318`

### 3. Debug Build

For development and debugging:

```bash
cmake -B build_debug \
    -DCMAKE_BUILD_TYPE=Debug \
    -DZIPPER_BUILD_TESTS=ON
cmake --build build_debug
```

**Characteristics:**
- No optimizations (`-O0`)
- Full debug symbols (`-g`)
- Assertions enabled
- Larger binary size
- **10-100x slower than Release**

**Use Cases:**
- Step-through debugging with GDB/LLDB
- Assertion checking
- Development iteration

### 4. Sanitizer Build

For detecting memory errors and undefined behavior:

```bash
cmake -B build_sanitized \
    -DCMAKE_BUILD_TYPE=Debug \
    -DZIPPER_BUILD_TESTS=ON \
    -DZIPPER_ENABLE_SANITIZERS=ON
cmake --build build_sanitized
```

**Characteristics:**
- AddressSanitizer enabled
- UndefinedBehaviorSanitizer enabled
- Frame pointers preserved (`-fno-omit-frame-pointer`)
- Minimal optimization (`-O1`)
- **2-5x performance overhead**

**Safety Mechanisms:**
- **Incompatible with benchmarks** - Fatal error if both enabled (`CMakeLists.txt:29-36`)
- **Whitelist system** - Only specific targets allowed (`CMakeLists.txt:128-134`)
- **Runtime protection** - Benchmark files check for contamination

**Whitelisted Targets:**
- `test_inlined_vector_hardening`
- `test_navigation_boundaries`
- `test_overlay_operations`

**CMake References:**
- Sanitizer option: `CMakeLists.txt:26`
- Mutual exclusion check: `CMakeLists.txt:29-36`
- Sanitizer flags: `CMakeLists.txt:114-124`
- Whitelist: `CMakeLists.txt:128-134`

### 5. Coverage Build

For measuring test coverage:

```bash
cmake -B build_coverage \
    -DCMAKE_BUILD_TYPE=Debug \
    -DZIPPER_BUILD_TESTS=ON \
    -DZIPPER_ENABLE_COVERAGE=ON
cmake --build build_coverage
ctest --test-dir build_coverage
cmake --build build_coverage --target coverage
```

**Characteristics:**
- Coverage instrumentation (`--coverage`)
- No optimization (`-O0`)
- Debug symbols (`-g`)
- Generates HTML reports in `coverage_report/`

**Requirements:**
- `lcov` and `genhtml` tools installed
- GCC or Clang compiler

**CMake References:**
- Coverage option: `CMakeLists.txt:13`
- Coverage configuration: `CMakeLists.txt:203-235`

## CMake Options Reference

| Option | Default | Description | Reference |
|--------|---------|-------------|-----------|
| `ZIPPER_BUILD_TESTS` | ON/OFF¹ | Build test suite | `CMakeLists.txt:10,16` |
| `ZIPPER_BUILD_EXAMPLES` | ON/OFF¹ | Build examples | `CMakeLists.txt:11,17` |
| `ZIPPER_BUILD_BENCHMARKS` | OFF | Build performance benchmarks | `CMakeLists.txt:12,18` |
| `ZIPPER_ENABLE_COVERAGE` | OFF | Enable coverage reporting | `CMakeLists.txt:13,19` |
| `ZIPPER_ENABLE_SANITIZERS` | OFF | Enable ASan + UBSan | `CMakeLists.txt:26` |
| `IMZ_TRACK_ALLOCS` | OFF | Enable allocation tracking | `CMakeLists.txt:14,20` |

¹ Default is ON if building as main project, OFF if included as subdirectory

## Safety Mechanisms

### Mutual Exclusion

Sanitizers and benchmarks cannot be enabled simultaneously:

```cmake
# CMakeLists.txt:29-36
if(ZIPPER_ENABLE_SANITIZERS AND ZIPPER_BUILD_BENCHMARKS)
    message(FATAL_ERROR 
        "FATAL: Cannot enable sanitizers and benchmarks in the same build!")
endif()
```

### Runtime Protection

All benchmark files include compile-time checks:

```cpp
// From bench_navigation.cpp:12-31
#ifdef __has_feature
  #if __has_feature(address_sanitizer)
    #error "FATAL: Benchmarks compiled with AddressSanitizer!"
  #endif
#endif

#ifndef IS_BENCHMARK_BUILD
  #error "FATAL: Benchmark not properly marked in CMake."
#endif
```

### Whitelist System

Sanitizers only apply to explicitly whitelisted targets (`CMakeLists.txt:136-162`):

1. Target must be in `SANITIZER_ALLOWED_TARGETS`
2. Target name cannot contain "bench"
3. Protection verified at CMake configure time

## Common Pitfalls and Solutions

### Problem: "Library was built as DEBUG" Warning

**Symptom:** Running benchmarks shows performance warning
**Cause:** CMAKE_BUILD_TYPE not set or set to Debug
**Solution:** Always use Release mode for benchmarks:
```bash
cmake -B build_bench -DCMAKE_BUILD_TYPE=Release -DZIPPER_BUILD_BENCHMARKS=ON
```

### Problem: Benchmark/Sanitizer Conflict

**Symptom:** CMake fatal error about incompatible options
**Cause:** Attempting to enable both sanitizers and benchmarks
**Solution:** Use separate build directories:
```bash
# For benchmarks
cmake -B build_bench -DCMAKE_BUILD_TYPE=Release -DZIPPER_BUILD_BENCHMARKS=ON

# For sanitizers
cmake -B build_sanitized -DZIPPER_ENABLE_SANITIZERS=ON
```

### Problem: Missing Benchmark Targets

**Symptom:** test_sprint0_complete not built
**Cause:** ZIPPER_BUILD_BENCHMARKS not enabled
**Solution:** Sprint tests require benchmark option:
```bash
cmake -B build -DZIPPER_BUILD_BENCHMARKS=ON
```

## Recommended Workflows

### Development Workflow
```bash
# Quick iteration with debug build
cmake -B build_debug -DCMAKE_BUILD_TYPE=Debug -DZIPPER_BUILD_TESTS=ON
cmake --build build_debug
ctest --test-dir build_debug

# Check for memory issues
cmake -B build_sanitized -DZIPPER_ENABLE_SANITIZERS=ON
cmake --build build_sanitized
ctest --test-dir build_sanitized
```

### Performance Validation
```bash
# ALWAYS use Release mode
cmake -B build_bench -DCMAKE_BUILD_TYPE=Release -DZIPPER_BUILD_BENCHMARKS=ON
cmake --build build_bench

# Run benchmarks
./build_bench/bench_navigation
./build_bench/test_sprint0_complete --benchmark_format=json > results.json
```

### Pre-Commit Checklist
1. Run tests in debug mode
2. Run sanitizer tests
3. Check performance benchmarks (Release mode)
4. Generate coverage report

### Production Deployment
```bash
cmake -B build_prod -DCMAKE_BUILD_TYPE=Release
cmake --build build_prod --config Release
cmake --install build_prod --prefix /usr/local
```

## Build Directory Convention

Maintain separate build directories for different configurations:

```
immer-zipper/
├── build/           # Default release build
├── build_debug/     # Debug configuration
├── build_bench/     # Benchmark configuration (Release)
├── build_sanitized/ # Sanitizer configuration  
├── build_coverage/  # Coverage configuration
└── build_prod/      # Production release
```

## Advanced Configuration

### Custom Optimization Flags

For specific optimization needs:

```bash
cmake -B build_custom \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_FLAGS="-march=native -mtune=native"
```

### Cross-Compilation

For different architectures:

```bash
cmake -B build_arm \
    -DCMAKE_TOOLCHAIN_FILE=toolchain-arm.cmake \
    -DCMAKE_BUILD_TYPE=Release
```

### Static Analysis

With clang-tidy:

```bash
cmake -B build_analysis \
    -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_CXX_CLANG_TIDY="clang-tidy;-checks=*"
```

## Troubleshooting

### Issue: Benchmarks Show Inconsistent Results

**Check:**
1. CMAKE_BUILD_TYPE is Release
2. CPU frequency scaling is disabled
3. No other intensive processes running
4. Sufficient iterations/repetitions

### Issue: Sanitizer Not Detecting Known Issues

**Check:**
1. Target is in whitelist (`CMakeLists.txt:128-134`)
2. ZIPPER_ENABLE_SANITIZERS is ON
3. Using Debug or RelWithDebInfo build type
4. Compiler supports sanitizers (Clang/GCC)

### Issue: Coverage Report Shows 0%

**Check:**
1. Tests actually executed (`ctest`)
2. ZIPPER_ENABLE_COVERAGE is ON
3. Using GCC or Clang compiler
4. lcov/genhtml installed

## References

- [CMakeLists.txt](../CMakeLists.txt) - Main build configuration
- [Google Benchmark Documentation](https://github.com/google/benchmark)
- [AddressSanitizer Documentation](https://github.com/google/sanitizers/wiki/AddressSanitizer)
- [CMake Documentation](https://cmake.org/documentation/)