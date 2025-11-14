#!/bin/bash
# Clean any existing build
rm -rf build

# Create build directory
mkdir -p build
cd build

# Configure with cmake using conda environment compilers
cmake .. \
  -Dpybind11_DIR=$(python3 -m pybind11 --cmakedir) \
  -DCMAKE_BUILD_TYPE=Release
  # ← REMOVED the backslash here - it was causing the error

# Build the module
cmake --build . --config Release

cd ..

echo "Compiling student_agent.cpp to student_agent_module..."
g++ -O3 -Wall -shared -std=c++17 -fPIC \
  $(python3 -m pybind11 --includes) \
  student_agent.cpp \
  -o student_agent_module$(python3-config --extension-suffix)

echo "Compilation finished."