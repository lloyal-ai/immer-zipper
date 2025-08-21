#!/bin/bash

# Jest-like test runner for immer-zipper
# Usage:
#   ./run_tests.sh                    # Run all tests
#   ./run_tests.sh "pattern"          # Run tests matching pattern
#   ./run_tests.sh -l unit            # Run tests with label
#   ./run_tests.sh --coverage         # Run with coverage report
#   ./run_tests.sh --watch            # Run in watch mode

set -e

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m' # No Color

# Default values
PATTERN=""
LABEL=""
COVERAGE=0
WATCH=0
BUILD_DIR="build"
VERBOSE=0

# Parse arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        -l|--label)
            LABEL="$2"
            shift 2
            ;;
        -c|--coverage)
            COVERAGE=1
            shift
            ;;
        -w|--watch)
            WATCH=1
            shift
            ;;
        -v|--verbose)
            VERBOSE=1
            shift
            ;;
        -b|--build-dir)
            BUILD_DIR="$2"
            shift 2
            ;;
        -h|--help)
            echo "Jest-like test runner for immer-zipper"
            echo ""
            echo "Usage:"
            echo "  $0 [options] [pattern]"
            echo ""
            echo "Options:"
            echo "  -l, --label LABEL      Run tests with specific label (unit, integration, performance)"
            echo "  -c, --coverage         Generate coverage report"
            echo "  -w, --watch           Run in watch mode (re-run on file changes)"
            echo "  -v, --verbose         Verbose output"
            echo "  -b, --build-dir DIR   Build directory (default: build)"
            echo "  -h, --help            Show this help message"
            echo ""
            echo "Examples:"
            echo "  $0                    # Run all tests"
            echo "  $0 navigation         # Run tests matching 'navigation'"
            echo "  $0 -l unit           # Run unit tests only"
            echo "  $0 --coverage        # Run with coverage report"
            exit 0
            ;;
        *)
            PATTERN="$1"
            shift
            ;;
    esac
done

# Function to run tests
run_tests() {
    echo -e "${BLUE}🧪 Running tests...${NC}"
    
    cd "$BUILD_DIR" || exit 1
    
    # Build test command
    TEST_CMD="ctest"
    
    if [ -n "$PATTERN" ]; then
        TEST_CMD="$TEST_CMD -R \"$PATTERN\""
        echo -e "${YELLOW}  Pattern: $PATTERN${NC}"
    fi
    
    if [ -n "$LABEL" ]; then
        TEST_CMD="$TEST_CMD -L \"$LABEL\""
        echo -e "${YELLOW}  Label: $LABEL${NC}"
    fi
    
    if [ $VERBOSE -eq 1 ]; then
        TEST_CMD="$TEST_CMD -V"
    else
        TEST_CMD="$TEST_CMD --output-on-failure"
    fi
    
    # Run tests
    START_TIME=$(date +%s)
    
    if eval $TEST_CMD; then
        END_TIME=$(date +%s)
        DURATION=$((END_TIME - START_TIME))
        echo -e "${GREEN}✅ All tests passed in ${DURATION}s${NC}"
        
        # Generate coverage if requested
        if [ $COVERAGE -eq 1 ]; then
            generate_coverage
        fi
        
        return 0
    else
        END_TIME=$(date +%s)
        DURATION=$((END_TIME - START_TIME))
        echo -e "${RED}❌ Tests failed after ${DURATION}s${NC}"
        return 1
    fi
}

# Function to generate coverage report
generate_coverage() {
    echo -e "${BLUE}📊 Generating coverage report...${NC}"
    
    # Check if lcov is available
    if ! command -v lcov &> /dev/null; then
        echo -e "${YELLOW}⚠️  lcov not found - skipping coverage${NC}"
        return
    fi
    
    # Generate coverage
    lcov --directory . --capture --output-file coverage.info 2>/dev/null
    lcov --remove coverage.info '/usr/*' '*/build/_deps/*' '*/tests/*' --output-file coverage.info 2>/dev/null
    
    # Generate HTML report if genhtml is available
    if command -v genhtml &> /dev/null; then
        genhtml coverage.info --output-directory coverage_report 2>/dev/null
        echo -e "${GREEN}✅ Coverage report generated in $BUILD_DIR/coverage_report/index.html${NC}"
    fi
    
    # Show summary
    echo -e "${BLUE}Coverage Summary:${NC}"
    lcov --list coverage.info | tail -20
}

# Function to build tests
build_tests() {
    echo -e "${BLUE}🔨 Building tests...${NC}"
    
    # Create build directory if it doesn't exist
    if [ ! -d "$BUILD_DIR" ]; then
        mkdir -p "$BUILD_DIR"
        cd "$BUILD_DIR"
        
        CMAKE_FLAGS="-DZIPPER_BUILD_TESTS=ON -DZIPPER_BUILD_BENCHMARKS=ON"
        
        if [ $COVERAGE -eq 1 ]; then
            CMAKE_FLAGS="$CMAKE_FLAGS -DZIPPER_ENABLE_COVERAGE=ON"
        fi
        
        cmake .. $CMAKE_FLAGS
    else
        cd "$BUILD_DIR"
    fi
    
    # Build
    if command -v nproc &> /dev/null; then
        JOBS=$(nproc)
    else
        JOBS=4
    fi
    
    make -j$JOBS
    cd ..
}

# Function for watch mode
watch_tests() {
    echo -e "${BLUE}👀 Watching for changes...${NC}"
    echo -e "${YELLOW}Press Ctrl+C to stop${NC}"
    
    # Check if fswatch or inotifywait is available
    if command -v fswatch &> /dev/null; then
        WATCH_CMD="fswatch -r include/ tests/ -e '.*\.swp' -e '.*~' -e '.git'"
    elif command -v inotifywait &> /dev/null; then
        WATCH_CMD="inotifywait -r -e modify,create,delete include/ tests/"
    else
        echo -e "${RED}❌ No file watcher found (install fswatch or inotify-tools)${NC}"
        exit 1
    fi
    
    # Initial run
    run_tests
    
    # Watch for changes
    while true; do
        eval $WATCH_CMD | while read -r event; do
            clear
            echo -e "${BLUE}🔄 File changed, re-running tests...${NC}"
            build_tests
            run_tests
            break
        done
    done
}

# Main execution
echo -e "${BLUE}╔════════════════════════════════════╗${NC}"
echo -e "${BLUE}║    ImmerZipper Test Runner 🚀      ║${NC}"
echo -e "${BLUE}╚════════════════════════════════════╝${NC}"
echo ""

# Build tests first
build_tests

# Run tests or watch mode
if [ $WATCH -eq 1 ]; then
    watch_tests
else
    run_tests
fi