#!/usr/bin/env bash
# Writes the public page of this commit into the public repository: publish_page.sh VERSION
set -euo pipefail

fail()
{
    echo "::error::$1" >&2
    exit 1
}

[ $# = 1 ] || fail "Usage: publish_page.sh VERSION"
version=$1
repository=${PUBLIC_REPOSITORY:-}
cd "$(dirname "$0")/../.."
[ -n "${GH_TOKEN:-}" ] || unset GH_TOKEN
[[ $repository =~ ^[A-Za-z0-9-]+/[A-Za-z0-9._-]+$ ]] || fail "PUBLIC_REPOSITORY has to look like owner/name, but is \"$repository\""
[ "${repository,,}" != "${GITHUB_REPOSITORY,,}" ] || fail "PUBLIC_REPOSITORY is the private repository itself"

work=$(mktemp -d)
trap 'rm -rf -- "${work:?}"' EXIT
address=${PUBLIC_ADDRESS:-https://github.com/$repository.git}
export GIT_TERMINAL_PROMPT=0 GIT_CONFIG_COUNT=3
export GIT_CONFIG_KEY_0=credential.helper GIT_CONFIG_VALUE_0=
export GIT_CONFIG_KEY_1=credential.helper GIT_CONFIG_VALUE_1='!gh auth git-credential'
export GIT_CONFIG_KEY_2=core.autocrlf GIT_CONFIG_VALUE_2=input
# The address of whoever commits is public, so it is not the one of this computer.
export GIT_AUTHOR_NAME="github-actions[bot]" GIT_AUTHOR_EMAIL="41898282+github-actions[bot]@users.noreply.github.com"
export GIT_COMMITTER_NAME=$GIT_AUTHOR_NAME GIT_COMMITTER_EMAIL=$GIT_AUTHOR_EMAIL

for attempt in 1 2 3; do
    rm -rf -- "${work:?}/page"
    git clone -q --depth 1 --branch main "$address" "$work/page" || fail "Could not get $repository"
    python tools/public_page/make.py "$work/page"
    git -C "$work/page" add -A
    if git -C "$work/page" diff --cached --quiet; then
        echo "The page did not change"
        exit 0
    fi
    git -C "$work/page" commit -q -m "The page of Phausis $version"
    if git -C "$work/page" push -q origin HEAD:main; then
        echo "The page of $version is in $repository"
        exit 0
    fi
done
fail "Could not write the page into $repository"
