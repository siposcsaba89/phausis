#!/bin/sh
# Makes and signs the app: build_app.sh BUILD_FOLDER KEY_FOLDER
# With ANDROID_HOME, JAVA_HOME, ANDROID_NDK_HOME and VCPKG_ROOT set, after cmake has configured the folder. Builds what is missing.
set -e
here=$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || pwd)
tools=$ANDROID_HOME/build-tools/36.1.0
platform=$ANDROID_HOME/platforms/android-36/android.jar
desktop=$1/clients/desktop/Release
work=$1/app
key=$2/debug.keystore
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
PIXELLIGHT_COMMIT_VERSION=$(cd "$here" && MSYS_NO_PATHCONV=1 dotnet dotnet-gitversion /nofetch /nonormalize /showvariable SemVer 2>/dev/null \
    | tr -d '\r' | grep -E '^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?$') || PIXELLIGHT_COMMIT_VERSION=
export PIXELLIGHT_COMMIT_VERSION
cmake=$(sed -n 's/^CMAKE_COMMAND:INTERNAL=//p' "$1/CMakeCache.txt" | tr -d '\r')
"$cmake" --build "$1" --config Release --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-10}" --target pixellight_app measure
library=$1/clients/android/Release/libpixellight.so
name=$(sed -n '/buildVersion/,$s/.*return "\(.*\)";.*/\1/p' "$1/clients/common/version.cpp")
[ -n "$name" ] && grep -aqF "$name" "$library" || { echo "$library is not of the version \"$name\""; exit 1; }
# minutes since 1970, because Android refuses a smaller number and another branch can have fewer commits
code=$(($(date +%s) / 60))

rm -rf "$work"
mkdir -p "$work/package/assets/program" "$work/classes" "$work/package/lib/arm64-v8a" "$work/sdl" "$work/generated"
tar -xzf - -C "$work/sdl" --strip-components=1 --wildcards 'SDL-*/android-project' < "$source"
for part in ui fonts manual profiles lenses licences CREDITS.md; do
    cp -r "$desktop/$part" "$work/package/assets/program"
done
strip=$(echo "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin/llvm-strip*)
"$strip" "$library" -o "$work/package/lib/arm64-v8a/libpixellight.so"
"$strip" "$1/clients/android_measure/Release/libmeasure.so" -o "$work/package/lib/arm64-v8a/libmeasure.so"
"$tools/aapt2" compile --dir "$here/app/res" -o "$work/resources.zip"
"$tools/aapt2" link -o "$work/unsigned.apk" --java "$work/generated" -I "$platform" --manifest "$here/app/AndroidManifest.xml" \
    --version-code "$code" --version-name "$name" "$work/resources.zip"
javac -nowarn --release 17 -classpath "$platform" -d "$work/classes" "$here"/app/com/pixellight/app/*.java "$work/generated/com/pixellight/app/R.java" \
    "$here/../android_measure/app/com/pixellight/measure/"*.java "$work"/sdl/android-project/app/src/main/java/org/libsdl/app/*.java
jar cf "$work/classes.jar" -C "$work/classes" .
java -cp "$tools/lib/d8.jar" com.android.tools.r8.D8 --release --min-api 31 --lib "$platform" --output "$work/package" "$work/classes.jar"
# not with aapt2 -A, which on Windows writes "\" into the names
(cd "$work/package" && jar uf ../unsigned.apk classes.dex lib assets)
"$tools/zipalign" -f -P 16 4 "$work/unsigned.apk" "$work/aligned.apk"
[ -f "$key" ] || { echo "$key is missing. Another key would lose the settings on the tablet"; exit 1; }
java -jar "$tools/lib/apksigner.jar" sign --ks "$key" --ks-pass pass:android --out "$work/PixelLight.apk" "$work/aligned.apk"
rm -r "$work/sdl" "$work/unsigned.apk" "$work/aligned.apk"
ls -l "$work/PixelLight.apk"
echo "PixelLight $name, versionCode $code"
