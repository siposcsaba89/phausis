#!/bin/sh
set -eu

folder=$(dirname -- "$(realpath -- "$0")")
list=$folder/installed-files.txt
links=$folder/installed-links.txt
[ -f "$list" ] || { echo "$list is missing, nothing is removed" >&2; exit 1; }

for running in /proc/[0-9]*/exe; do
    case $(readlink "$running" 2>/dev/null || true) in
        "$folder"/pixellight*) echo "Close PixelLight, and AI programs that use it, then try again" >&2; exit 1 ;;
    esac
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
    for program in pixellight pixellight-cli pixellight-mcp; do
        if [ "$(readlink -- "$programs/$program" || true)" = "$folder/$program" ]; then
            rm -f -- "$programs/$program"
        fi
    done
    entry=$share/applications/PixelLight.desktop
    if [ -f "$entry" ] && grep -qxF "Exec=\"$folder/pixellight\"" "$entry"; then
        rm -f -- "$entry" "$share/icons/hicolor/scalable/apps/pixellight.svg"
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
echo "PixelLight is removed. Your edits and settings are kept."
