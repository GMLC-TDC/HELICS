#!/bin/bash
set -euo pipefail

# The first parent of the pull request merge commit is the base branch.
changed_files=$(mktemp)
trap 'rm -f -- "$changed_files"' EXIT
git diff --name-only --diff-filter=ACMRT -z HEAD^1 HEAD -- \
    '*.c' '*.cc' '*.cpp' '*.cxx' '*.h' '*.hh' '*.hpp' '*.hxx' ':(exclude)ThirdParty/**' >"$changed_files"
mapfile -d '' -t files <"$changed_files"

file_count=${#files[@]}
if ((file_count == 0)); then
    echo "No first-party C or C++ files changed. Skipping clang-tidy."
    exit 0
fi
if ((file_count > 20)); then
    echo "Skipping clang-tidy for $file_count changed C or C++ files (limit 20)."
    exit 0
fi

cmake -S . -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DHELICS_BUILD_BENCHMARKS=ON -DHELICS_BUILD_EXAMPLES=ON -DHELICS_BUILD_TESTS=ON

result=0
for file in "${files[@]}"; do
    echo "Running clang-tidy for $file"
    # run-clang-tidy treats the path filter as a regular expression.
    file_pattern=$(printf '%s' "$file" | sed 's/[][\\.^$*+?(){}|]/\\&/g')
    if ! run-clang-tidy -p build -quiet "/${file_pattern}$"; then
        result=1
    fi
done
exit "$result"
