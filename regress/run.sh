#!/bin/sh
#
# Copyright (c) 2026 Joe Abley
#
# Permission to use, copy, modify, and distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
#
#
# run.sh: the tui regress suite.
#
# usage: sh regress/run.sh ./tui regress/tui-tiny
#
# POSIX sh only. Run it under dash and bash --posix as well as OpenBSD's
# sh. Exits 0 if every test passes.

set -u

tui=$1
tiny=$2
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/tui-regress.XXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT INT TERM

pass=0
fail=0

ok() {
	pass=$((pass + 1))
}

notok() {
	fail=$((fail + 1))
	echo "FAIL: $*"
}

# check name expected actual
check() {
	if [ "$2" = "$3" ]; then
		ok
	else
		notok "$1"
		echo "  expected: $2"
		echo "  actual:   $3"
	fi
}

# differ name a b
differ() {
	if [ "$2" != "$3" ]; then
		ok
	else
		notok "$1: both are $2"
	fi
}

cp "$here/key" "$tmp/key"
chmod 600 "$tmp/key"
k=$tmp/key

run() {
	in=$1
	shift
	printf '%s\n' "$in" | "$tui" -k "$k" "$@" 2>"$tmp/err"
}

# --- the shape of a pseudonym ---

out=$(run 'bob@example-corp.nl')
case $out in
*[!a-z.@-]*)
	notok "pseudonym has odd characters: $out" ;;
[a-z]*.[a-z]*@[a-z]*-[a-z]*-[a-z]*.example.com)
	ok ;;
*)
	notok "pseudonym has the wrong shape: $out" ;;
esac

# --- consistency ---

a=$(run 'bob@example-corp.nl')
b=$(run 'bob@example-corp.nl')
check "same address, same pseudonym across runs" "$a" "$b"

b=$(run 'BOB@Example-Corp.NL')
check "case is ignored" "$a" "$b"

out=$(run 'bob@example-corp.nl and bob@example-corp.nl')
check "same address twice in one line" "$a and $a" "$out"

b=$(run 'BOB@example-corp.nl' -c)
differ "-c makes local parts case-sensitive" "$a" "$b"

b=$(run 'alice@example-corp.nl')
differ "different local parts differ" "$a" "$b"
check "same domain, same pseudonymous domain" "${a#*@}" "${b#*@}"

b=$(run 'bob@other-corp.nl')
differ "same local part at another domain differs" "${a%@*}" "${b%@*}"

b=$(run 'bob@mail.example-corp.nl')
case $b in
*."${a#*@}")
	ok ;;
*)
	notok "subdomain is not under its parent's pseudonym: $a, $b" ;;
esac

printf 'another key, also not secret\n' > "$tmp/key2"
chmod 600 "$tmp/key2"
b=$(printf 'bob@example-corp.nl\n' | "$tui" -k "$tmp/key2")
differ "another key gives another pseudonym" "$a" "$b"

# --- what is left alone ---

for x in joe@example.com joe@mail.example.net x@example.org \
    x@foo.test x@foo.example x@foo.invalid x@localhost.localhost; do
	out=$(run "$x")
	check "reserved name $x is kept" "$x" "$out"
done

for x in 'no address here' 'bob@' '@example-corp.nl' 'bob@localhost' \
    'bob@1.2.3.4' 'bob@foo.c' 'bob@-foo.nl' '.bob.@foo.nl' 'a..b@foo.nl' \
    'version 1.2.3' 'e.g. this' 'café'; do
	out=$(run "$x")
	check "not an address: $x" "$x" "$out"
done

printf '# comment\ngoogle.com\nkeep.me@example-corp.nl  # this one\n\n' \
    > "$tmp/keep"
for x in noreply@google.com x@mail.google.com Keep.Me@example-corp.nl; do
	out=$(run "$x" -K "$tmp/keep")
	check "keep list keeps $x" "$x" "$out"
done
out=$(run 'other@example-corp.nl' -K "$tmp/keep")
differ "keep list keeps only what it names" "other@example-corp.nl" "$out"
out=$(run 'x@notgoogle.com' -K "$tmp/keep")
differ "keep list matches whole labels" "x@notgoogle.com" "$out"

# --- addresses in running text ---

p=$(run 'bob@example-corp.nl')
out=$(run 'Bob <bob@example-corp.nl>, "x" (bob@example-corp.nl).')
check "punctuation around addresses" "Bob <$p>, \"x\" ($p)." "$out"

out=$(run 'mailto:bob@example-corp.nl;')
check "mailto: URI" "mailto:$p;" "$out"

out=$(run '<p>bob@example-corp.nl</p>')
check "inside markup" "<p>$p</p>" "$out"

