#!/bin/bash

# Run immer-zipper Performance Benchmarks
# Usage: ./run_benchmarks.sh [options]
#
# Options:
#   --quick         Run quick benchmarks only  
#   --json          Output results in JSON format
#   --csv           Output results in CSV format
#   --filter        Run specific benchmark pattern (e.g., --filter="*Navigation*")
#   --compare       Compare against baseline (requires baseline.json)
#   --structural    Run structural equality optimization benchmarks
#   --transient     Run TransientZipper performance benchmarks

set -e

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# Default options
BUILD_DIR="build"
BENCHMARK_ARGS=""
OUTPUT_FORMAT=""
FILTER=""
STRUCTURAL_MODE=0
TRANSIENT_MODE=0

# Parse arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        --quick)
            BENCHMARK_ARGS="$BENCHMARK_ARGS --benchmark_min_time=0.1s"
            shift
            ;;
        --json)
            OUTPUT_FORMAT="json"
            shift
            ;;
        --csv)
            OUTPUT_FORMAT="csv"
            shift
            ;;
        --filter)
            FILTER="$2"
            BENCHMARK_ARGS="$BENCHMARK_ARGS --benchmark_filter=$FILTER"
            shift 2
            ;;
        --compare)
            COMPARE_MODE=1
            shift
            ;;
        --structural)
            STRUCTURAL_MODE=1
            shift
            ;;
        --transient)
            TRANSIENT_MODE=1
            shift
            ;;
        *)
            echo "Unknown option: $1"
            exit 1
            ;;
    esac
done

# Check if build directory exists
if [ ! -d "$BUILD_DIR" ]; then
    echo -e "${YELLOW}Build directory not found. Creating and configuring...${NC}"
    mkdir -p "$BUILD_DIR"
    cd "$BUILD_DIR"
    cmake -DZIPPER_BUILD_BENCHMARKS=ON -DCMAKE_BUILD_TYPE=Release ..
    cd ..
fi

# Build benchmarks
echo -e "${GREEN}Building benchmarks...${NC}"
cd "$BUILD_DIR"
cmake -DCMAKE_BUILD_TYPE=Release -DZIPPER_BUILD_BENCHMARKS=ON ..
# Build all benchmark executables
make -j$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4) bench_main bench_navigation bench_modifications bench_structural bench_depth bench_complex bench_structural_equality bench_transient

# Check if executable exists
if [ ! -f "bench_main" ]; then
    echo -e "${RED}Error: bench_main executable not found!${NC}"
    exit 1
fi

# Increase stack size for deep recursion benchmarks (if possible)
CURRENT_STACK=$(ulimit -s)
if [ "$CURRENT_STACK" -lt 65536 ]; then
    echo -e "${YELLOW}Attempting to increase stack size for deep recursion tests...${NC}"
    ulimit -s 65536 2>/dev/null || echo -e "${YELLOW}Note: Could not increase stack size (requires sudo on macOS). Using default.${NC}"
    FINAL_STACK=$(ulimit -s)
    if [ "$FINAL_STACK" -lt 65536 ]; then
        echo -e "${YELLOW}⚠️  WARNING: Stack size is ${FINAL_STACK}KB (< 64MB)${NC}"
        echo -e "${YELLOW}   Deep tree benchmarks (>50k depth) may segfault.${NC}"
        echo -e "${YELLOW}   To run extreme depth tests safely:${NC}"
        echo -e "${YELLOW}   1. Increase stack: ulimit -s 65536${NC}"
        echo -e "${YELLOW}   2. Or compile with: -DZIPPER_USE_GC_MEMORY=1 (requires libgc)${NC}"
    fi
else
    echo -e "${GREEN}Stack size is sufficient (${CURRENT_STACK}KB) for deep tree tests${NC}"
fi

# Display system configuration
echo -e "${GREEN}System Configuration:${NC}"
echo "  Platform: $(uname -s) $(uname -m)"
echo "  Memory: $(sysctl -n hw.memsize | awk '{print $1/1024/1024/1024 " GB"}' 2>/dev/null || echo "Unknown")"
echo "  CPU: $(sysctl -n machdep.cpu.brand_string 2>/dev/null || echo "Unknown")"
echo "  Stack Size: $(ulimit -s) KB"
echo "  Build Type: Release"
echo ""
echo -e "${GREEN}Benchmark Configuration:${NC}"
echo "  Safe Binary Tree Depth: 20 (1M nodes, ~80MB)"
echo "  Safe Linear Tree Depth: 10,000+ (uses ~1MB)"
echo "  Maximum tested siblings: 1,000"
echo ""

# Run benchmarks
echo -e "${GREEN}Running benchmarks...${NC}"
echo ""

