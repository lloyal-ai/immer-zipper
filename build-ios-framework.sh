#!/bin/bash
set -e

# Build immer-zipper for iOS
# All dependencies (immer, cereal, lloyal::InlinedVector) are header-only

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build-ios"

echo "Building immer-zipper for iOS..."

# Clean previous build (including xcframework output)
rm -rf "${BUILD_DIR}"
rm -rf "${SCRIPT_DIR}/build-apple"
mkdir -p "${BUILD_DIR}"

# Build for iOS device (arm64)
echo "Building for iOS arm64..."
cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}/ios-arm64" \
    -G Xcode \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_XCODE_ATTRIBUTE_ONLY_ACTIVE_ARCH=NO \
    -DCMAKE_IOS_INSTALL_COMBINED=YES \
    -DCMAKE_BUILD_TYPE=Release \
    -DZIPPER_BUILD_TESTS=OFF \
    -DZIPPER_BUILD_EXAMPLES=OFF \
    -DZIPPER_BUILD_BENCHMARKS=OFF

cmake --build "${BUILD_DIR}/ios-arm64" --config Release

# Build for iOS simulator (arm64 + x86_64)
echo "Building for iOS Simulator..."
cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}/ios-simulator" \
    -G Xcode \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
    -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
    -DCMAKE_XCODE_ATTRIBUTE_ONLY_ACTIVE_ARCH=NO \
    -DCMAKE_OSX_SYSROOT=iphonesimulator \
    -DCMAKE_BUILD_TYPE=Release \
    -DZIPPER_BUILD_TESTS=OFF \
    -DZIPPER_BUILD_EXAMPLES=OFF \
    -DZIPPER_BUILD_BENCHMARKS=OFF

cmake --build "${BUILD_DIR}/ios-simulator" --config Release

# Create framework structure for device
DEVICE_FRAMEWORK="${BUILD_DIR}/ios-arm64-framework/immer-zipper.framework"
mkdir -p "${DEVICE_FRAMEWORK}/Headers"

# Create framework structure for simulator
SIM_FRAMEWORK="${BUILD_DIR}/ios-simulator-framework/immer-zipper.framework"
mkdir -p "${SIM_FRAMEWORK}/Headers"

# Copy headers (same for both)
cp -R "${SCRIPT_DIR}/include/zipper" "${DEVICE_FRAMEWORK}/Headers/"
cp -R "${SCRIPT_DIR}/include/immer" "${DEVICE_FRAMEWORK}/Headers/"
cp -R "${SCRIPT_DIR}/include/zipper" "${SIM_FRAMEWORK}/Headers/"
cp -R "${SCRIPT_DIR}/include/immer" "${SIM_FRAMEWORK}/Headers/"

# Create framework binary stubs (all dependencies are header-only)
echo "Creating device framework binary..."
ar rcs "${DEVICE_FRAMEWORK}/immer-zipper" /dev/null 2>/dev/null || touch "${DEVICE_FRAMEWORK}/immer-zipper"

echo "Creating simulator framework binary..."
ar rcs "${SIM_FRAMEWORK}/immer-zipper" /dev/null 2>/dev/null || touch "${SIM_FRAMEWORK}/immer-zipper"

# Create xcframework
echo "Creating xcframework..."
xcodebuild -create-xcframework \
    -framework "${DEVICE_FRAMEWORK}" \
    -framework "${SIM_FRAMEWORK}" \
    -output "${SCRIPT_DIR}/build-apple/immer-zipper.xcframework"

echo ""
echo "✅ XCFramework created at: ${SCRIPT_DIR}/build-apple/immer-zipper.xcframework"
