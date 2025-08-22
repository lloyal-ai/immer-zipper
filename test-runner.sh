#!/bin/bash

# ============================================================================
# Jest-like Test Runner for immer-zipper
# ============================================================================
# Usage:
#   ./test-runner.sh                    # Run all tests
#   ./test-runner.sh --watch            # Watch mode
#   ./test-runner.sh --coverage         # Run with coverage
#   ./test-runner.sh --filter "api*"    # Run specific tests
#   ./test-runner.sh --verbose          # Detailed output
#   ./test-runner.sh --help             # Show help

set -e

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
MAGENTA='\033[0;35m'
CYAN='\033[0;36m'
BOLD='\033[1m'
NC='\033[0m' # No Color

# Default settings
BUILD_DIR="build"
WATCH_MODE=0
COVERAGE_MODE=0
VERBOSE_MODE=0
FILTER=""
CONTINUOUS_MODE=0

# Parse arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        --watch|-w)
            WATCH_MODE=1
            shift
            ;;
        --coverage|-c)
            COVERAGE_MODE=1
            shift
            ;;
        --filter|-f)
            FILTER="$2"
            shift 2
            ;;
        --verbose|-v)
            VERBOSE_MODE=1
            shift
            ;;
        --continuous)
            CONTINUOUS_MODE=1
            shift
            ;;
        --help|-h)
            echo "Jest-like Test Runner for immer-zipper"
            echo ""
            echo "Usage: $0 [options]"
            echo ""
            echo "Options:"
            echo "  --watch, -w         Watch files for changes and rerun tests"
            echo "  --coverage, -c      Generate coverage report"
            echo "  --filter, -f <pat>  Run only tests matching pattern"
            echo "  --verbose, -v       Show detailed test output"
            echo "  --continuous        Run tests continuously (CI mode)"
            echo "  --help, -h          Show this help message"
            echo ""
            echo "Examples:"
            echo "  $0 --watch                    # Watch mode"
            echo "  $0 --coverage                 # With coverage"
            echo "  $0 --filter \"persistence*\"    # Run specific tests"
            echo "  $0 -w -v                      # Watch with verbose output"
            exit 0
            ;;
        *)
            echo "Unknown option: $1"
            echo "Use --help for usage information"
            exit 1
            ;;
    esac
done

# Function to print header
print_header() {
    echo ""
    echo -e "${BOLD}${CYAN}╔════════════════════════════════════════════════════════════════╗${NC}"
    echo -e "${BOLD}${CYAN}║                    immer-zipper Test Suite                        ║${NC}"
    echo -e "${BOLD}${CYAN}╚════════════════════════════════════════════════════════════════╝${NC}"
    echo ""
}