# Choose which benchmark executable to run
if [ "$STRUCTURAL_MODE" = "1" ]; then
    BENCH_EXEC="./bench_structural_equality"
    echo -e "${YELLOW}Running structural equality optimization benchmarks...${NC}"
    echo ""
elif [ "$TRANSIENT_MODE" = "1" ]; then
    BENCH_EXEC="./bench_transient"
    echo -e "${YELLOW}Running TransientZipper performance benchmarks...${NC}"
    echo ""
else
    BENCH_EXEC="./bench_main"
fi

# Set output file based on format
if [ "$OUTPUT_FORMAT" = "json" ]; then
    OUTPUT_FILE="benchmark_results_$(date +%Y%m%d_%H%M%S).json"
    $BENCH_EXEC $BENCHMARK_ARGS --benchmark_format=json > "$OUTPUT_FILE"
    echo -e "${GREEN}Results saved to: $BUILD_DIR/$OUTPUT_FILE${NC}"
elif [ "$OUTPUT_FORMAT" = "csv" ]; then
    OUTPUT_FILE="benchmark_results_$(date +%Y%m%d_%H%M%S).csv"
    $BENCH_EXEC $BENCHMARK_ARGS --benchmark_format=csv > "$OUTPUT_FILE"
    echo -e "${GREEN}Results saved to: $BUILD_DIR/$OUTPUT_FILE${NC}"
else
    # Console output with color
    $BENCH_EXEC $BENCHMARK_ARGS --benchmark_format=console --benchmark_color=true
fi

# Compare mode
if [ "$COMPARE_MODE" = "1" ] && [ -f "baseline.json" ]; then
    echo ""
    echo -e "${YELLOW}Comparing against baseline...${NC}"
    if [ "$OUTPUT_FORMAT" = "json" ]; then
        # Use benchmark tools for comparison if available
        if command -v compare.py &> /dev/null; then
            compare.py benchmarks baseline.json "$OUTPUT_FILE"
        else
            echo -e "${YELLOW}Note: Install google/benchmark tools for detailed comparison${NC}"
        fi
    fi
fi

echo ""
echo -e "${GREEN}Benchmark complete!${NC}"

# Show summary of key metrics
echo ""
echo "=== Quick Performance Summary ==="
echo ""

if [ "$STRUCTURAL_MODE" = "1" ]; then
    # Structural equality bug fix validation summary
    echo "No-Op Detection Performance (Depth 20):"
    ./bench_structural_equality --benchmark_filter="BM_NoOp.*20$" --benchmark_format=console 2>/dev/null | grep "BM_NoOp" | head -2 || true
    
    echo ""
    echo "Deep Tree No-Ops (Depth 1000):"
    ./bench_structural_equality --benchmark_filter="BM_DeepNoOp.*1000$" --benchmark_format=console 2>/dev/null | grep "BM_DeepNoOp" | head -2 || true
    
    echo ""
    echo "Mixed Workload (50% no-ops):"
    ./bench_structural_equality --benchmark_filter="BM_MixedOperations.*/10/50$" --benchmark_format=console 2>/dev/null | grep "BM_MixedOperations" | head -2 || true
elif [ "$TRANSIENT_MODE" = "1" ]; then
    # TransientZipper performance summary
    echo "Micro-beam Speculation (50 candidates):"
    ./bench_transient --benchmark_filter="BM_TransientSpeculation/50$" --benchmark_format=console 2>/dev/null | grep "BM_TransientSpeculation" | head -1 || true
    
    echo ""
    echo "Batch Operations (100 ops):"
    ./bench_transient --benchmark_filter="BM_TransientBatch/100$" --benchmark_format=console 2>/dev/null | grep "BM_TransientBatch" | head -1 || true
    
    echo ""
    echo "Transient vs Immutable (100 appends):"
    ./bench_transient --benchmark_filter="BM_TransientVsImmutable.*/100$" --benchmark_format=console 2>/dev/null | grep "BM_TransientVsImmutable" | head -2 || true
else
    # Regular benchmark summary
    echo "Navigation (Linear Trees):"
    ./bench_main --benchmark_filter="BM_Navigate.*Linear.*1000$" --benchmark_format=console 2>/dev/null | grep "BM_Navigate" | head -3 || true
    
    echo ""
    echo "Navigation (Binary Trees):"
    ./bench_main --benchmark_filter="BM_Navigate.*Binary.*20$" --benchmark_format=console 2>/dev/null | grep "BM_Navigate" | head -3 || true
    
    echo ""
    echo "Modifications:"
    ./bench_main --benchmark_filter="BM_Modify.*Safe" --benchmark_format=console 2>/dev/null | grep "BM_Modify" | head -3 || true
fi

echo ""
echo "For detailed results, run with --json or --csv option"
echo "For full test suite including stress tests, run without --quick"
echo "To run structural equality benchmarks, use --structural"
echo "To run TransientZipper benchmarks, use --transient"