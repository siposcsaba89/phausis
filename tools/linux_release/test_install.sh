set -euo pipefail

[ "$(id -u)" != 0 ] || { echo "Run this as a user, not as root" >&2; exit 1; }

installer=$(realpath -- "$1")
root=$(mktemp -d)
trap 'rm -rf -- "$root"' EXIT
export HOME="$root/home of a user"
unset XDG_DATA_HOME
folder=$HOME/.local/opt/pixellight
data=$HOME/.local/share/PixelLight
entry=$HOME/.local/share/applications/PixelLight.desktop

check()
{
    "$@" || { echo "FAILED: $*" >&2; exit 1; }
}

refused()
{
    if sh "$installer" "$@" >/dev/null 2>&1; then
        echo "FAILED: installed with $*" >&2
        exit 1
    fi
}

mkdir -p "$data"
echo edits > "$data/edits.db"

sh "$installer" >/dev/null
check test -x "$folder/pixellight"
check test -f "$entry"
"$HOME/.local/bin/pixellight-cli" --version
"$HOME/.local/bin/pixellight-cli" --help >/dev/null
for program in "$folder/pixellight" "$folder/pixellight-cli" "$folder/pixellight-mcp" "$folder"/lib/*.so*; do
    check test -z "$(ldd "$program" | grep 'not found' || true)"
done

echo mine > "$folder/mine.txt"
echo mine > "$folder/lib/mine.txt"
sh "$installer" >/dev/null
check test -x "$folder/pixellight"
check test -f "$folder/mine.txt"

sh "$folder/uninstall.sh" >/dev/null
check test ! -e "$folder/pixellight"
check test ! -e "$entry"
check test ! -e "$HOME/.local/bin/pixellight"
check test ! -L "$HOME/.local/bin/pixellight"
check test "$(cat "$folder/mine.txt" "$folder/lib/mine.txt")" = "$(printf 'mine\nmine')"
check test "$(cat "$data/edits.db")" = edits

mkdir -p "$root/photos"
echo photo > "$root/photos/a.raw"

rm -rf -- "$folder"
sh "$installer" >/dev/null
ln -sfn /usr/bin/true "$HOME/.local/bin/pixellight-cli"
sh "$installer" >/dev/null
check test "$(readlink "$HOME/.local/bin/pixellight-cli")" = /usr/bin/true
mv "$folder/manual" "$root/manual"
mkdir "$root/foreign"
echo mine > "$root/foreign/en.html"
ln -s "$root/foreign" "$folder/manual"
refused
check test "$(cat "$root/foreign/en.html")" = mine
check test -x "$folder/pixellight"
sh "$folder/uninstall.sh" >/dev/null
check test "$(cat "$root/foreign/en.html")" = mine
check test "$(readlink "$HOME/.local/bin/pixellight-cli")" = /usr/bin/true
check test ! -e "$folder/pixellight"
refused "--prefix=$root/photos"
refused "--prefix=$data"
refused "--prefix=$data/program"
refused "--prefix=$HOME"
refused "--prefix="
check test "$(ls -A "$root/photos")" = a.raw
check test "$(cat "$data/edits.db")" = edits

sh "$installer" "--prefix=$root/other place" >/dev/null
sh "$root/other place/uninstall.sh" >/dev/null
check test ! -e "$root/other place"
echo "The installer and the uninstaller work"
