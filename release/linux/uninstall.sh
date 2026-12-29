#!/bin/sh
set -eu

usage()
{
    echo "Usage: sh $0 [--purge]"
    echo "Removes Phausis. With --purge also your settings, logs and caches, but never edits, presets and looks."
    exit "$1"
}

purge=
for argument in "$@"; do
    case $argument in
        --purge) purge=yes ;;
        --help) usage 0 ;;
        *) usage 1 ;;
    esac
done

userFolder()
{
    case $1 in
        /*) printf '%s\n' "$1/Phausis" ;;
        *) printf '%s\n' "${HOME:-}/$2/Phausis" ;;
    esac
}

case ${HOME:-} in
    /*) ;;
    *) [ -z "$purge" ] || { echo "HOME is not set, nothing is removed" >&2; exit 1; } ;;
esac
data=$(userFolder "${XDG_DATA_HOME:-}" .local/share)
cache=$(userFolder "${XDG_CACHE_HOME:-}" .cache)

folder=$(dirname -- "$(realpath -- "$0")")
list=$folder/installed-files.txt
links=$folder/installed-links.txt
[ -f "$list" ] || { echo "$list is missing, nothing is removed" >&2; exit 1; }

for running in /proc/[0-9]*/exe; do
    program=$(readlink "$running" 2>/dev/null || true)
    case $program in
        "$folder"/phausis*) ;;
        */phausis | */phausis-cli | */phausis-mcp) [ -n "$purge" ] || continue ;;
        *) continue ;;
    esac
    echo "Close Phausis, and AI programs that use it, then try again" >&2
    exit 1
done

inside()
{
    case $(realpath -m -- "$folder/$1")/ in
        "$folder"/*) return 0 ;;
    esac
    return 1
}

if [ -f "$links" ]; then
    programs=$(sed -n 1p "$links")
    share=$(sed -n 2p "$links")
    for program in phausis phausis-cli phausis-mcp; do
        if [ "$(readlink -- "$programs/$program" || true)" = "$folder/$program" ]; then
            rm -f -- "$programs/$program"
        fi
    done
    entry=$share/applications/Phausis.desktop
    if [ -f "$entry" ] && grep -qxF "Exec=\"$folder/phausis\"" "$entry"; then
        rm -f -- "$entry" "$share/icons/hicolor/scalable/apps/phausis.svg"
        for size in 32 48 128 256; do
            rm -f -- "$share/icons/hicolor/${size}x$size/apps/phausis.png"
        done
    fi
    rm -f -- "$links"
fi

while IFS= read -r file; do
    case /$file/ in
        //* | */../*) continue ;;
    esac
    if inside "$(dirname -- "$file")"; then
        rm -f -- "$folder/$file"
    fi
done < "$list"
while IFS= read -r file; do
    parent=$(dirname -- "$file")
    while [ "$parent" != . ] && inside "$parent"; do
        rmdir -- "$folder/$parent" 2>/dev/null || break
        parent=$(dirname -- "$parent")
    done
done < "$list"
rm -f -- "$list"

rmdir -- "$folder" 2>/dev/null || echo "$folder is kept, because it has other files"
echo "Phausis is removed."

purgeFolder()
{
    place=$1
    shift
    [ -d "$place" ] || return 0
    if [ -L "$place" ]; then
        echo "$place is a link, so nothing in it is removed"
        return 0
    fi
    for name in "$@"; do
        case $name in
            */) rm -rf -- "$place/${name%/}" || true ;;
            *) rm -f -- "$place/$name" || true ;;
        esac
    done
    rmdir -- "$place" 2>/dev/null || true
}

showKept()
{
    [ -d "$1" ] || return 0
    echo "Kept in $1:"
    ls -A -- "$1/" | sed 's/^/  /'
}

if [ -n "$purge" ]; then
    purgeFolder "$data" settings.json settings.json.tmp settings.json.phausis-old settings.lock phausis.lock \
        exports.json exports.json.tmp exports.json.phausis-old logs/
    purgeFolder "$cache" thumbnails.db thumbnails.db-wal thumbnails.db-shm thumbnails.db-journal \
        catalogue.db catalogue.db-wal catalogue.db-shm catalogue.db-journal kernels/
    echo "The settings, logs and caches in $data and $cache are removed."
    showKept "$data"
    [ "$cache" = "$data" ] || showKept "$cache"
    echo "Edits beside your photos (.phausis.json) are kept too."
elif [ "$(id -u)" = 0 ]; then
    echo "The edits and settings of every user are kept, in .local/share/Phausis of their home folders."
else
    echo "Your edits, presets, looks and settings are kept in $data, the caches in $cache."
fi
