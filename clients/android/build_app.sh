#!/bin/sh
# Makes and signs the app: build_app.sh BUILD_FOLDER KEY_FOLDER for development, build_app.sh --release BUILD_FOLDER to give away
# --release takes the key from PHAUSIS_KEY_FILE, PHAUSIS_KEY_ALIAS and PHAUSIS_KEY_PASSWORD or PHAUSIS_KEY_PASSWORD_FILE
# With ANDROID_HOME, JAVA_HOME, ANDROID_NDK_HOME and VCPKG_ROOT set, after cmake has configured the folder. Builds what is missing.
set -e
is_release=
[ "$1" != --release ] || { is_release=1; shift; }
here=$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || pwd)
tools=$ANDROID_HOME/build-tools/36.1.0
platform=$ANDROID_HOME/platforms/android-36/android.jar
desktop=$1/clients/desktop/Release
measure=$here/../android_measure
if [ "$is_release" ]; then
    work=$1/app-release
    key=${PHAUSIS_KEY_FILE:?} alias=${PHAUSIS_KEY_ALIAS:?}
    if [ "$PHAUSIS_KEY_PASSWORD_FILE" ]; then password=file:$PHAUSIS_KEY_PASSWORD_FILE
    else password=env:PHAUSIS_KEY_PASSWORD; : "${PHAUSIS_KEY_PASSWORD:?}"; fi
else
    work=$1/app
    key=$2/debug.keystore alias= password=pass:android
fi
[ -f "$key" ] || { echo "$key is missing. With another key Android refuses the app as an update"; exit 1; }
PATH="$(cd "$JAVA_HOME/bin" && pwd):$PATH"

# SDL refuses to start when its Java files are of another version than its library
triplet=$(sed -n 's/^VCPKG_TARGET_TRIPLET:[A-Z]*=//p' "$1/CMakeCache.txt" | tr -d '\r')
libraries=$(sed -n 's/^VCPKG_INSTALLED_DIR:[A-Z]*=//p' "$1/CMakeCache.txt" | tr -d '\r')
header=${libraries:-$VCPKG_ROOT/installed}/$triplet/include/SDL3/SDL_version.h
number() { sed -n "s/^#define SDL_$1_VERSION *\([0-9]*\).*/\1/p" "$header"; }
version=$(number MAJOR).$(number MINOR).$(number MICRO)
for source in "$VCPKG_ROOT/downloads/libsdl-org-SDL-"*"-$version.tar.gz"; do :; done
[ -f "$source" ] || { echo "$source is missing: https://github.com/libsdl-org/SDL/tags"; exit 1; }

# a commit has a number from GitVersion, when that is installed. MSYS_NO_PATHCONV keeps Git Bash from making a path of "/showvariable"
PHAUSIS_COMMIT_VERSION=$(cd "$here" && MSYS_NO_PATHCONV=1 dotnet dotnet-gitversion /nofetch /nonormalize /showvariable SemVer 2>/dev/null \
    | tr -d '\r' | grep -E '^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?$') || PHAUSIS_COMMIT_VERSION=
export PHAUSIS_COMMIT_VERSION
cmake=$(sed -n 's/^CMAKE_COMMAND:INTERNAL=//p' "$1/CMakeCache.txt" | tr -d '\r')
"$cmake" --build "$1" --config Release --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-10}" --target phausis_app $([ "$is_release" ] || echo measure)
library=$1/clients/android/Release/libphausis.so
name=$(sed -n '/buildVersion/,$s/.*return "\(.*\)";.*/\1/p' "$1/clients/common/version.cpp")
[ -n "$name" ] && grep -aqF "$name" "$library" || { echo "$library is not of the version \"$name\""; exit 1; }
# minutes since 1970, because Android refuses a smaller number and another branch can have fewer commits
code=$(($(date +%s) / 60))
if [ "$is_release" ]; then
    echo "$name" | grep -qE '^[0-9]+\.[0-9]+\.[0-9]+(-beta\.[0-9]+)?$' || { echo "\"$name\" is no version to give away. Configure with -DPHAUSIS_VERSION=..."; exit 1; }
    code=$(($(git -C "$here" log -1 --format=%ct) / 60))
fi

