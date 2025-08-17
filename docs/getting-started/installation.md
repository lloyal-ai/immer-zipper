# Installation

immer-zipper is a header-only library that can be easily integrated into your C++ project.

## Requirements

- **C++ Compiler**: C++17 or later (GCC 7+, Clang 5+, MSVC 2017+)
- **CMake**: Version 3.14 or higher
- **Dependencies**: [immer](https://github.com/arximboldi/immer) (fetched automatically)

## Installation Methods

### Method 1: CMake FetchContent (Recommended)

Add the following to your `CMakeLists.txt`:

```cmake
include(FetchContent)

# Fetch immer-zipper
FetchContent_Declare(
    immer-zipper
    GIT_REPOSITORY https://github.com/lloyal-ai/immer-zipper.git
    GIT_TAG main  # or specific version tag
)
FetchContent_MakeAvailable(immer-zipper)

# Link to your target
target_link_libraries(your_target PRIVATE immer-zipper::core)
```

### Method 2: Git Submodule

```bash
# Add as submodule
git submodule add https://github.com/lloyal-ai/immer-zipper.git external/immer-zipper
git submodule update --init --recursive

# In your CMakeLists.txt
add_subdirectory(external/immer-zipper)
target_link_libraries(your_target PRIVATE immer-zipper::core)
```

### Method 3: Header-Only Include

Since immer-zipper is header-only, you can simply copy the `include/zipper` directory to your project:

```bash
# Download the repository
git clone https://github.com/lloyal-ai/immer-zipper.git

# Copy headers to your project
cp -r immer-zipper/include/zipper your_project/include/

# You'll also need immer
git clone https://github.com/arximboldi/immer.git
cp -r immer/immer your_project/include/
```

Then include in your code:
```cpp
#include <zipper/core/zipper.hpp>
```

## Optional Modules

immer-zipper is modular. Enable additional features as needed:

### Core Module (Always Available)
```cmake
target_link_libraries(your_target PRIVATE immer-zipper::core)
```
Provides: Basic zipper navigation, modifications, auto-commit

### Concurrency Module
```cmake
target_link_libraries(your_target PRIVATE immer-zipper::concurrency)
```
Provides: Thread-safe `ConcurrentZipper` with lock-free operations

### Serialization Module
```cmake
target_link_libraries(your_target PRIVATE immer-zipper::serialization)
```
Provides: `PersistentZipper` for save/load operations
Requires: [cereal](https://github.com/USCiLab/cereal) library

### Snapshots Module
```cmake
target_link_libraries(your_target PRIVATE immer-zipper::snapshots)
```
Provides: `SnapshotManager` for differential state management

### Transients Module
```cmake
target_link_libraries(your_target PRIVATE immer-zipper::transients)
```
Provides: `TransientZipper` for efficient batch operations

### Branching Module
```cmake
target_link_libraries(your_target PRIVATE immer-zipper::branching)
```
Provides: `BranchingZipper` for counterfactual exploration

## Configuration Options

### Compile-Time Flags

Configure behavior through CMake or preprocessor definitions:

```cmake
# Enable all modules
target_compile_definitions(your_target PRIVATE
    ZIPPER_WITH_CONCURRENCY=1
    ZIPPER_WITH_SERIALIZATION=1
    ZIPPER_WITH_SNAPSHOTS=1
    ZIPPER_WITH_TRANSIENTS=1
    ZIPPER_WITH_BRANCHING=1
)

# Enable debug assertions
target_compile_definitions(your_target PRIVATE ZIPPER_DEBUG_ASSERTS=1)

# Use expected<T,E> for error handling (C++23)
target_compile_definitions(your_target PRIVATE ZIPPER_WITH_EXPECTED=1)
```

### Memory Policy Configuration

For specific memory management needs:

```cpp
// In your configuration header before including zipper
#include <immer/memory_policy.hpp>

// For single-threaded optimization
using zipper_memory_policy = immer::memory_policy<
    immer::free_list_heap_policy,
    immer::unsafe_refcount_policy
>;

// For garbage collection (deep trees >50k levels)
using zipper_memory_policy = immer::memory_policy<
    immer::heap_policy<immer::gc_heap>,
    immer::no_refcount_policy
>;
```

## Building Tests and Examples

To build the included tests and examples:

```bash
git clone https://github.com/lloyal-ai/immer-zipper.git
cd immer-zipper
mkdir build && cd build
cmake .. -DZIPPER_BUILD_TESTS=ON -DZIPPER_BUILD_EXAMPLES=ON
make

# Run tests
./test_complete

# Run examples
./minimal_example
```

## Troubleshooting

### Issue: CMake can't find immer
**Solution**: Ensure FetchContent is enabled or manually provide immer path:
```cmake
set(immer_DIR /path/to/immer)
find_package(immer REQUIRED)
```

### Issue: Compilation errors with C++14
**Solution**: immer-zipper requires C++17:
```cmake
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
```

### Issue: Stack overflow with deep trees
**Solution**: See [Deep Trees](../advanced/deep-trees.md) for solutions

## Platform-Specific Notes

### macOS
- Default stack size: 8MB
- For deep trees: `ulimit -s 65536`

### Linux
- Default stack size: 8MB (usually)
- For deep trees: `ulimit -s unlimited`

### Windows (MSVC)
- Stack size set at link time
- Add to CMake: `set_target_properties(your_target PROPERTIES LINK_FLAGS "/STACK:67108864")`

## Next Steps

- Continue to [Quick Start](quick-start.md) for your first zipper program
- Learn about [Core Concepts](concepts.md)
- Browse [Examples](https://github.com/lloyal-ai/immer-zipper/tree/main/examples)