out=$(run '..bob@example-corp.nl')
check "leading dots are not part of the address" "..$p" "$out"

# --- bare domain names, with -d ---

out=$(run 'see example-corp.nl here')
check "bare domains kept without -d" 'see example-corp.nl here' "$out"

d=${p#*@}
out=$(run 'see example-corp.nl. Or www.example-corp.nl!' -d)
w=$(run 'www.example-corp.nl' -d)
check "bare domains with -d" "see $d. Or $w!" "$out"
case $w in
*."$d")
	ok ;;
*)
	notok "www is not under its parent's pseudonym: $w" ;;
esac

out=$(run '_dmarc.example-corp.nl' -d)
check "underscore labels are kept" "_dmarc.$d" "$out"

for x in 'tui.c' '1.2.3.4' 'e.g.' 'foo_bar' 'example.com' 'a+b.nl'; do
	out=$(run "$x" -d)
	check "-d leaves $x alone" "$x" "$out"
done

out=$(run 'https://www.example-corp.nl/path?q=1' -d)
check "-d in a URL" "https://$w/path?q=1" "$out"

# --- -s ---

out=$(run 'bob@example-corp.nl' -s test)
case $out in
*.test)
	ok ;;
*)
	notok "-s test: $out" ;;
esac
check "-s does not change the rest" "${p%.example.com}" "${out%.test}"

for s in example.org mail.example.net invalid; do
	if run 'x@y.nl' -s "$s" >/dev/null; then
		ok
	else
		notok "-s $s refused"
	fi
done
for s in example.co.uk com strandkip.nl; do
	if run 'x@y.nl' -s "$s" >/dev/null; then
		notok "-s $s accepted"
	else
		ok
	fi
done

# --- the key ---

if printf 'x\n' | "$tui" >/dev/null 2>&1; then
	notok "runs without -k"
else
	ok
fi
if printf 'x\n' | "$tui" -k "$tmp/nonexistent" >/dev/null 2>&1; then
	notok "runs with a missing key"
else
	ok
fi
cp "$k" "$tmp/openkey"
chmod 640 "$tmp/openkey"
if printf 'x\n' | "$tui" -k "$tmp/openkey" >/dev/null 2>&1; then
	notok "accepts a key readable by its group"
else
	ok
fi
printf 'short\n' > "$tmp/shortkey"
chmod 600 "$tmp/shortkey"
if printf 'x\n' | "$tui" -k "$tmp/shortkey" >/dev/null 2>&1; then
	notok "accepts a short key"
else
	ok
fi

# --- files and stdin ---

printf 'bob@example-corp.nl\n' > "$tmp/in1"
printf 'alice@example-corp.nl\n' > "$tmp/in2"
out=$("$tui" -k "$k" "$tmp/in1" - "$tmp/in2" < "$tmp/in1")
check "files and - for stdin" "$p
$p
$(run 'alice@example-corp.nl')" "$out"

printf 'no newline bob@example-corp.nl' > "$tmp/in3"
out=$("$tui" -k "$k" "$tmp/in3")
check "last line without a newline" "no newline $p" "$out"

# --- collisions, with one-word lists ---

out=$(printf 'a@one.nl b@one.nl c@one.nl\n' | "$tiny" -k "$k" 2>"$tmp/err")
set -- $out
if [ $# -eq 3 ] && [ "$1" != "$2" ] && [ "$2" != "$3" ] &&
    [ "$1" != "$3" ]; then
	ok
else
	notok "collisions are not resolved: $out"
fi
case ${1-} in
alice.spaghetti@spaghetti-spaghetti-spaghetti.example.com)
	ok ;;
*)
	notok "first claimant does not get the plain name: ${1-}" ;;
esac
if grep -q 'collision' "$tmp/err"; then
	ok
else
	notok "collision not reported"
fi
out2=$(printf 'a@one.nl b@one.nl c@one.nl\n' | "$tiny" -k "$k" 2>/dev/null)
check "collision resolution is repeatable" "$out" "$out2"
out=$(printf 'x@one.nl x@two.nl\n' | "$tiny" -k "$k" 2>/dev/null)
set -- $out
d1=${1-}
d2=${2-}
differ "colliding domains are told apart" "${d1#*@}" "${d2#*@}"

# --- a fixed corpus, to catch any change to the mapping itself ---

"$tui" -d -k "$k" "$here/golden.in" > "$tmp/golden.out" 2>&1
if cmp -s "$here/golden.out" "$tmp/golden.out"; then
	ok
else
	notok "golden output changed; diff follows"
	diff "$here/golden.out" "$tmp/golden.out"
fi

echo "$pass passed, $fail failed"
[ "$fail" -eq 0 ]
