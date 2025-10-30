#!/bin/bash
set -e

# Navigate to script directory
cd "$(dirname "$0")"

echo "Installing immer-zipper vendor dependencies..."

# Define repos and versions
IMMER_REPO="https://github.com/arximboldi/immer.git"
IMMER_TAG="v0.8.1"
IMMER_DIR="vendor/immer"

INLINED_VECTOR_REPO="https://github.com/lloyal-ai/inlined-vector.git"
INLINED_VECTOR_TAG="v5.7.1"
INLINED_VECTOR_DIR="vendor/inlined-vector"

# --- Clone Immer ---
if [ ! -d "$IMMER_DIR" ]; then
  echo "Cloning Immer $IMMER_TAG..."
  git clone $IMMER_REPO --branch $IMMER_TAG --depth 1 $IMMER_DIR
else
  echo "Immer source already present at $IMMER_DIR"
fi

# --- Clone lloyal::InlinedVector ---
if [ ! -d "$INLINED_VECTOR_DIR" ]; then
  echo "Cloning lloyal::InlinedVector $INLINED_VECTOR_TAG..."
  git clone $INLINED_VECTOR_REPO --branch $INLINED_VECTOR_TAG --depth 1 $INLINED_VECTOR_DIR
else
  echo "lloyal::InlinedVector source already present at $INLINED_VECTOR_DIR"
fi

# --- Copy Headers to include/ ---
echo "Copying headers to include/..."

# Copy Immer headers
if [ -d "$IMMER_DIR/immer" ]; then
  rm -rf include/immer
  cp -R "$IMMER_DIR/immer" include/
  echo "✅ Immer headers copied to include/immer/"
fi

# Copy lloyal::InlinedVector header
if [ -f "$INLINED_VECTOR_DIR/include/inlined_vector.hpp" ]; then
  cp "$INLINED_VECTOR_DIR/include/inlined_vector.hpp" include/
  echo "✅ lloyal::InlinedVector header copied to include/inlined_vector.hpp"
fi

echo ""
echo "✅ Vendor install complete!"
echo "   - Immer: $IMMER_TAG"
echo "   - lloyal::InlinedVector: $INLINED_VECTOR_TAG"
