#!/usr/bin/env bash
set -euo pipefail

: "${GITHUB_RUN_ID:?GITHUB_RUN_ID is required}"
: "${GITHUB_REPOSITORY:?GITHUB_REPOSITORY is required}"
: "${GITHUB_REF_NAME:?GITHUB_REF_NAME is required}"

bash .github/scripts/verify-version.sh "$GITHUB_REF_NAME"

mkdir -p dist artifacts
for compiler in msvc mingw; do
    artifact="equipment-monitor-windows-${compiler}-x64"
    directory="artifacts/${artifact}"
    archive="$(pwd)/dist/equipment-monitor-${GITHUB_REF_NAME}-windows-${compiler}-x64.zip"

    if [[ -e "$archive" || -e "$directory" ]]; then
        echo "Output already exists; use a clean workspace." >&2
        exit 1
    fi

    gh run download "$GITHUB_RUN_ID" \
        --repo "$GITHUB_REPOSITORY" \
        --name "$artifact" \
        --dir "$directory"

    for file in equipment-monitor.exe LICENSE Qt6Core.dll Qt6Quick.dll Qt6Sql.dll platforms/qwindows.dll sqldrivers/qsqlite.dll; do
        test -f "$directory/$file" || {
            echo "Missing required file: $directory/$file" >&2
            exit 1
        }
    done

    # Store every runtime file, including the Qt plugin and QML directories.
    (cd "$directory" && zip -q -r "$archive" .)
    unzip -tq "$archive"
done

(
    cd dist
    sha256sum ./*.zip > SHA256SUMS.txt
    sha256sum --check SHA256SUMS.txt
)
