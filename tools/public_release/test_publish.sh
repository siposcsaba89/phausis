#!/usr/bin/env bash
# Tries publish.sh with a "gh" that keeps the repository in a folder. Nothing leaves the computer. Needs jq.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(mktemp -d)
trap 'rm -rf -- "${root:?}"' EXIT
export FAKE=$root/github
mkdir "$root/bin"
cat > "$root/bin/gh" <<'GH'
#!/usr/bin/env bash
set -euo pipefail
echo "$*" >> "$FAKE/calls"
all=("$@")
missing() { echo '{"message":"Not Found"}'; echo "gh: Not Found (HTTP 404)" >&2; exit 1; }
if [ "$1" = release ]; then
    folder=$FAKE/releases/$3
    [ -z "$(find "$FAKE" -maxdepth 1 -name 'refuse uploads')" ] || exit 1
    if [ "$2" = create ]; then
        if [ -f "$FAKE/other comes first" ]; then mv "$FAKE/other comes first" "$FAKE/came"; mkdir -p "$folder"; touch "$folder/other.exe"; fi
        [ ! -d "$folder" ] || exit 1
        mkdir -p "$folder"
        [[ " $* " != *" --prerelease "* ]] || touch "$FAKE/prerelease $3"
    fi
    for word in "${all[@]:3}"; do
        case $word in
            -*) break ;;
            *) cp "$word" "$folder/" ;;
        esac
    done
    exit
fi
[ "$1" = api ]
if [ "$2" = -X ]; then
    declare -A field=()
    for ((i = 4; i < $#; i++)); do
        if [ "${all[i]}" = -f ]; then field[${all[i+1]%%=*}]=${all[i+1]#*=}; fi
    done
    for who in author committer; do
        [ "${field[$who[name]]}" = "github-actions[bot]" ]
        [ "${field[$who[email]]}" = "41898282+github-actions[bot]@users.noreply.github.com" ]
    done
    exec 9> "$FAKE/lock"
    flock 9
    if [ -f "$FAKE/other.json" ]; then mv "$FAKE/other.json" "$FAKE/latest.json"; fi
    now=
    if [ -f "$FAKE/latest.json" ]; then now=$(sha1sum < "$FAKE/latest.json" | cut -c1-40); fi
    [ "${field[sha]:-}" = "$now" ] || { echo "gh: conflict (HTTP 409)" >&2; echo conflict >> "$FAKE/conflicts"; exit 1; }
    base64 -d <<< "${field[content]}" > "$FAKE/new.json"
    mv "$FAKE/new.json" "$FAKE/latest.json"
    exit
fi
[ "$3" = --jq ]
case $2 in
    */releases/tags/*)
        [ -d "$FAKE/releases/${2##*/}" ] || missing
        ls "$FAKE/releases/${2##*/}" | jq -R '{name: .}' | jq -s '{assets: .}' | jq -r "$4" ;;
    */contents/latest.json)
        [ ! -f "$FAKE/offline" ] || { echo "error connecting to api.github.com" >&2; exit 1; }
        [ -f "$FAKE/latest.json" ] || missing
        jq -n --arg content "$(base64 "$FAKE/latest.json")" --arg sha "$(sha1sum < "$FAKE/latest.json" | cut -c1-40)" '$ARGS.named' | jq -r "$4" ;;
    *) missing ;;
esac
GH
chmod +x "$root/bin/gh"
export PATH=$root/bin:$PATH GH_TOKEN=none GITHUB_REPOSITORY=owner/private PUBLIC_REPOSITORY=owner/public PUBLISH_PAUSE=0

check()
{
    "$@" || { echo "FAILED: $*" >&2; exit 1; }
}

start()
{
    echo "- $1"
    rm -rf -- "${FAKE:?}"
    mkdir -p "$FAKE"
}

publish()
{
    local folder=$root/$1-$2 name=Phausis-$2-linux-x64.sh
    [ "$1" != windows ] || name=Phausis-$2-setup.exe
    [ "$1" != android ] || name=Phausis-$2-android.apk
    mkdir -p "$folder"
    echo "$1 $2" > "$folder/$name"
    (cd "$folder" && sha256sum "$name" | sed 's/$/\r/' > "$name.sha256")
    echo secret > "$folder/Phausis-$2-debug-files.zip"
    bash "$here/publish.sh" "$1" "$2" "$folder" >> "$root/said" 2>&1
}

refused()
{
    if "$@"; then echo "FAILED: did not refuse $*" >&2; exit 1; fi
}

latest()
{
    check test "$(jq -c "$1" "$FAKE/latest.json")" = "$2"
}