# Function to run tests
run_tests() {
    clear
    print_header
    
    # Configure build based on coverage mode
    if [ "$COVERAGE_MODE" = "1" ]; then
        echo -e "${YELLOW}🔬 Building with coverage enabled...${NC}"
        cd "$BUILD_DIR"
        cmake .. -DCMAKE_BUILD_TYPE=Debug -DZIPPER_ENABLE_COVERAGE=ON -DZIPPER_BUILD_TESTS=ON > /dev/null 2>&1
        cd ..
    else
        echo -e "${BLUE}🔨 Building tests...${NC}"
        cd "$BUILD_DIR"
        cmake .. -DCMAKE_BUILD_TYPE=Release -DZIPPER_BUILD_TESTS=ON > /dev/null 2>&1
        cd ..
    fi
    
    # Build tests
    cmake --build "$BUILD_DIR" --parallel $(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4) 2>&1 | \
        grep -E "^\[" | \
        sed "s/\[.*\]/[${GREEN}✓${NC}]/" || true
    
    echo ""
    echo -e "${BOLD}${BLUE}Running Tests${NC}"
    echo -e "${BLUE}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
    
    # Prepare CTest arguments
    CTEST_ARGS="--output-on-failure"
    
    if [ "$VERBOSE_MODE" = "1" ]; then
        CTEST_ARGS="$CTEST_ARGS --verbose"
    else
        CTEST_ARGS="$CTEST_ARGS --progress"
    fi
    
    if [ ! -z "$FILTER" ]; then
        CTEST_ARGS="$CTEST_ARGS -R $FILTER"
        echo -e "${YELLOW}Filter: $FILTER${NC}"
    fi
    
    # Run tests and capture output
    cd "$BUILD_DIR"
    
    # Run tests with nice formatting
    if ctest $CTEST_ARGS 2>&1 | while IFS= read -r line; do
        if [[ "$line" == *"Test #"*": "* ]]; then
            if [[ "$line" == *"Passed"* ]]; then
                echo -e "${GREEN}✓${NC} ${line}"
            elif [[ "$line" == *"Failed"* ]]; then
                echo -e "${RED}✗${NC} ${line}"
            else
                echo "  $line"
            fi
        elif [[ "$line" == *"% tests passed"* ]]; then
            if [[ "$line" == "100% tests passed"* ]]; then
                echo ""
                echo -e "${GREEN}${BOLD}$line${NC}"
            else
                echo ""
                echo -e "${RED}${BOLD}$line${NC}"
            fi
        elif [[ "$line" == *"The following tests FAILED"* ]]; then
            echo -e "${RED}$line${NC}"
        else
            echo "$line"
        fi
    done; then
        TEST_RESULT=0
    else
        TEST_RESULT=1
    fi
    
    cd ..
    
    # Generate coverage report if enabled
    if [ "$COVERAGE_MODE" = "1" ] && [ "$TEST_RESULT" = "0" ]; then
        echo ""
        echo -e "${BOLD}${MAGENTA}Coverage Report${NC}"
        echo -e "${MAGENTA}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
        
        cd "$BUILD_DIR"
        
        # Check if lcov is available
        if command -v lcov &> /dev/null && command -v genhtml &> /dev/null; then
            # Generate coverage report
            lcov --directory . --capture --output-file coverage.info 2>/dev/null
            lcov --remove coverage.info '/usr/*' '*/build/_deps/*' '*test*' --output-file coverage.info 2>/dev/null
            
            # Generate HTML report
            genhtml coverage.info --output-directory coverage_report 2>/dev/null
            
            # Display summary
            echo -e "${GREEN}Coverage report generated in: $BUILD_DIR/coverage_report/index.html${NC}"
            
            # Extract and display coverage percentage
            COVERAGE_PCT=$(lcov --summary coverage.info 2>&1 | grep "lines" | sed 's/.*: \([0-9.]*\)%.*/\1/')
            if [ ! -z "$COVERAGE_PCT" ]; then
                echo ""
                if (( $(echo "$COVERAGE_PCT > 80" | bc -l) )); then
                    echo -e "${GREEN}${BOLD}Overall Coverage: $COVERAGE_PCT%${NC}"
                elif (( $(echo "$COVERAGE_PCT > 60" | bc -l) )); then
                    echo -e "${YELLOW}${BOLD}Overall Coverage: $COVERAGE_PCT%${NC}"
                else
                    echo -e "${RED}${BOLD}Overall Coverage: $COVERAGE_PCT%${NC}"
                fi
            fi
        else
            echo -e "${YELLOW}⚠️  lcov/genhtml not found - install for coverage reports${NC}"
            echo -e "${YELLOW}   brew install lcov  # macOS${NC}"
            echo -e "${YELLOW}   apt install lcov   # Ubuntu/Debian${NC}"
        fi
        
        cd ..
    fi
    
    echo ""
    echo -e "${BLUE}━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━${NC}"
    
    # Summary with emojis
    if [ "$TEST_RESULT" = "0" ]; then
        echo -e "${GREEN}${BOLD}✨ All tests passed!${NC}"
    else
        echo -e "${RED}${BOLD}💥 Some tests failed${NC}"
    fi
    
    return $TEST_RESULT
}

# Function to watch files
watch_files() {
    echo -e "${YELLOW}👀 Watching for changes...${NC}"
    echo -e "${YELLOW}Press Ctrl+C to exit${NC}"
    echo ""
    
    # Initial run
    run_tests || true
    
    # Determine watch command based on OS
    if command -v fswatch &> /dev/null; then
        # macOS with fswatch
        fswatch -o -r \
            --exclude ".*\.git.*" \
            --exclude ".*build.*" \
            --exclude ".*\.swp" \
            --exclude ".*\.o" \
            include/ tests/ | while read change; do
            echo ""
            echo -e "${YELLOW}📝 Changes detected, rerunning tests...${NC}"
            run_tests || true
        done
    elif command -v inotifywait &> /dev/null; then
        # Linux with inotify-tools
        while true; do
            inotifywait -r -e modify,create,delete \
                --exclude ".git|build|\.swp|\.o" \
                include/ tests/ 2>/dev/null
            echo ""
            echo -e "${YELLOW}📝 Changes detected, rerunning tests...${NC}"
            run_tests || true
        done
    else
        echo -e "${RED}Error: No file watcher found${NC}"
        echo -e "${YELLOW}Install fswatch (macOS) or inotify-tools (Linux) for watch mode${NC}"
        echo -e "  brew install fswatch      # macOS"
        echo -e "  apt install inotify-tools # Linux"
        exit 1
    fi
}

# Main execution
if [ ! -d "$BUILD_DIR" ]; then
    echo -e "${YELLOW}Creating build directory...${NC}"
    mkdir -p "$BUILD_DIR"
fi

if [ "$WATCH_MODE" = "1" ]; then
    watch_files
else
    run_tests
    exit $?
fi