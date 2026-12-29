#!/usr/bin/env bash
set -euo pipefail
export MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*'

fail()
{
    echo "::error::$1" >&2
    exit 1
}

[ $# = 3 ] || fail "Usage: publish.sh windows|linux|android VERSION FOLDER, the folder relative to the repository"
system=$1
version=$2
folder=$3
repository=${PUBLIC_REPOSITORY:-}
pause=${PUBLISH_PAUSE:-20}
cd "$(dirname "$0")/../.."

if [ -z "${GH_TOKEN:-}" ]; then
    unset GH_TOKEN
    gh auth status --hostname github.com >/dev/null 2>&1 || fail "Log in with gh on this computer, or make the secret PUBLIC_RELEASE_TOKEN. See docs/release.md."
fi
[[ $repository =~ ^[A-Za-z0-9-]+/[A-Za-z0-9._-]+$ ]] || fail "PUBLIC_REPOSITORY has to look like owner/name, but is \"$repository\""
[ "${repository,,}" != "${GITHUB_REPOSITORY,,}" ] || fail "PUBLIC_REPOSITORY is the private repository itself"
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+(-beta\.[0-9]+)?$ ]] || fail "$version is neither a beta nor a final version"
case $system in
    windows) installer=Phausis-$version-setup.exe ;;
    linux) installer=Phausis-$version-linux-x64.sh ;;
    android) installer=Phausis-$version-android.apk ;;
    *) fail "The system has to be windows, linux or android" ;;
esac
kind=final
[[ $version == *-* ]] && kind=beta

[ -f "$folder/$installer" ] && [ -f "$folder/$installer.sha256" ] || fail "$installer or its SHA-256 file is missing in $folder"
read -r expected _ < "$folder/$installer.sha256" || true
[ "$expected" = "$(sha256sum < "$folder/$installer" | cut -c1-64)" ] || fail "The SHA-256 file does not fit $installer"

notes=release/notes/$version.md
[ -s "$notes" ] || notes=release/notes/default.md
[ -s "$notes" ] || fail "$notes is missing"

files()
{
    gh api "repos/$repository/releases/tags/v$version" --jq '.assets[].name'
}

isComplete()
{
    local names
    names=$(files 2>/dev/null) || return 1
    grep -qxF "$installer" <<< "$names" && grep -qxF "$installer.sha256" <<< "$names"
}

release()
{
    local options=(--repo "$repository" --title "Phausis $version" --notes-file "$notes")
    [ $kind = final ] || options+=(--prerelease)
    if files >/dev/null 2>&1; then
        gh release upload "v$version" "$folder/$installer" --repo "$repository" --clobber || return 1
        gh release upload "v$version" "$folder/$installer.sha256" --repo "$repository" --clobber || return 1
    else
        gh release create "v$version" "$folder/$installer" "$folder/$installer.sha256" "${options[@]}" || return 1
    fi
    isComplete
}

entry="{\"version\":\"$version\",\"page\":\"https://github.com/$repository/releases/tag/v$version\"}"
merge='
    def parts: capture("^(?<numbers>[0-9]+[.][0-9]+[.][0-9]+)(-beta[.](?<beta>[0-9]+))?$")
        | (.numbers | split(".") | map(tonumber)) + [(.beta // "0") | tonumber];
    .sha as $sha | (.content | gsub("\n"; "") | @base64d | fromjson)
    | if .format != 1 then error("latest.json has another format") else . end
    | '"$entry"' as $new | .'"$kind.$system"' as $old
    | if $old == $new or ($old != null and ($old.version | parts) > ($new.version | parts)) then "keep"
      else .'"$kind.$system"' = $new | $sha + " " + (tojson + "\n" | @base64) end'

announce()
{
    local answer content sha=()
    if answer=$(gh api "repos/$repository/contents/latest.json" --jq "$merge" 2>&1); then
        [ "$answer" != keep ] || { echo "latest.json already has $version or a newer one for $system"; return 0; }
        [[ $answer =~ ^([0-9a-f]{40,64})\ ([A-Za-z0-9+/=]+)$ ]] || { echo "latest.json cannot be read" >&2; return 1; }
        sha=(-f "sha=${BASH_REMATCH[1]}")
        content=${BASH_REMATCH[2]}
    elif [[ $answer == *"HTTP 404"* ]]; then
        content=$(printf '{"format":1,"%s":{"%s":%s}}\n' "$kind" "$system" "$entry" | base64 | tr -d '\r\n')
    else
        echo "$answer" >&2
        return 1
    fi
    local name="github-actions[bot]" address="41898282+github-actions[bot]@users.noreply.github.com"
    gh api -X PUT "repos/$repository/contents/latest.json" --silent -f "message=Phausis $version for $system" -f "content=$content" \
        -f "author[name]=$name" -f "author[email]=$address" -f "committer[name]=$name" -f "committer[email]=$address" "${sha[@]}"
}

repeat()
{
    local attempt
    for attempt in 1 2 3 4 5 6; do
        "$1" && return 0
        [ $attempt = 6 ] || sleep $((pause == 0 ? 0 : pause + RANDOM % 10))
    done
    return 1
}

repeat release || fail "Could not release $version for $system in $repository. latest.json was not changed."
repeat announce || fail "$version for $system is released in $repository, but latest.json could not be changed"
echo "Phausis $version for $system is in https://github.com/$repository/releases/tag/v$version"
