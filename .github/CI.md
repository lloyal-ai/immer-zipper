# CI/CD Documentation

## Overview

The immer-zipper library uses GitHub Actions for continuous integration with multiple workflows to ensure code quality, test coverage, and performance benchmarking.

## Workflows

### 1. Main CI (`ci.yml`)

The primary CI workflow runs on push and pull requests to main branches.

#### Jobs:

- **build**: Matrix build across OS (Ubuntu, macOS), compilers (Clang, GCC), and build types (Debug, Release)
  - Builds with C++20 standard
  - Runs all Catch2 tests via CTest
  - Excludes GCC on macOS (known issues)

- **test-all**: Comprehensive testing on Ubuntu with all features
  - Builds with coverage enabled
  - Runs tests by category (unit, integration, performance, smoke)
  - Generates lcov coverage reports
  - Uploads to Codecov
  - Runs Valgrind memory checks

- **benchmark**: Performance benchmarking (push to main only)
  - Builds all benchmark suites
  - Runs with minimal timing for CI speed
  - Archives results for 30 days

- **quality**: Code quality checks
  - Runs clang-format checks
  - Runs clang-tidy static analysis
  - Non-blocking (reports issues but doesn't fail)

### 2. Jest-like Test Runner (`test-runner.yml`)

Provides a Jest-style testing experience with the custom test runner script.

#### Features:
- Manual trigger with custom parameters
- Filter tests by pattern
- Verbose output option
- Coverage report generation
- Cross-platform (Ubuntu, macOS)

#### Manual Trigger Options:
- **test_filter**: Run specific tests (e.g., "persistence*")
- **verbose**: Detailed test output
- **coverage**: Generate coverage reports

## Test Organization

All tests are migrated to Catch2 with C++20 support:

| Test | Type | Description |
|------|------|-------------|
| `zipper_tests` | Unit | Core zipper functionality |
| `test_api_contract` | Unit | API contract verification |
| `test_smoke` | Smoke | All modules compile and work |
| `test_integration_smoke` | Integration | Pattern availability |
| `test_batch_helpers` | Integration | Batch operation patterns |
| `test_persistence_simple` | Integration | Persistence module |
| `test_deep_trees` | Performance | Deep tree navigation |
| `test_complex_trees` | Performance | Complex tree operations |
| `test_microbeam` | Performance | Calibrate-specific tests |
| `test_benchmark_smoke` | Benchmark | Benchmark validation |

## Benchmark Suite

Performance benchmarks run on push to main branches:

- `bench_main` - Main benchmark suite
- `bench_navigation` - Navigation performance
- `bench_modifications` - Modification operations
- `bench_structural` - Structural sharing
- `bench_depth` - Deep tree performance
- `bench_complex` - Complex tree scenarios
- `bench_transient` - Transient operations
- `bench_structural_equality` - Equality optimization

## Local Testing

### Using the Jest-like Test Runner

```bash
# Run all tests
./test-runner.sh

# Watch mode
./test-runner.sh --watch

# With coverage
./test-runner.sh --coverage

# Filter tests
./test-runner.sh --filter "persistence*"

# Verbose output
./test-runner.sh --verbose
```

### Using CMake/CTest

```bash
# Configure
cmake -B build -DZIPPER_BUILD_TESTS=ON -DZIPPER_BUILD_BENCHMARKS=ON

# Build
cmake --build build

# Run all tests
cd build && ctest --output-on-failure

# Run by label
ctest -L unit
ctest -L integration
ctest -L performance
ctest -L smoke
```

### Running Benchmarks

```bash
# Build benchmarks
cmake -B build -DZIPPER_BUILD_BENCHMARKS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build

# Run specific benchmark
./build/bench_navigation --benchmark_format=console
./build/bench_transient --benchmark_format=json > results.json
```

## Coverage Reports

Coverage is generated using lcov and can be viewed locally:

```bash
# Generate coverage
./test-runner.sh --coverage

# View HTML report
open build/coverage_report/index.html  # macOS
xdg-open build/coverage_report/index.html  # Linux
```

## Valgrind Memory Checks

Memory leak detection runs in CI but can be run locally:

```bash
valgrind --leak-check=full --error-exitcode=1 ./build/test_smoke
valgrind --leak-check=full --error-exitcode=1 ./build/test_integration_smoke
```

## Dependencies

### Ubuntu
- clang-17 or gcc-13
- lcov (for coverage)
- valgrind (for memory checks)
- clang-format-17 (for formatting)
- clang-tidy-17 (for static analysis)

### macOS
- Xcode Command Line Tools
- lcov (via Homebrew)
- fswatch (for test runner watch mode)

## Troubleshooting

### Tests Not Found
Ensure CMake is configured with tests enabled:
```bash
cmake -B build -DZIPPER_BUILD_TESTS=ON
```

### Coverage Not Generated
Install lcov:
```bash
# Ubuntu
sudo apt-get install lcov

# macOS
brew install lcov
```

### Watch Mode Not Working
Install file watcher:
```bash
# macOS
brew install fswatch

# Ubuntu
sudo apt-get install inotify-tools
```

### Benchmark Build Failures
Ensure benchmarks are enabled and built in Release mode:
```bash
cmake -B build -DZIPPER_BUILD_BENCHMARKS=ON -DCMAKE_BUILD_TYPE=Release
```