rm -rf "$work"
mkdir -p "$work/package/assets/program" "$work/classes" "$work/package/lib/arm64-v8a" "$work/sdl" "$work/generated"
tar -xzf - -C "$work/sdl" --strip-components=1 --wildcards 'SDL-*/android-project' < "$source"
for part in ui fonts manual profiles lenses licences CREDITS.md; do
    cp -r "$desktop/$part" "$work/package/assets/program"
done
repository=$here/../..
cp "$repository/release/COPYRIGHT.txt" "$repository/release/LICENCE.txt" "$repository/release/LICENCE.hu.txt" "$work/package/assets/program"
mkdir -p "$work/package/assets/program/licences/libraw-source"
cp "$repository/release/libraw-source/README.txt" "$work/package/assets/program/licences/libraw-source"
for file in camera_matrices.cpp camera_matrices.h crx.cpp crx.h nikon_compressed.cpp nikon_compressed.h reader.h; do
    cp "$repository/submodules/rawdecode/src/$file" "$work/package/assets/program/licences/libraw-source"
done
strip=$(echo "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin/llvm-strip*)
"$strip" "$library" -o "$work/package/lib/arm64-v8a/libphausis.so"
"$tools/aapt2" compile --dir "$here/app/res" -o "$work/resources.zip"
if [ "$is_release" ]; then
    sed '/<!-- development -->/,/<!-- \/development -->/d' "$here/app/AndroidManifest.xml" > "$work/AndroidManifest.xml"
    set --
else
    "$strip" "$1/clients/android_measure/Release/libmeasure.so" -o "$work/package/lib/arm64-v8a/libmeasure.so"
    cp "$here/app/AndroidManifest.xml" "$work"
    "$tools/aapt2" compile --dir "$measure/app/res" -o "$work/measure.zip"
    set -- --debug-mode "$work/measure.zip"
fi
"$tools/aapt2" link -o "$work/unsigned.apk" --java "$work/generated" -I "$platform" --manifest "$work/AndroidManifest.xml" \
    --version-code "$code" --version-name "$name" "$work/resources.zip" "$@"
[ "$is_release" ] || set -- "$measure/app/app/phausis/measure/"*.java
javac -nowarn --release 17 -classpath "$platform" -d "$work/classes" "$here"/app/app/phausis/*.java "$work/generated/app/phausis/R.java" \
    "$@" "$work"/sdl/android-project/app/src/main/java/org/libsdl/app/*.java
jar cf "$work/classes.jar" -C "$work/classes" .
java -cp "$tools/lib/d8.jar" com.android.tools.r8.D8 --release --min-api 31 --lib "$platform" --output "$work/package" "$work/classes.jar"
# not with aapt2 -A, which on Windows writes "\" into the names
(cd "$work/package" && jar uf ../unsigned.apk classes.dex lib assets)
"$tools/zipalign" -f -P 16 4 "$work/unsigned.apk" "$work/aligned.apk"
java -jar "$tools/lib/apksigner.jar" sign --ks "$key" ${alias:+--ks-key-alias "$alias"} --ks-pass "$password" --out "$work/Phausis.apk" "$work/aligned.apk"
rm -r "$work/sdl" "$work/unsigned.apk" "$work/aligned.apk"
if [ "$is_release" ]; then
    if "$tools/aapt2" dump badging "$work/Phausis.apk" | grep -q application-debuggable; then echo "The app is debuggable"; exit 1; fi
    signer=$(java -jar "$tools/lib/apksigner.jar" verify --print-certs "$work/Phausis.apk" | sed -n '1,/SHA-256/s/.*SHA-256 digest: //p' | tr -d '\r')
    result=Phausis-$name-trial-key.apk
    if [ -f "$here/release-key.sha256" ]; then
        [ "$signer" = "$(tr -d '\r' < "$here/release-key.sha256")" ] || { echo "Signed with another key than release-key.sha256 says"; rm "$work/Phausis.apk"; exit 1; }
        result=Phausis-$name-android.apk
    fi
    mv "$work/Phausis.apk" "$work/$result"
    rm -f "$work/Phausis.apk.idsig"
    (cd "$work" && sha256sum "$result" > "$result.sha256")
    "$(dirname "$strip")/llvm-objcopy" --only-keep-debug --compress-debug-sections "$library" "$work/libphausis-$name.debug"
    ls -l "$work/$result" "$work/libphausis-$name.debug"
    echo "Phausis $name, versionCode $code, key $signer"
    exit 0
fi
ls -l "$work/Phausis.apk"
echo "Phausis $name, versionCode $code"
