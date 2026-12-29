set -euo pipefail

[ "$(id -u)" != 0 ] || { echo "Run this as a user, not as root" >&2; exit 1; }

installer=$(realpath -- "$1")
root=$(mktemp -d)
trap 'rm -rf -- "$root"' EXIT
export HOME="$root/home of a user"
unset XDG_DATA_HOME XDG_CACHE_HOME
folder=$HOME/.local/opt/pixellight
data=$HOME/.local/share/PixelLight
cache=$HOME/.cache/PixelLight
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

own_data="settings.json settings.json.tmp settings.lock pixellight.lock exports.json logs/a.log logs/a.dmp"
own_cache="thumbnails.db thumbnails.db-wal thumbnails.db-shm thumbnails.db-journal catalogue.db catalogue.db-wal catalogue.db-shm catalogue.db-journal kernels/a.bin"
users="edits/a.json presets/a.json looks/a.json imported.db imported.db-wal settings.json.mine unknown.txt"

fill()
{
    rm -rf -- "${1:?}" "${2:?}"
    mkdir -p "$1/logs" "$1/edits" "$1/presets" "$1/looks" "$2/kernels"
    for name in $own_data $users; do echo "$name" > "$1/$name"; done
    for name in $own_cache unknown.txt; do echo "$name" > "$2/$name"; done
}

uninstall()
{
    sh "$installer" >/dev/null
    sh "$folder/uninstall.sh" "$@" > "$root/said"
    check test ! -e "$folder/pixellight"
}

contents()
{
    find "$@" -exec ls -ld --time-style=+ {} + | sort
}

kept()
{
    for name in $users; do check test "$(cat "$1/$name")" = "$name"; done
    check test "$(cat "$2/unknown.txt")" = unknown.txt
}

gone()
{
    for name in $own_data logs; do check test ! -e "$1/$name"; done
    for name in $own_cache kernels; do check test ! -e "$2/$name"; done
}

rm -rf -- "${folder:?}"
fill "$data" "$cache"
before=$(contents "$data" "$cache")
uninstall
check test "$(contents "$data" "$cache")" = "$before"

sh "$installer" >/dev/null
if sh "$folder/uninstall.sh" --unknown >/dev/null; then echo "FAILED: took --unknown" >&2; exit 1; fi
check test -x "$folder/pixellight"
check test "$(contents "$data" "$cache")" = "$before"

uninstall --purge
gone "$data" "$cache"
kept "$data" "$cache"
check grep -qF "Kept in $data:" "$root/said"
check grep -qx "  edits" "$root/said"

fill "$root/data here/PixelLight" "$root/cache here/PixelLight"
fill "$data" "$cache"
before=$(contents "$data" "$cache")
XDG_DATA_HOME="$root/data here" XDG_CACHE_HOME="$root/cache here" uninstall --purge
gone "$root/data here/PixelLight" "$root/cache here/PixelLight"
kept "$root/data here/PixelLight" "$root/cache here/PixelLight"
check test "$(contents "$data" "$cache")" = "$before"

rm -rf -- "${data:?}" "${cache:?}"
mkdir -p "$data/logs" "$cache/kernels"
echo log > "$data/logs/a.log"
echo cache > "$cache/thumbnails.db"
uninstall --purge
check test ! -e "$data"
check test ! -e "$cache"
check test -d "$HOME/.local/share"
check test -d "$HOME/.cache"

fill "$data" "$cache"
rm -rf -- "${data:?}/logs" "${cache:?}/kernels" "${data:?}/settings.json"
ln -s "$root/photos" "$data/logs"
ln -s "$root/photos" "$cache/kernels"
ln -s "$root/photos/a.raw" "$data/settings.json"
uninstall --purge
check test "$(cat "$root/photos/a.raw")" = photo
kept "$data" "$cache"

fill "$data" "$cache"
ln -s "$root/photos" "$data/logs/inside"
uninstall --purge
gone "$data" "$cache"
check test "$(cat "$root/photos/a.raw")" = photo

fill "$root/moved data" "$root/moved cache"
rm -rf -- "${data:?}" "${cache:?}"
ln -s "$root/moved data" "$data"
ln -s "$root/moved cache" "$cache"
before=$(contents "$root/moved data" "$root/moved cache")
uninstall --purge
check test "$(contents "$root/moved data" "$root/moved cache")" = "$before"
check grep -qF "$data is a link" "$root/said"
echo "The installer and the uninstaller work"
