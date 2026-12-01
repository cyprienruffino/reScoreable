#!/usr/bin/env bash
# Checks the converter's output with MuseScore itself:
#  1. each test score, converted to .mscz, opens in MuseScore without
#     complaints and renders (out/<name>-1.png, to look at);
#  2. MuseScore re-saves it (out/<name>.resaved.mscz), which converts back
#     to MEI (out/<name>.resaved.mei) - a file written by MuseScore.
#
#   tests/mscz/validate-musescore.sh <build dir> [mscore]
#
# MuseScore 4 needs QT_QPA_PLATFORM=offscreen to run headless. Its console
# says nothing about problems; they are in its log files, which are checked
# too (MSCORE_LOGS, default ~/.local/share/MuseScore/MuseScore4/logs).
set -u
build=${1:?usage: $0 <build dir> [mscore]}
mscore=${2:-mscore}
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$build/validate
mkdir -p "$out"
export QT_QPA_PLATFORM=offscreen
logs=${MSCORE_LOGS:-${XDG_DATA_HOME:-$HOME/.local/share}/MuseScore/MuseScore4/logs}

# Problems MuseScore logged while reading the newest file
logged() {
    local f
    f=$(ls -t "$logs"/*.log 2> /dev/null | head -1)
    [ -n "$f" ] && grep -E "ASSERT|UNREACHABLE|broken connectors|not found type|corrupt|Incomplete|MSCX error" "$f" | cut -d'|' -f4- | head -5
}

"$build/mscz-tests" "$root" "$out" > "$out/tests.log" || { echo "mscz-tests failed, see $out/tests.log"; exit 1; }

status=0
for mscz in "$out"/*.mscz; do
    case $mscz in *.resaved.mscz) continue ;; esac
    name=$(basename "$mscz" .mscz)
    log=$out/$name.log
    "$mscore" -o "$out/$name.png" "$mscz" > "$log" 2>&1
    rc=$?
    logged >> "$log"
    "$mscore" -o "$out/$name.resaved.mscz" "$mscz" >> "$log" 2>&1 || rc=$?
    problems=$(grep -iE "ASSERT|UNREACHABLE|broken connectors|not found type|MSCX error|corrupt|incomplete|newer|version.*(not|un)supported|failed|error" "$log" | grep -viE "qt\.|qml|font|sound|audio|plugin|network|update" | head -5)
    if [ $rc -ne 0 ] || [ -n "$problems" ] || [ ! -e "$out/$name-1.png" ]; then
        echo "FAIL $name (exit $rc)"
        echo "$problems"
        status=1
        continue
    fi
    if ! "$build/mscz-convert" "$out/$name.resaved.mscz" "$out/$name.resaved.mei" 2> "$out/$name.resaved.warnings"; then
        echo "FAIL $name: MuseScore's re-saved file doesn't convert back"
        status=1
        continue
    fi
    # MuseScore's file holds the same music as ours
    if ! diff=$("$build/mscz-tests" --compare "$out/$name.roundtrip.mei" "$out/$name.resaved.mei"); then
        echo "FAIL $name: MuseScore's re-saved file differs"
        echo "$diff"
        status=1
        continue
    fi
    echo "ok   $name"
done
exit $status
