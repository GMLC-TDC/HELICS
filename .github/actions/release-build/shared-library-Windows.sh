#!/bin/bash
set -euo pipefail
# This uses bash variable substitution for:
# - getting the cmake directory for running cpack with an absolute path (chocolatey has an unfortunately named alias)

echo "Building shared library with Ninja for ${BUILD_ARCH}"

# Unset VCPKG_ROOT for GitHub actions environment
unset VCPKG_ROOT

# Install SWIG
choco install -y swig

# Keep MSVC's link.exe ahead of Git Bash's link.exe.
msvc_compiler="$(command -v cl.exe)"
export PATH="${msvc_compiler%/*}:$PATH"

# Find cpack command (chocolatey has a command with the same name)
cpack_dir="$(command -v cmake)"
cpack_dir="${cpack_dir%/cmake}"

# Build
mkdir build && cd build || exit
cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl \
    "-DBOOST_INSTALL_PATH=${BOOST_ROOT}" "-DCMAKE_PROJECT_INCLUDE:FILEPATH=${HELICS_CI_DEPENDENCY_CACHE_CONFIG}" \
    -DHELICS_ENABLE_PACKAGE_BUILD=ON -DSTATIC_STANDARD_LIB=static -DHELICS_USE_ZMQ_STATIC_LIBRARY=ON \
    -DHELICS_BUILD_APP_EXECUTABLES=OFF -DHELICS_DISABLE_WEBSERVER=ON -DHELICS_BUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF ..
cmake --build . --config Release
"${cpack_dir}/cpack" -G "TGZ" -C Release -B "$(pwd)/../artifact"
cd ../artifact || exit
rm -rf _CPack_Packages
ARCHIVE_FILE="$(ls Helics-*)"
mv "$ARCHIVE_FILE" "${ARCHIVE_FILE/Helics-/Helics-shared-}"
