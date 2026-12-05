#!/bin/bash
set -euo pipefail
# This uses bash variable substitution for:
# - getting the cmake directory for running cpack with an absolute path (chocolatey has an unfortunately named alias)
# - moving the generated installer with a rename to add msvcYYYY to the file name

echo "Building with Ninja Multi-Config for ${BUILD_ARCH}"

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
cmake -G "Ninja Multi-Config" -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl \
    "-DBOOST_INSTALL_PATH=${BOOST_ROOT}" "-DCMAKE_PROJECT_INCLUDE:FILEPATH=${HELICS_CI_DEPENDENCY_CACHE_CONFIG}" \
    -DHELICS_ENABLE_PACKAGE_BUILD=ON -DHELICS_BUILD_CXX_SHARED_LIB=ON -DHELICS_BUILD_EXAMPLES=OFF \
    -DBUILD_TESTING=OFF -DHELICS_BUILD_APP_EXECUTABLES=OFF -DHELICS_BUILD_APP_LIBRARY=ON -DHELICS_DISABLE_C_SHARED_LIB=ON ..
cmake --build . --config Debug
echo "Packing Debug"
"${cpack_dir}/cpack" -G "ZIP" -C Debug -B "$(pwd)/../tmp_dir"

pushd ../tmp_dir || exit
rm -rf _CPack_Packages
ZIP_FILE="$(ls Helics-*.zip)"
7z x "$ZIP_FILE" -y
rm "$ZIP_FILE"
popd || exit

cmake --build . --config Release
echo "Packing Release"
"${cpack_dir}/cpack" -G "ZIP" -C Release -B "$(pwd)/../tmp_dir"
cd ../tmp_dir || exit
rm -rf _CPack_Packages
ZIP_FILE="$(ls Helics-*.zip)"
7z x "$ZIP_FILE" -y
rm "$ZIP_FILE"
# shellcheck disable=SC2035
# using * instead of -- * or ./* because weird things with paths have happened before with 7z on Windows
# may be okay to change it with careful testing to make sure things don't break
7z a "$ZIP_FILE" -r *
mkdir ../artifact
mv "$ZIP_FILE" "../artifact/${ZIP_FILE/-win/-${MSVC_VER}-win}"
