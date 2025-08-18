# immer-zipper Performance Benchmarks

This directory contains comprehensive performance benchmarks for the immer-zipper library using Google Benchmark.

## Quick Start

```bash
# Build with benchmarks enabled
cmake -DZIPPER_BUILD_BENCHMARKS=ON -DCMAKE_BUILD_TYPE=Release ..
make bench_main

# Run all benchmarks
./bench_main

# Run specific benchmark suite
./bench_navigation     # Navigation operations only
./bench_modifications  # Modification operations only
./bench_structural    # Structural sharing analysis
./bench_depth        # Deep tree performance
./bench_complex      # Complex tree patterns
./bench_facade       # ImmerZipper facade benchmarks
```

## Using the Benchmark Script

A convenience script `run_benchmarks.sh` is provided:

```bash
# Run all benchmarks with default settings
./run_benchmarks.sh

# Quick run (reduced time per benchmark)
./run_benchmarks.sh --quick

# Output to JSON for analysis
./run_benchmarks.sh --json

# Output to CSV for spreadsheets
./run_benchmarks.sh --csv

# Filter specific benchmarks
./run_benchmarks.sh --filter="*Navigation*"
```

## Benchmark Suites

### 1. Navigation (`bench_navigation.cpp`)
Tests core navigation operations:
- `BM_Navigate_Down`: Downward traversal performance
- `BM_Navigate_Up`: Upward traversal performance  
- `BM_Navigate_Siblings`: Left/right sibling navigation
- `BM_Navigate_RoundTrip`: Down and up traversal
- `BM_Navigate_Random`: Random navigation patterns
- `BM_PathTracking`: index_path() performance
- `BM_DepthQuery`: depth() method performance

### 2. Modifications (`bench_modifications.cpp`)
Tests tree modification operations:
- `BM_Modify_Focus`: Focus node modification
- `BM_Modify_Deepest`: Deep node modification with rebuild
- `BM_InsertChild`: Child insertion performance
- `BM_RemoveChild`: Child removal performance
- `BM_ChainedModifications`: Sequential modifications
- `BM_ModifyWithChildren`: Replace all children
- `BM_BulkChildOperations`: Mixed insert/remove/modify
- `BM_DeepRebuild`: Path rebuild from deep modifications

### 3. Structural Sharing (`bench_structural.cpp`)
Analyzes memory efficiency:
- `BM_Sharing_SingleMod`: Sharing after single modification
- `BM_Sharing_MultipleMods`: Sharing with multiple modifications
- `BM_CopyOnWrite`: Copy-on-write performance
- `BM_StructuralHash`: Hash computation performance
- `BM_BulkOperationSharing`: Memory efficiency in bulk ops
- `BM_ParallelModifications`: Concurrent modification patterns
- `BM_RebuildNodeReuse`: Node reuse during rebuilds

### 4. Deep Trees (`bench_depth.cpp`)
Tests performance at extreme depths:
- `BM_Deep_Navigation`: Navigation at depths up to 1000+
- `BM_Deep_RoundTrip`: Round-trip at extreme depths
- `BM_Deep_Modification`: Modifications triggering deep rebuilds
- `BM_Deep_PathTracking`: Path tracking at depth
- `BM_DepthStressTest`: Mixed operations at various depths
- `BM_DepthScaling`: Scaling behavior analysis
- `BM_ComplexityNavigation`: O(n) complexity verification
- `BM_ComplexityModification`: Modification complexity analysis

### 5. Complex Trees (`bench_complex.cpp`)
Real-world tree patterns:
- `BM_NavigateFilesystem`: File system-like hierarchies
- `BM_NavigateUITree`: DOM/UI component trees
- `BM_FilesystemBatchUpdate`: Batch file operations
- `BM_UITreeReconciliation`: React-like tree reconciliation
- `BM_OrgChartRestructure`: Organization chart operations
- `BM_ComplexTreeSearch`: Breadth-first search
- `BM_TreeTransformation`: Tree transformations
- `BM_ManySiblings`: Performance with many siblings

