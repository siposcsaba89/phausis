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

fill()
{
    local folder=$root/$1 name
    mkdir -p "$folder"
    for name in "Phausis-$1-"{setup.exe,arm64-setup.exe,linux-x64.sh,android.apk}; do
        echo "$name" > "$folder/$name"
        (cd "$folder" && sha256sum "$name" | sed 's/$/\r/' > "$name.sha256")
    done
    echo secret > "$folder/Phausis-$1-debug-files.zip"
    echo secret > "$folder/libphausis-$1.debug"
}

publish()
{
    fill "$1"
    bash "$here/publish.sh" "$1" "$root/$1" >> "$root/said" 2>&1
}

refused()
{
    if "$@"; then echo "FAILED: did not refuse $*" >&2; exit 1; fi
}

latest()
{
    check test "$(jq -c "$1" "$FAKE/latest.json")" = "$2"
}

start "all systems at once"
publish 1.0.0-beta.2
check test "$(ls "$FAKE/releases/v1.0.0-beta.2" | wc -l)" = 8
check test "$(find "$FAKE" -name '*debug*' | wc -l)" = 0
check test -f "$FAKE/prerelease v1.0.0-beta.2"
entry='{"page":"https://github.com/owner/public/releases/tag/v1.0.0-beta.2","version":"1.0.0-beta.2"}'
check test "$(jq -cS . "$FAKE/latest.json")" = "{\"beta\":{\"android\":$entry,\"linux\":$entry,\"windows\":$entry},\"format\":1}"
refused grep -qE -- '--target|--generate-notes' "$FAKE/calls"
cp "$FAKE/latest.json" "$root/before.json"
publish 1.0.0-beta.2
check cmp "$FAKE/latest.json" "$root/before.json"

start "versions"
publish 1.0.0-beta.10
publish 1.0.0-beta.9
latest '[.beta[].version] | unique' '["1.0.0-beta.10"]'
publish 1.0.0
latest '[.final[].version] | unique' '["1.0.0"]'
latest '[.beta[].version] | unique' '["1.0.0-beta.10"]'
check test ! -e "$FAKE/prerelease v1.0.0"
publish 1.1.0-beta.1
latest '[.beta[].version] | unique' '["1.1.0-beta.1"]'
latest '[.final[].version] | unique' '["1.0.0"]'

start "one system already has a newer version"
publish 1.0.0-beta.1
jq '.beta.linux.version = "1.0.0-beta.5"' "$FAKE/latest.json" > "$FAKE/new.json" && mv "$FAKE/new.json" "$FAKE/latest.json"
publish 1.0.0-beta.4
latest '[.beta.windows.version, .beta.linux.version, .beta.android.version]' '["1.0.0-beta.4","1.0.0-beta.5","1.0.0-beta.4"]'

start "somebody else writes latest.json between reading and writing"
publish 1.0.0-beta.1
jq '.note = "x"' "$FAKE/latest.json" > "$FAKE/other.json"
publish 1.0.0-beta.4
check test -s "$FAKE/conflicts"
latest '[.note, .beta.windows.version]' '["x","1.0.0-beta.4"]'

start "the release is there but not complete"
mkdir -p "$FAKE/releases/v1.0.0-beta.5"
publish 1.0.0-beta.5
check test "$(ls "$FAKE/releases/v1.0.0-beta.5" | wc -l)" = 8

start "failures leave latest.json alone"
publish 1.0.0-beta.1
before=$(cat "$FAKE/latest.json")
touch "$FAKE/refuse uploads"
refused publish 1.0.0-beta.2
rm "$FAKE/refuse uploads"
touch "$FAKE/offline"
refused publish 1.0.0-beta.2
rm "$FAKE/offline"
check test "$(cat "$FAKE/latest.json")" = "$before"
for text in '{"format":2}' '{"format":1,"beta":{"linux":{"version":"strange"}}}' 'damaged'; do
    echo "$text" > "$FAKE/latest.json"
    refused publish 1.0.0-beta.2
    check test "$(cat "$FAKE/latest.json")" = "$text"
done

start "wrong calls"
refused publish 1.0.0-alpha.3
GITHUB_REPOSITORY=Owner/Public refused publish 1.0.0-beta.1
GH_TOKEN='' refused publish 1.0.0-beta.1
check test "$(cat "$FAKE/calls")" = "auth status --hostname github.com"
rm "$FAKE/calls"
fill 1.0.0-beta.1
rm "$root/1.0.0-beta.1/Phausis-1.0.0-beta.1-arm64-setup.exe"
refused bash "$here/publish.sh" 1.0.0-beta.1 "$root/1.0.0-beta.1" 2>/dev/null
fill 1.0.0-beta.1
echo "$(printf '0%.0s' {1..64})  x" > "$root/1.0.0-beta.1/Phausis-1.0.0-beta.1-linux-x64.sh.sha256"
refused bash "$here/publish.sh" 1.0.0-beta.1 "$root/1.0.0-beta.1" 2>/dev/null
check test ! -e "$FAKE/calls"
echo "Publishing works"
