#!/bin/bash
# This uses bash variable substitution for:
# - getting the cmake directory for running cpack with an absolute path (chocolatey has an unfortunately named alias)

set -euo pipefail

echo "Building ${CPACK_GEN} benchmarks with Ninja for ${BUILD_ARCH}"

# Unset VCPKG_ROOT for GitHub actions environment
unset VCPKG_ROOT

# Mark the workspace and known submodule paths as safe for nested git operations.
git config --global --add safe.directory "$(pwd)"
if [ -f .gitmodules ]; then
    while read -r submodule_path; do
        git config --global --add safe.directory "$(pwd)/${submodule_path}"
    done < <(git config --file .gitmodules --get-regexp path | awk '{print $2}')
fi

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
    -DCMAKE_CXX_STANDARD=20 -DHELICS_ENABLE_PACKAGE_BUILD=ON -DSTATIC_STANDARD_LIB=static \
    -DHELICS_USE_ZMQ_STATIC_LIBRARY=ON -DHELICS_BUILD_EXAMPLES=OFF -DHELICS_BUILD_APP_EXECUTABLES=OFF \
    -DHELICS_DISABLE_WEBSERVER=ON -DHELICS_BUILD_BENCHMARKS=ON -DBUILD_TESTING=OFF ..
cmake --build . --config Release
"${cpack_dir}/cpack" -G "${CPACK_GEN}" -C Release -B "$(pwd)/../artifact"
cd ../artifact || exit
rm -rf _CPack_Packages
