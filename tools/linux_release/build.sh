set -euo pipefail

work=/root/work
export VCPKG_ROOT=$work/vcpkg
export VCPKG_DEFAULT_BINARY_CACHE=$work/cache
mkdir -p "$VCPKG_DEFAULT_BINARY_CACHE"
exec 9> "$work/lock"
flock -n 9 || { echo "Waiting for another build in the work folder"; flock 9; }
[ -d "$VCPKG_ROOT" ] || git clone https://github.com/microsoft/vcpkg "$VCPKG_ROOT"
baseline=$(python3 -c 'import json; print(json.load(open("/src/vcpkg-configuration.json"))["default-registry"]["baseline"])')
git -C "$VCPKG_ROOT" cat-file -e "$baseline^{commit}" 2>/dev/null || git -C "$VCPKG_ROOT" fetch origin
git -C "$VCPKG_ROOT" checkout -q "$baseline"
"$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics

git config --global --add safe.directory '*'
rm -rf "$work/build" "$work/package"
cmake -S /src -B "$work/build" --preset release-linux-shared ${PIXELLIGHT_VERSION:+"-DPIXELLIGHT_VERSION=$PIXELLIGHT_VERSION"}
cmake --build "$work/build" --config Release -- -k 0
ctest --test-dir "$work/build" -C Release -LE gpu -j 6 --output-on-failure
cpack --config "$work/build/CPackConfig.cmake" -C Release -B "$work/package"
