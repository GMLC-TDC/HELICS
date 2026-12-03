#!/bin/bash
set -euo pipefail
# This uses bash variable substitution for:
# - getting the cmake directory for running cpack with an absolute path (chocolatey has an unfortunately named alias)

echo "Building ${CPACK_GEN} installer with Ninja for ${BUILD_ARCH}"

# Unset VCPKG_ROOT for GitHub actions environment
unset VCPKG_ROOT

# Install SWIG
choco install -y swig

# Install NSIS if an NSIS installer is requested (not preinstalled on the windows-2025 images).
# Try the pinned ZIP if Chocolatey's community feed is unavailable.
if [[ "${CPACK_GEN}" == *NSIS* ]] && ! command -v makensis >/dev/null 2>&1; then
    export PATH="/c/Program Files (x86)/NSIS:${PATH}"
    if ! command -v makensis >/dev/null 2>&1; then
        choco install -y --no-progress nsis || true
    fi
    if ! command -v makensis >/dev/null 2>&1; then
        package="nsis-3.13"
        sha256="ba63dffc4410ee89193e1cb5a41989991bd77c61068da17e3156d136b7b0b3d8"
        nsis_dir=$(mktemp -d)
        trap 'rm -rf -- "$nsis_dir"' EXIT
        archive="$nsis_dir/$package.zip"
        sources=(
            "https://github.com/egoist/mygo/releases/download/$package/$package.zip"
            "https://downloads.sourceforge.net/project/nsis/NSIS%203/3.13/$package.zip?viasf=1"
        )
        for url in "${sources[@]}"; do
            if curl --fail --location --silent --show-error --connect-timeout 10 --max-time 60 --output "$archive" "$url" &&
                printf '%s  %s\n' "$sha256" "$archive" | sha256sum -c -; then
                (cd -- "$nsis_dir" && cmake -E tar xf "$package.zip")
                export PATH="$nsis_dir/$package:$PATH"
                break
            fi
        done
        if ! MSYS2_ARG_CONV_EXCL='*' makensis /VERSION; then
            echo "::error::Could not install NSIS from the verified ZIP"
            exit 1
        fi
    fi
fi

# Keep MSVC's link.exe ahead of Git Bash's link.exe.
msvc_compiler="$(command -v cl.exe)"
export PATH="${msvc_compiler%/*}:$PATH"

# Get the HELICS.ico in the correct format (not a renamed JPEG)
rm docs/logos/HELICS.ico
curl -o docs/logos/HELICS.ico https://raw.githubusercontent.com/GMLC-TDC/HELICS/v3.0.1/docs/img/HELICS.ico

# Find cpack command (chocolatey has a command with the same name)
cpack_dir="$(command -v cmake)"
cpack_dir="${cpack_dir%/cmake}"

# Build
mkdir build && cd build || exit
cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl \
    "-DBOOST_INSTALL_PATH=${BOOST_ROOT}" "-DCMAKE_PROJECT_INCLUDE:FILEPATH=${HELICS_CI_DEPENDENCY_CACHE_CONFIG}" \
    -DHELICS_ENABLE_PACKAGE_BUILD=ON -DHELICS_BUILD_JAVA_INTERFACE=ON -DSTATIC_STANDARD_LIB=static \
    -DHELICS_USE_ZMQ_STATIC_LIBRARY=ON -DHELICS_BUILD_EXAMPLES=OFF -DHELICS_BUILD_APP_EXECUTABLES=ON \
    -DHELICS_BUILD_APP_LIBRARY=ON -DBUILD_TESTING=OFF ..
cmake --build . --config Release
"${cpack_dir}/cpack" -G "${CPACK_GEN}" -C Release -B "$(pwd)/../artifact"
cd ../artifact || exit
rm -rf _CPack_Packages
