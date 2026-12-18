# Equipment Monitor — modular CI/CD migration

## Installation

1. Extract the archive into the root of your repository. Enable hidden folders if necessary.
2. Replace the old .github/workflows/ci.yml and copy the new workflow and script files. Keep the existing .github/dependabot.yml.
3. Copy CMakePresets.json into the root. The presets use CMake 3.21+ and QT_ROOT_DIR, pointing to your matching Qt kit.
4. Commit the new files and push to main. Check all three CI matrix jobs before creating a release.
5. The current CMakeLists.txt (at the time of preparation) declares VERSION 0.1.0; change it to the desired version, for example 1.1.0. No other changes to CMakeLists.txt are required.

## Local build

PowerShell (MinGW with the toolchain and Ninja on PATH):

    $env:QT_ROOT_DIR = 'C:\Qt\6.8.0\mingw_64'
    cmake --preset windows-mingw
    cmake --build --preset windows-mingw
    ctest --preset windows-mingw

Linux (GCC, Ninja and Qt installed):

    export QT_ROOT_DIR=/path/to/Qt/6.8.0/gcc_64
    cmake --preset linux-gcc
    cmake --build --preset linux-gcc
    ctest --preset linux-gcc

MSVC: set QT_ROOT_DIR to the corresponding MSVC Qt kit and use windows-msvc instead.
Existing manual CMake or Qt Creator instructions remain valid.

## Release

After the version in CMakeLists.txt and all workflow changes are committed and tested:

    git tag -a v1.1.0 -m "Equipment Monitor v1.1.0"
    git push origin v1.1.0

Only stable tags vMAJOR.MINOR.PATCH are accepted. The version must match exactly.
The Release workflow validates the tag, calls the same build/test matrix, checks Windows
runtime files, downloads artifacts from the same workflow run, creates ZIP archives,
generates SHA256SUMS.txt, then publishes using GitHub CLI and automatic release notes.
It will not publish if any dependency job fails.

If v1.1.0 (or 1.1.0) is already published, choose a new version instead.
A rerun after a successful publication is not intended to overwrite release assets.
If release creation fails after creating a draft, inspect the release before retrying.

## Permissions and validation

The publish job alone receives contents: write and actions: read; no PAT is needed.
Repository or organization policies must allow these permissions.
The scripts check required runtime files, but you should still test the first
packaged release on a clean Windows system, including SVG icons, QML, SQLite and
compiler runtime libraries. This bundle does not produce a Linux binary release.

## README update

Once a release is published, add a link to releases/latest and remove the old
note about the release predating persistence. Adjust any documentation paths
if you decide to use presets in your README (build/<preset>/...).

This is a proposed migration, not a change pushed to GitHub.