for order in "windows linux" "linux windows"; do
    start "one after the other: $order"
    for system in $order; do publish "$system" 1.0.0-beta.2; done
    check test "$(ls "$FAKE/releases/v1.0.0-beta.2" | wc -l)" = 4
    check test "$(find "$FAKE" -name '*debug*' | wc -l)" = 0
    check test -f "$FAKE/prerelease v1.0.0-beta.2"
    page=https://github.com/owner/public/releases/tag/v1.0.0-beta.2
    check test "$(jq -cS . "$FAKE/latest.json")" = "{\"beta\":{\"linux\":{\"page\":\"$page\",\"version\":\"1.0.0-beta.2\"},\"windows\":{\"page\":\"$page\",\"version\":\"1.0.0-beta.2\"}},\"format\":1}"
    refused grep -qE -- '--target|--generate-notes' "$FAKE/calls"
done

start "the app comes to the other two"
for system in windows linux android; do publish $system 1.0.0-beta.2; done
check test -f "$FAKE/releases/v1.0.0-beta.2/Phausis-1.0.0-beta.2-android.apk"
check test "$(ls "$FAKE/releases/v1.0.0-beta.2" | wc -l)" = 6
latest '[.beta.windows.version, .beta.linux.version, .beta.android.version]' '["1.0.0-beta.2","1.0.0-beta.2","1.0.0-beta.2"]'

start "versions"
publish linux 1.0.0-beta.10
publish linux 1.0.0-beta.9
latest .beta.linux.version '"1.0.0-beta.10"'
publish linux 1.0.0
latest .final.linux.version '"1.0.0"'
latest .beta.linux.version '"1.0.0-beta.10"'
check test ! -e "$FAKE/prerelease v1.0.0"
publish linux 1.1.0-beta.1
latest .beta.linux.version '"1.1.0-beta.1"'
latest .final.linux.version '"1.0.0"'
latest .beta.windows null

start "both at once"
publish windows 1.0.0-beta.3 & first=$!
publish linux 1.0.0-beta.3 & second=$!
wait $first
wait $second
latest '[.beta.windows.version, .beta.linux.version]' '["1.0.0-beta.3","1.0.0-beta.3"]'
check test "$(ls "$FAKE/releases/v1.0.0-beta.3" | wc -l)" = 4

start "the other writes latest.json between reading and writing"
publish linux 1.0.0-beta.1
jq '.beta.windows = {"version": "1.0.0-beta.4", "page": "x"}' "$FAKE/latest.json" > "$FAKE/other.json"
publish linux 1.0.0-beta.4
check test -s "$FAKE/conflicts"
latest '[.beta.windows.version, .beta.linux.version]' '["1.0.0-beta.4","1.0.0-beta.4"]'

start "the other makes the release first"
touch "$FAKE/other comes first"
publish linux 1.0.0-beta.5
check test -f "$FAKE/came"
check test "$(ls "$FAKE/releases/v1.0.0-beta.5" | wc -l)" = 3
latest .beta.linux.version '"1.0.0-beta.5"'

start "failures leave latest.json alone"
publish linux 1.0.0-beta.1
before=$(cat "$FAKE/latest.json")
touch "$FAKE/refuse uploads"
refused publish linux 1.0.0-beta.2
rm "$FAKE/refuse uploads"
touch "$FAKE/offline"
refused publish linux 1.0.0-beta.2
rm "$FAKE/offline"
check test "$(cat "$FAKE/latest.json")" = "$before"
for text in '{"format":2}' '{"format":1,"beta":{"linux":{"version":"strange"}}}' 'damaged'; do
    echo "$text" > "$FAKE/latest.json"
    refused publish linux 1.0.0-beta.2
    check test "$(cat "$FAKE/latest.json")" = "$text"
done

start "wrong calls"
refused publish linux 1.0.0-alpha.3
refused publish mac 1.0.0-beta.1
GITHUB_REPOSITORY=Owner/Public refused publish linux 1.0.0-beta.1
GH_TOKEN='' refused publish linux 1.0.0-beta.1
check test "$(cat "$FAKE/calls")" = "auth status --hostname github.com"
rm "$FAKE/calls"
echo "$(printf '0%.0s' {1..64})  x" > "$root/linux-1.0.0-beta.1/Phausis-1.0.0-beta.1-linux-x64.sh.sha256"
refused bash "$here/publish.sh" linux 1.0.0-beta.1 "$root/linux-1.0.0-beta.1" 2>/dev/null
check test ! -e "$FAKE/calls"
echo "Publishing works"
