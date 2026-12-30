#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
exe=$(realpath "$1")
root=$(mktemp -d)
trap 'rm -rf -- "$root"' EXIT
export HOME="$root" XDG_CONFIG_HOME="$root/config" XDG_STATE_HOME="$root/state" XDG_DATA_HOME="$root/data"
unset DISPLAY
cd "$root"
act() { PATH=/no/such/bin "$exe" --file "$@" >/dev/null; }
reject() { if "$@" >out 2>err; then echo "Unexpected success $*" >&2; exit 1; else status=$?; [[ $status == 1 ]]; fi; }
check() { printf 'Passed %s\n' "$1"; }
# The first operation creates the journal beside the requested folder.
# No shell helper is available to the application.
PATH=/no/such/bin "$exe" --file folder first > /dev/null
test -d first
PATH=/no/such/bin "$exe" --file new-file first/a > /dev/null
test -f first/a
reject act folder first
test -f first/a
check first-use
mkdir source output extra
act folder source/sub
act new-file source/sub/empty
act sparse source/sparse 16384
test "$(stat -c %s source/sparse)" = 16384
reject act sparse source/huge 1099511627777
reject act new-file source/sparse
test "$(stat -c %s source/sparse)" = 16384
check creation
printf 'preserve\n' >source/sub/before
act rename source/sub/before source/sub/after
act hard-link source/sub/after source/sub/hard
act symlink source/sub/after source/sub/symbolic
test source/sub/hard -ef source/sub/after
test "$(readlink source/sub/symbolic)" = after
act permissions source/sub/after 000
act permissions source/sub/after 640
test "$(stat -c %a source/sub/after)" = 640
reject act permissions source/sub/symbolic 777
reject act permissions source/sub/after 4755
check identity
touch source/thing2 source/thing10 source/.private
"$exe" --list source >visible
! grep -Fq /.private visible
"$exe" --list source --all | grep -F /.private
test "$(grep -n thing2 visible|cut -d: -f1)" -lt "$(grep -n thing10 visible|cut -d: -f1)"
ln -s .. source/sub/cycle
"$exe" --find source '=AFTER' |grep -Fqx "$root/source/sub/after"
"$exe" --find source 'thing?' |grep -Fqx "$root/source/thing2"
"$exe" --find source/sub 'text:preserve' |grep -Fqx "$root/source/sub/after"
# The sparse file contains NUL bytes. Content search must flag an incomplete result.
reject "$exe" --find source 'text:preserve'
grep -Fqx "$root/source/sub/after" out
grep -Fq 'Incomplete' err
check navigation
mkdir -p "$XDG_CONFIG_HOME/infiltrator" dates
touch -d '@-1' dates/old
touch -d '@1704067200' dates/new
pref="$XDG_CONFIG_HOME/infiltrator/presentation.conf"
printf 'version=3\nclock-mode=standard-12\ncalendar=gregorian\nshow-seconds=true\nlocation-configured=false\nlatitude=0\nlongitude=0\n' >"$pref"
TZ=UTC "$exe" --snapshot dates > date-view
grep -F '1969-12-31 11:59:59 PMZ' date-view
if [[ -f /usr/share/zoneinfo/Australia/Melbourne ]]; then
    TZ=Australia/Melbourne "$exe" --snapshot dates > date-view
    zone_mode=$(stat -Lc %a /usr/share/zoneinfo/Australia/Melbourne)
    if (( (8#$zone_mode & 0022) != 0 )); then
        grep -F '2024-01-01 12:00:00 AMZ' date-view
        check untrusted-zone-utc-fallback
    else
        grep -F '2024-01-01 11:00:00 AM' date-view
        check melbourne-zone
    fi
fi
printf 'version=3\nclock-mode=standard-12\n' >"$pref"
TZ=UTC "$exe" --snapshot dates > date-view
grep -F '1969-12-31 23:59Z' date-view
rm "$pref"
check presentation
mkdir escaped
touch $'escaped/one\nname' 'escaped/one\x0aname' $'escaped/fake\u202egnp.exe' $'escaped/bad\xff'
"$exe" --list escaped > quoted
test "$(wc -l <quoted)" -eq 4
grep -Fq 'one\x0aname' quoted
grep -Fq 'one\\x0aname' quoted
grep -Fq 'fake\u202egnp.exe' quoted
grep -Fq 'bad\xff' quoted
check escapes
privacy="$XDG_CONFIG_HOME/infiltrator/files"
mkdir -m 700 -p "$privacy"
printf '[Privacy]\nversion=1\ncount=1\nuri-0=file://%s/source/sub\n' "$root" >"$privacy/search-private.ini"
"$exe" --find source '=after' >private
test ! -s private
reject "$exe" --find source/sub '=after'
ln -s "$root" alias
reject "$exe" --find alias/source '=after'
test ! -s out
printf '[Privacy]\nversion=1\ncount=1\n' >"$privacy/search-private.ini"
reject "$exe" --find source '*'
test ! -s out
grep -Fq 'private exclusions' err
"$exe" --list source >visible
grep -q /sub visible
rm "$privacy/search-private.ini"
check privacy
mkdir pairs
printf 1234 >pairs/one
printf 1234 >pairs/two
printf 4321 >pairs/three
printf single >pairs/only
ln pairs/only pairs/alias
"$exe" --compare pairs/one pairs/two |grep -qx Identical
if "$exe" --compare pairs/one pairs/three >result; then exit 1; else test "$?" = 2; fi
grep -qx Different result
"$exe" --find pairs 'dup:' >result
test "$(wc -l <result)" = 2
grep -Fqx "$root/pairs/one" result
grep -Fqx "$root/pairs/two" result
"$exe" --find pairs "uid:$(id -u)" >result
test "$(wc -l <result)" = 5
"$exe" --find pairs "before:1" >result
test ! -s result
check comparisons
printf abc > checkme
known=ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
"$exe" --verify checkme "$known" |grep -Fxq "$known"
reject "$exe" --verify checkme "${known%?}0"
for n in 0 55 56 63 64 65535 65536 65537; do
    head -c "$n" /dev/zero >checkme
    test "$("$exe" --sha256 checkme)" = "$(sha256sum checkme|cut -d' ' -f1)"
done
"$exe" --tree-size pairs >sizes
grep -Eq 'File bytes +18$' sizes
check inspection
"$exe" --tag 'Report,local' pairs/one pairs/two
"$exe" --find pairs tag:report >tagged
test "$(wc -l <tagged)" = 2
"$exe" --find pairs case:tag:report >cases
test ! -s cases
"$exe" --tags-export >labels.tsv
grep -q '"Report"' labels.tsv
"$exe" --save-search documents pairs tag:Report
"$exe" --search documents >saved
cmp saved tagged
"$exe" --tag '' pairs/one
"$exe" --search documents >saved
test "$(wc -l <saved)" = 1
"$exe" --tags-import labels.tsv
"$exe" --search documents >saved
cmp saved tagged
printf 'bad' >invalid.tsv
reject "$exe" --tags-import invalid.tsv
"$exe" --tags-export >exported
cmp exported labels.tsv
"$exe" --drop-search documents
reject "$exe" --search documents
check labels
act copy source output
cmp source/sub/after output/source/sub/after
test "$(readlink output/source/sub/cycle)" = ..
test "$(stat -c %a output/source/sub/after)" = 640
test "$(stat -c %y output/source/sub/after)" = "$(stat -c %y source/sub/after)"
reject act copy source source/sub
reject act copy source output
act copy --keep source output
test -d 'output/source (copy)'
act copy --skip source output
act move 'output/source (copy)' extra
test -f 'extra/source (copy)/sub/after'
test output/source/sub/after -ef output/source/sub/hard
test ! output/source/sub/after -ef source/sub/after
act sparse extra/large 134217728
printf bytes | dd of=extra/large bs=1 seek=99500000 conv=notrunc status=none
act copy extra/large output
test "$(stat -c %b output/large)" -lt 512
test "$(stat -c %s output/large)" = 134217728
test "$(dd if=output/large bs=1 skip=99500000 count=5 status=none)" = bytes
check trees
echo OLD > output/thing10
echo NEW > source/thing10
reject act copy source/thing2 source/thing10 output
test ! -e output/thing2
grep -q OLD output/thing10
act copy --replace source/thing2 source/thing10 output
grep -q NEW output/thing10
reject act move --replace source/thing2 source
test -e source/thing2
mkdir a b
touch a/same b/same
reject act copy a/same b/same output
test ! -e output/same
check collisions
mkdir -p merge/from/album/one merge/to/album/one
printf old > merge/to/album/one/existing
printf new > merge/from/album/one/add
printf more > merge/from/album/readme
before=$(stat -c %i merge/to/album)
act copy --merge merge/from/album merge/to
test "$before" = "$(stat -c %i merge/to/album)"
cmp merge/from/album/one/add merge/to/album/one/add
test "$(cat merge/to/album/one/existing)" = old
printf late > merge/from/album/extra
reject act copy --merge merge/from/album merge/to
test ! -e merge/to/album/extra
reject act copy --merge merge/from/album merge/from
mkdir -p merge/linked/album
ln -s "$PWD/merge/to/album/one" merge/linked/album/one
reject act copy --merge merge/from/album merge/linked
test ! -e merge/linked/album/readme
check merge
mkdir basic
chmod 754 merge/from/album/readme
act copy --contents merge/from/album basic
cmp merge/from/album/readme basic/album/readme
test "$(stat -c %a basic/album/readme)" = 600
reject act copy --contents merge/linked/album/one basic
test ! -e basic/one
check contents
act trash output/thing10
test ! -e output/thing10
act restore data/Trash/files/*
grep -q NEW output/thing10
reject act delete output/thing10
act delete --permanent output/thing10
test ! -e output/thing10
mkdir output/guard
reject act delete --permanent output/guard/.
reject act delete --permanent "file://$root/output/guard/%2e"
reject act delete --permanent "file://$root/output%2Fguard"
test -d output/guard
printf original >"output/a b#%.txt"
act trash "output/a b#%.txt"
grep -F 'a%20b%23%25.txt' data/Trash/info/*.trashinfo >/dev/null
grep -Eq '^DeletionDate=[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}$' data/Trash/info/*.trashinfo
act restore data/Trash/files/*
grep -qx original "output/a b#%.txt"
printf from-template >spare-template
act template spare-template output/from-template
cmp spare-template output/from-template
reject act template spare-template output/from-template
mkdir renames
printf first >renames/one.txt
printf second >renames/two.txt
"$exe" --file batch-rename --preview 'Example-{nnn}-{upper}{ext}' renames/{one,two}.txt >preview
grep -q 'Example-002-TWO.txt' preview
test -f renames/two.txt
reject act batch-rename 'same.txt' renames/{one,two}.txt
test -f renames/one.txt
act batch-rename 'Example-{nnn}-{upper}{ext}' renames/{one,two}.txt
grep -qx second renames/Example-002-TWO.txt
check naming
act trash output/from-template
printf occupant >output/from-template
reject act restore data/Trash/files/*
act restore --keep data/Trash/files/*
grep -qx occupant output/from-template
grep -qx from-template 'output/from-template (copy)'
act trash output/from-template
reject act empty-trash
act empty-trash --permanent
test -z "$(find data/Trash -type f -print -quit)"
check trash
reject act zip source .
test ! -e source.zip
mkdir -p plain/a/b
echo 'round trip' >plain/a/text
act zip plain .
act extract plain.zip output
test -d output/plain/a/b
cmp plain/a/text output/plain/a/text
reject act extract plain.zip output
test -z "$(find . -name '.files-*' -print -quit)"
check archives
"$exe" --pending
log=state/files/operations.log
test "$(grep -c $'\tSTART\t' "$log")" = "$(grep -c $'\tEND\t' "$log")"
printf '100\tprior\tSTART\tcopy\t/old\t/new\npartial' >>"$log"
if "$exe" --pending >pending; then exit 1; else test "$?" = 2; fi
grep -q prior pending
act new-file survived
! grep -q partial "$log"
printf 'not a framed record\n' >>"$log"
reject act new-file forbidden
test ! -e forbidden
mv "$log" "$log.saved"
ln -s "$log.saved" "$log"
reject act new-file forbidden
test ! -e forbidden
check journal
