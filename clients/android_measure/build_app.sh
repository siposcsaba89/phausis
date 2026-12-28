#!/bin/sh
# Makes and signs the app: build_app.sh BUILD_FOLDER KEY_FOLDER
# With ANDROID_HOME, JAVA_HOME and ANDROID_NDK_HOME set, after cmake has built the target "measure".
set -e
here=$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || pwd)
root=$here/../..
tools=$ANDROID_HOME/build-tools/36.1.0
platform=$ANDROID_HOME/platforms/android-36/android.jar
work=$1/android_app
key=$2/debug.keystore
export PATH="$JAVA_HOME/bin:$PATH"

rm -rf "$work"
mkdir -p "$work/assets/program" "$work/classes" "$work/package/lib/arm64-v8a" "$2"
cp -r "$root/profiles" "$root/lenses" "$work/assets/program"
strip=$(echo "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin/llvm-strip*)
"$strip" "$1/clients/android_measure/Release/libmeasure.so" -o "$work/package/lib/arm64-v8a/libmeasure.so"
for tests in core rawio; do
    "$strip" "$1/submodules/$tests/Release/${tests}_tests" -o "$work/package/lib/arm64-v8a/lib${tests}_tests.so"
done
javac --release 17 -classpath "$platform" -d "$work/classes" "$here/app/com/pixellight/measure/MeasureActivity.java"
jar cf "$work/classes.jar" -C "$work/classes" .
java -cp "$tools/lib/d8.jar" com.android.tools.r8.D8 --release --min-api 33 --lib "$platform" --output "$work/package" "$work/classes.jar"
"$tools/aapt2" link -o "$work/unsigned.apk" -I "$platform" --manifest "$here/app/AndroidManifest.xml" -A "$work/assets"
(cd "$work/package" && jar uf ../unsigned.apk classes.dex lib)
"$tools/zipalign" -f -P 16 4 "$work/unsigned.apk" "$work/aligned.apk"
[ -f "$key" ] || keytool -genkeypair -keystore "$key" -storepass android -keypass android -alias debug -keyalg RSA -validity 10000 \
    -dname "CN=PixelLight test"
java -jar "$tools/lib/apksigner.jar" sign --ks "$key" --ks-pass pass:android --out "$work/measure.apk" "$work/aligned.apk"
echo "$work/measure.apk"