### 6. ImmerZipper Facade (`bench_facade.cpp`)
Tests the unified facade interface:
- `BM_SessionCreation`: Session creation overhead
- `BM_SessionSharing`: Copy semantics and shared state
- `BM_ForkValue`: Immutable fork for pure computation
- `BM_ForkSession`: Independent session creation
- `BM_VersionTracking`: Version increment overhead
- `BM_NoOpDetection`: Structural equality optimization
- `BM_StructuralEquality`: Equality comparison performance
- `BM_FocusHandle/FocusValue`: Access method comparison
- `BM_HistoryUndo/Redo`: Time-travel performance
- `BM_WaitForChange`: Change detection blocking
- `BM_ConcurrentSessions`: Multiple session coordination

### 7. Combined Suite (`bench_main.cpp`)
All core benchmarks in a single executable for comprehensive testing.

## Output Formats

### Console (Default)
```
BM_Navigate_Down/10         6139 ns      6133 ns    115913 items_per_second=1.63M/s
BM_Navigate_Down/100       61823 ns     61756 ns     11327 items_per_second=1.62M/s
```

### JSON
```bash
./bench_main --benchmark_format=json > results.json
```
Useful for tracking performance over time and automated analysis.

### CSV
```bash
./bench_main --benchmark_format=csv > results.csv
```
Easy import into spreadsheets for visualization.

## Advanced Usage

### Filtering
```bash
# Run only navigation benchmarks
./bench_main --benchmark_filter="Navigate"

# Run only depth 100 tests
./bench_main --benchmark_filter="*/100"

# Exclude certain benchmarks
./bench_main --benchmark_filter="-Complex"
```

### Statistical Analysis
```bash
# Increase repetitions for statistical significance
./bench_main --benchmark_repetitions=10

# Report aggregates only
./bench_main --benchmark_report_aggregates_only=true
```

### Complexity Analysis
Some benchmarks include Big-O complexity analysis:
```bash
./bench_main --benchmark_filter="Complexity*"
```

### Memory Profiling
While benchmarks measure time, some include memory-related counters:
- `sharing_pct`: Percentage of nodes shared
- `shared_nodes`: Number of shared nodes
- `new_nodes`: Number of newly created nodes

## Performance Expectations

Based on the benchmarks, immer-zipper demonstrates:
- **O(1)** navigation operations (up, down, left, right)
- **O(depth)** modification operations (due to path rebuild)
- **95%+ structural sharing** for single modifications
- **No hardcoded depth limits** (tested up to 1000+ levels)
- **Linear scaling** with tree depth
- **Sub-millisecond operations** even at extreme depths

## Tips for Benchmark Development

1. **Use `benchmark::DoNotOptimize()`** to prevent compiler optimizations
2. **Set `state.SetItemsProcessed()`** for throughput metrics
3. **Use `state.SetComplexityN()`** for Big-O analysis
4. **Call `state.PauseTiming()`** for setup that shouldn't be measured
5. **Add custom counters with `state.counters["name"]`**

## Building Your Own Benchmarks

Create a new benchmark file following this template:

```cpp
#include <benchmark/benchmark.h>
#include <zipper/core/zipper.hpp>

static void BM_YourBenchmark(benchmark::State& state) {
    // Setup (not timed)
    int size = state.range(0);
    auto tree = build_tree(size);
    
    // Benchmark loop
    for (auto _ : state) {
        // Operation to benchmark
        auto result = perform_operation(tree);
        benchmark::DoNotOptimize(result);
    }
    
    // Set metrics
    state.SetItemsProcessed(state.iterations());
}

// Register with various input sizes
BENCHMARK(BM_YourBenchmark)->Range(8, 8<<10);

BENCHMARK_MAIN();
```

## Continuous Benchmarking

For CI/CD integration:

```bash
# Generate baseline
./bench_main --benchmark_format=json > baseline.json

# After changes, compare
./bench_main --benchmark_format=json > current.json
compare.py benchmarks baseline.json current.json
```

This helps detect performance regressions automatically.