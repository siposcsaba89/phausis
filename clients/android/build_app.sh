#!/bin/sh
# Makes and signs the app: build_app.sh BUILD_FOLDER KEY_FOLDER
# With ANDROID_HOME, JAVA_HOME, ANDROID_NDK_HOME and VCPKG_ROOT set, after cmake has built the targets "pixellight_app" and "measure".
set -e
here=$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || pwd)
tools=$ANDROID_HOME/build-tools/36.1.0
platform=$ANDROID_HOME/platforms/android-36/android.jar
desktop=$1/clients/desktop/Release
work=$1/app
key=$2/debug.keystore
export PATH="$JAVA_HOME/bin:$PATH"

# SDL refuses to start when its Java files are of another version than its library
header=$VCPKG_ROOT/installed/arm64-android-pixellight/include/SDL3/SDL_version.h
number() { sed -n "s/^#define SDL_$1_VERSION *\([0-9]*\).*/\1/p" "$header"; }
version=$(number MAJOR).$(number MINOR).$(number MICRO)
source=$VCPKG_ROOT/downloads/libsdl-org-SDL-release-$version.tar.gz
[ -f "$source" ] || { echo "$source is missing: https://github.com/libsdl-org/SDL/archive/release-$version.tar.gz"; exit 1; }

rm -rf "$work"
mkdir -p "$work/package/assets/program" "$work/classes" "$work/package/lib/arm64-v8a" "$work/sdl"
tar -xzf - -C "$work/sdl" --strip-components=1 "SDL-release-$version/android-project" < "$source"
for part in ui fonts manual profiles lenses licences CREDITS.md; do
    cp -r "$desktop/$part" "$work/package/assets/program"
done
strip=$(echo "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin/llvm-strip*)
"$strip" "$1/clients/android/Release/libpixellight.so" -o "$work/package/lib/arm64-v8a/libpixellight.so"
"$strip" "$1/clients/android_measure/Release/libmeasure.so" -o "$work/package/lib/arm64-v8a/libmeasure.so"
javac -nowarn --release 17 -classpath "$platform" -d "$work/classes" "$here"/app/com/pixellight/app/*.java \
    "$here/../android_measure/app/com/pixellight/measure/MeasureActivity.java" "$work"/sdl/android-project/app/src/main/java/org/libsdl/app/*.java
jar cf "$work/classes.jar" -C "$work/classes" .
java -cp "$tools/lib/d8.jar" com.android.tools.r8.D8 --release --min-api 33 --lib "$platform" --output "$work/package" "$work/classes.jar"
"$tools/aapt2" compile --dir "$here/app/res" -o "$work/resources.zip"
"$tools/aapt2" link -o "$work/unsigned.apk" -I "$platform" --manifest "$here/app/AndroidManifest.xml" "$work/resources.zip"
# not with aapt2 -A, which on Windows writes "\" into the names
(cd "$work/package" && jar uf ../unsigned.apk classes.dex lib assets)
"$tools/zipalign" -f -P 16 4 "$work/unsigned.apk" "$work/aligned.apk"
[ -f "$key" ] || { echo "$key is missing. Another key would lose the settings on the tablet"; exit 1; }
java -jar "$tools/lib/apksigner.jar" sign --ks "$key" --ks-pass pass:android --out "$work/PixelLight.apk" "$work/aligned.apk"
rm -r "$work/sdl" "$work/unsigned.apk" "$work/aligned.apk"
ls -l "$work/PixelLight.apk"
