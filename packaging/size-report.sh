#!/bin/sh
# Compares the size of this build's Linux program folder, and of a small exported game, with the last release's.
#
#     packaging/size-report.sh <this .tar.gz> <release .tar.gz> [markdown file]
#
# Unpacks both, exports a one-file project with each editor (so what an exported game weighs is measured, not
# guessed), and writes a markdown table (to the file, default stdout). A row that grew by more than 10% and more
# than 100 KB gets a ::warning:: line, which GitHub shows on the run. Exit status is 0: a jump is a reason to look,
# not to stop a build.
set -eu
NEW=$1; OLD=$2; OUT=${3:-/dev/stdout}
W=$(mktemp -d)
for w in new old; do
    mkdir -p "$W/$w"
    tar -C "$W/$w" -xzf "$([ $w = new ] && echo "$NEW" || echo "$OLD")"
    mv "$W/$w"/*/ "$W/$w/dir"
    mkdir -p "$W/$w/smoke"
    echo '{"format": 1, "name": "Smoke", "game_module": "builtin", "game_program": "builtin"}' > "$W/$w/smoke/project.json"
    (cd "$W/$w/smoke" && "$W/$w/dir/ebeditor" --export . >/dev/null 2>&1) || echo "::warning::export with the $w editor failed"
done
bytes() { if [ -d "$1" ]; then du -sb "$1" | cut -f1; elif [ -e "$1" ]; then wc -c < "$1"; else echo 0; fi; }
gz()    { if [ -e "$1" ]; then gzip -9 -c "$1" | wc -c; else echo 0; fi; }
rows=""
row() {   # row <name> <new bytes> <old bytes>
    rows="$rows$1|$2|$3
"
}
row "Download (.tar.gz)"            "$(bytes "$NEW")" "$(bytes "$OLD")"
row "Exported game, program"        "$(bytes "$W/new/smoke/export/Smoke")" "$(bytes "$W/old/smoke/export/Smoke")"
row "Exported game, program (gzip)" "$(gz "$W/new/smoke/export/Smoke")" "$(gz "$W/old/smoke/export/Smoke")"
row "Engine library (gzip)"         "$(gz "$W/new/dir/libebengine.so")" "$(gz "$W/old/dir/libebengine.so")"
row "Editor program (gzip)"         "$(gz "$W/new/dir/ebeditor")" "$(gz "$W/old/dir/ebeditor")"
row "Script runtimes (gzip)"        "$(tar -C "$W/new/dir" -cz runtimes | wc -c)" "$(tar -C "$W/old/dir" -cz runtimes | wc -c)"
row "Engine source for C games (gzip)" "$(tar -C "$W/new/dir" -cz source | wc -c)" "$(tar -C "$W/old/dir" -cz source | wc -c)"
row "Installed folder"              "$(bytes "$W/new/dir")" "$(bytes "$W/old/dir")"
{
    echo "### Size against the last release"
    echo
    echo "| What | This build | Last release | Change |"
    echo "|---|---:|---:|---:|"
    printf '%s' "$rows" | awk -F'|' 'NF==3 {
        d=$2-$3; p=($3>0)?100*d/$3:0
        printf "| %s | %.2f MB | %.2f MB | %+.2f MB (%+.1f%%) |\n", $1, $2/1048576, $3/1048576, d/1048576, p
        if (p>10 && d>102400) printf "::warning title=Size jump::%s grew by %.0f KB (%.1f%%) since the last release\n", $1, d/1024, p > "/dev/stderr"
    }'
} > "$OUT"
rm -rf "$W"
