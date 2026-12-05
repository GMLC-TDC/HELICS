#!/bin/bash
set -euo pipefail

version=$1
sha256=$2
destination=$3
directory="boost_${version//./_}"

if command -v cygpath >/dev/null 2>&1; then
    destination=$(cygpath -u -- "$destination")
fi

archive=$(mktemp)
trap 'rm -f -- "$archive"' EXIT

curl --fail --silent --show-error --location --retry 3 --output "$archive" \
    "https://archives.boost.io/release/${version}/source/${directory}.tar.bz2"
echo "${sha256}  ${archive}" | sha256sum -c -

mkdir -p -- "$destination"
# Read from stdin to avoid drive-letter handling in tar.
(
    cd -- "$destination"
    tar -xjf - --strip-components=1 "$directory/boost"
) <"$archive"
test -s "$destination/boost/version.hpp"
test -s "$destination/boost/config.hpp"
