#!/bin/sh
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR GPL-2.0-or-later
# sections.sh > sections.inc: the suite's section names as C string literals, for the progress count (harness/data.h).
# The Makefile runs it before every build. A name is found where it is the literal first argument of section_begin()
# or of a test file's own wrapper around it (NAME_begin, NAME_open, NAME_run), comments left out. Each test folder's
# names go under the build option that leaves its area out, as main.c includes them: tests/system under
# PROBE_NO_SYSTEM, tests/sound under PROBE_NO_SOUND, the rest under PROBE_NO_GRAPHICS. A name found in no such call
# still counts when its section starts.
# POSIX sh, sed, grep -oE and awk only, so BSD and GNU tools give the same list.
cd "$(dirname "$0")/.." || exit 1
LC_ALL=C
export LC_ALL
names() {
    sed 's://.*$::' "$@" | grep -oE '(section_begin|[A-Za-z0-9]+_(begin|open|run))\("[A-Za-z][A-Za-z0-9_]*"' |
        sed -E 's/.*\("([^"]*)"/"\1",/' | awk '!seen[$0]++'
}
echo "// Made by tools/sections.sh from the sources; not edited by hand."
for folder in tests/*/; do
    case $folder in
        tests/system/) option=PROBE_NO_SYSTEM ;;
        tests/sound/) option=PROBE_NO_SOUND ;;
        *) option=PROBE_NO_GRAPHICS ;;
    esac
    echo "#ifndef $option"
    names "$folder"*.h
    echo "#endif"
done
