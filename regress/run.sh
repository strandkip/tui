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
# Where any part of this software is not protected by copyright, the
# author claims no rights in it, and anyone may use, copy, modify and
# distribute it for any purpose without restriction. The disclaimer
# above applies to it too.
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
    'bob@1.2.3.4' 'bob@foo.c' 'bob@-foo.nl' '...@foo.nl' \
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
out=$(run 'KEEP.ME@example-corp.nl' -c -K "$tmp/keep")
check "keep list ignores case even with -c" 'KEEP.ME@example-corp.nl' "$out"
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

out=$(run 'dkim=pass header.d=example-corp.nl; d=example-corp.nl' -d)
check "a domain name after = is replaced" "dkim=pass header.d=$d; d=$d" "$out"
out=$(run 'a%example-corp.nl' -d)
check "a domain name after % is replaced" "a%$d" "$out"
out=$(run 'b=Zm9v+YmFy/x==' -d -i)
check "base64 is left alone" 'b=Zm9v+YmFy/x==' "$out"

for x in 'tui.c' '1.2.3.4' 'e.g.' 'foo_bar' 'example.com' 'a+b.nl'; do
	out=$(run "$x" -d)
	check "-d leaves $x alone" "$x" "$out"
done

out=$(run 'https://www.example-corp.nl/path?q=1' -d)
check "-d in a URL" "https://$w/path?q=1" "$out"

# A local part tui does not recognise: the domain is still a bare name.
out=$(run '"a b"@example-corp.nl')
check "an unrecognised address is left alone" '"a b"@example-corp.nl' "$out"
out=$(run '"a b"@example-corp.nl' -d)
check "-d replaces the domain after an unrecognised local part" \
    "\"a b\"@$d" "$out"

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

# --- IP addresses, with -i ---

# common4 a b: the number of leading bits two IPv4 addresses share
common4() {
	oldifs=$IFS
	IFS=.
	set -- $1 $2
	IFS=$oldifs
	x=$(( ($1 << 24 | $2 << 16 | $3 << 8 | $4) ^
	    ($5 << 24 | $6 << 16 | $7 << 8 | $8) ))
	bits=32
	while [ "$x" -ne 0 ]; do
		x=$((x >> 1))
		bits=$((bits - 1))
	done
	echo "$bits"
}

out=$(run '8.8.8.8')
check "IPv4 kept without -i" '8.8.8.8' "$out"

a=$(run '8.8.8.8' -i)
differ "IPv4 replaced with -i" '8.8.8.8' "$a"
case $a in
*[!0-9.]*)
	notok "IPv4 pseudonym is not a dotted quad: $a" ;;
*.*.*.*)
	ok ;;
*)
	notok "IPv4 pseudonym is not a dotted quad: $a" ;;
esac
b=$(run '8.8.8.8' -i)
check "IPv4 is consistent" "$a" "$b"
b=$(printf '8.8.8.8\n' | "$tui" -i -k "$tmp/key2")
differ "IPv4 depends on the key" "$a" "$b"

for pair in '8.8.8.8 8.8.4.4' '8.8.8.8 8.8.8.9' '8.8.8.8 9.8.8.8' \
    '1.2.3.4 129.2.3.4' '81.2.69.142 81.2.69.160'; do
	set -- $pair
	x=$(run "$1" -i)
	y=$(run "$2" -i)
	check "prefix preserved for $1 and $2" "$(common4 "$1" "$2")" \
	    "$(common4 "$x" "$y")"
done

out=$(run 'from 8.8.8.8, port 8.8.8.8:53 and 8.8.8.8.' -i)
check "IPv4 in running text" "from $a, port $a:53 and $a." "$out"

for x in 10.1.2.3 127.0.0.1 172.16.0.1 172.31.255.255 192.168.1.1 \
    169.254.1.1 100.64.0.1 192.0.2.1 198.51.100.1 203.0.113.1 \
    224.0.0.1 239.255.255.255 240.0.0.1 255.255.255.255 0.0.0.0 \
    198.18.0.1 198.19.255.255 \
    '01.2.3.4' '1.2.3' '1.2.3.4.5.6' '1.2.3.4.70000' '256.1.1.1' 'v1.2.3.4'; do
	out=$(run "$x" -i)
	check "-i leaves $x alone" "$x" "$out"
done
out=$(run '172.32.0.1' -i)
differ "172.32.0.1 is not private" '172.32.0.1' "$out"
for x in 198.17.255.255 198.20.0.1 223.255.255.255; do
	out=$(run "$x" -i)
	differ "$x is not special" "$x" "$out"
done

a=$(run '2001:4860:4860::8888' -i)
differ "IPv6 replaced with -i" '2001:4860:4860::8888' "$a"
b=$(run '2001:4860:4860::8844' -i)
check "IPv6 prefix preserved" "${a%:*}" "${b%:*}"
b=$(run '2001:4860:4860:0:0:0:0:8888' -i)
check "IPv6 forms are compared as addresses" "$a" "$b"
b=$(run '2001:4860:4860::8888' -i -d)
check "-d does not disturb IPv6" "$a" "$b"

v4=$(run '8.8.8.8' -i)
v4b=$(run '8.8.4.4' -i)
b=$(run '2001:4860:4860::8844' -i)
out=$(run 'client-ip=8.8.8.8; ip=8.8.8.8' -i -d)
check "IPv4 after =" "client-ip=$v4; ip=$v4" "$out"
out=$(run '8.8.8.8-8.8.4.4' -i)
check "a range of IPv4 addresses" "$v4-$v4b" "$out"
out=$(run 'host_8.8.8.8-x' -i)
check "IPv4 joined to other text" "host_$v4-x" "$out"
out=$(run 'client-ip=2001:4860:4860::8888;' -i)
check "IPv6 after =" "client-ip=$a;" "$out"
out=$(run '2001:4860:4860::8888-2001:4860:4860::8844' -i)
check "a range of IPv6 addresses" "$a-$b" "$out"
out=$(run 'a%8.8.8.8 a%2001:4860:4860::8888' -i)
check "addresses after %" "a%$v4 a%$a" "$out"
out=$(run '8.8.8.8-2001:4860:4860::8888 host_2001:4860:4860::8888' -i)
check "IPv6 after - and _" "$v4-$a host_$a" "$out"
out=$(run '[IPv6:2001:4860:4860::8888] [ipv6:2001:4860:4860::8888]' -i)
check "an IPv6 address literal" "[IPv6:$a] [ipv6:$a]" "$out"
a4=$(run '8.8.8.8' -i)
out=$(run '8.8.8.8.53 > 8.8.8.8.65535: x...8.8.8.8' -i)
check "a port after a dot" "$a4.53 > $a4.65535: x...$a4" "$out"
out=$(run 'example-corp.nl-8.8.8.8.53' -d -i)
check "a name joined to an address" "$d-$a4.53" "$out"
a=$(run '2001:4860:4860::8888' -i)
out=$(run '2001:4860:4860::8888.53 > 2001:4860:4860::8888.domain: x' -i)
check "a port after a dot, IPv6" "$a.53 > $a.domain: x" "$out"
out=$(run 'root@2001:4860:4860::8888' -i)
check "IPv6 after @" "root@$a" "$out"
out=$(run 'v=spf1 ip6:2001:4860:4860::8888 -all' -i)
check "ip6: in SPF" "v=spf1 ip6:$a -all" "$out"
out=$(run 'xip6:2001:4860:4860::8888' -i)
check "ip6: only as a whole word" 'xip6:2001:4860:4860::8888' "$out"

out=$(run 'at [2001:4860:4860::8888]:53, or 2001:4860:4860::8888.' -i)
check "IPv6 in running text" "at [$a]:53, or $a." "$out"

for x in '::' '::1' 'fe80::1%eth0' 'fd00::1' 'ff02::1' '2001:db8::1' \
    '::ffff:8.8.8.8' 'std::cout' '12:30:45' '00:11:22:33:44:55' \
    'deadbeef' 'cafe:' 'x2001:4860::1' '2001:4860::1x'; do
	out=$(run "$x" -i)
	check "-i leaves $x alone" "$x" "$out"
done

printf '8.8.8.8\n2001:4860:4860:0::8888\n' > "$tmp/keepip"
out=$(run '8.8.8.8 2001:4860:4860::8888 8.8.4.4' -i -K "$tmp/keepip")
case $out in
'8.8.8.8 2001:4860:4860::8888 '*)
	ok ;;
*)
	notok "keep list does not keep IP addresses: $out" ;;
esac
check "keep list keeps only what it names" "${out##* }" "$(run 8.8.4.4 -i)"

"$tui" -i -k "$k" "$here/golden-ip.in" > "$tmp/golden-ip.out" 2>&1
if cmp -s "$here/golden-ip.out" "$tmp/golden-ip.out"; then
	ok
else
	notok "golden IP output changed; diff follows"
	diff "$here/golden-ip.out" "$tmp/golden-ip.out"
fi

# --- display names, with -n ---

p=$(run 'bob@example-corp.nl')
q=$(run 'alice@example-corp.nl')
# the display name -n should give an address: reuben.sail@... is Reuben Sail
dn() {
	l=${1%%@*}
	first=${l%%.*}
	rest=${l#*.}
	printf '%s%s %s%s\n' "$(printf '%s' "$first" | cut -c1 | tr a-z A-Z)" \
	    "$(printf '%s' "$first" | cut -c2-)" \
	    "$(printf '%s' "$rest" | cut -c1 | tr a-z A-Z)" \
	    "$(printf '%s' "$rest" | cut -c2-)"
}
P=$(dn "$p")
Q=$(dn "$q")

out=$(run 'From: Bob Smith <bob@example-corp.nl>')
check "names kept without -n" "From: Bob Smith <$p>" "$out"

out=$(run 'From: Bob Smith <bob@example-corp.nl>' -n)
check "-n replaces a display name" "From: $P <$p>" "$out"

out=$(run 'To: "Smith, Bob" <bob@example-corp.nl>, Alice <alice@example-corp.nl>' -n)
check "-n with quoted names and lists" "To: $P <$p>, $Q <$q>" "$out"

out=$(run 'To: "Bob \"the\" Smith" <bob@example-corp.nl>' -n)
check "-n with escaped quotes" "To: $P <$p>" "$out"

out=$(run 'To: "a\"b" <bob@example-corp.nl>' -n)
check "-n with an odd number of quotes" "To: $P <$p>" "$out"

out=$(printf 'To: <alice@example-corp.nl>,\n  =?UTF-8?Q?B=C3=B6b?= <bob@example-corp.nl>\n' |
    "$tui" -n -k "$k")
check "-n with an encoded word on a continuation line" "To: <$q>,
  $P <$p>" "$out"

out=$(run 'Cc: bob@example-corp.nl (Bob Smith), <alice@example-corp.nl>' -n)
check "-n with an old-style comment" "Cc: $p ($P), <$q>" "$out"

out=$(run 'From: Joe <joe@example.com>' -n)
check "-n keeps the name of a kept address" 'From: Joe <joe@example.com>' \
    "$out"

out=$(run 'write to Bob <bob@example-corp.nl> (him)' -n)
check "-n leaves running text alone" "write to Bob <$p> (him)" "$out"

out=$(run 'To: "Bob <bob@example-corp.nl>' -n)
check "-n leaves an unbalanced quote alone" "To: \"Bob <$p>" "$out"

out=$(run 'Received: from mx (mx [8.8.8.8]) for <bob@example-corp.nl>; x' -n)
check "-n leaves trace fields alone" \
    "Received: from mx (mx [8.8.8.8]) for <$p>; x" "$out"

out=$(run 'Subject: mail from Bob <bob@example-corp.nl>' -n)
check "-n leaves Subject alone" "Subject: mail from Bob <$p>" "$out"

out=$(printf 'cc: Bob <bob@example-corp.nl>,\n Alice <alice@example-corp.nl>\nX-Note: x,\n Alice <alice@example-corp.nl>\n' |
    "$tui" -n -k "$k")
check "-n follows continuation lines" "cc: $P <$p>,
 $Q <$q>
X-Note: x,
 Alice <$q>" "$out"

# Lumo's review (December 2026): continuation state must not carry
# from one file to the next.
printf 'To: Bob <bob@example-corp.nl>,\n' > "$tmp/n1"
printf ' Alice <alice@example-corp.nl> is not a header\n' > "$tmp/n2"
out=$("$tui" -n -k "$k" "$tmp/n1" "$tmp/n2")
check "-n starts each file afresh" "To: $P <$p>,
 Alice <$q> is not a header" "$out"

out=$(printf 'To: Bob <bob@example-corp.nl>,\n\n Alice <alice@example-corp.nl>\n' |
    "$tui" -n -k "$k")
check "-n stops at a blank line" "To: $P <$p>,

 Alice <$q>" "$out"

# --- domains followed by numeric labels, with -d ---

d=$(run 'example-corp.nl' -d)
out=$(run 'Report-ID: example-corp.nl.1795651200.1795737600' -d)
check "-d replaces a domain before numeric labels" \
    "Report-ID: $d.1795651200.1795737600" "$out"
out=$(run 'id example-corp.nl.12.' -d)
check "-d with one numeric label and a full stop" "id $d.12." "$out"
for x in 'example-corp.nl.1795651200' 'foo.1' '1.2.3' 'v1.2.3' 'tui.c.1'; do
	out=$(run "$x")
	check "numeric labels kept without -d: $x" "$x" "$out"
done
for x in 'foo.1' '1.2.3' 'tui.c.1' 'example.com.12' 'nl.1.2' 'example-corp.nlx12'; do
	out=$(run "$x" -d)
	check "-d leaves $x alone" "$x" "$out"
done

# --- names and addresses with something attached ---

for x in '-2026' '_backup' '-' '--x' '.2026' '.2026-12' '...x' '.-x'; do
	out=$(run "bob@example-corp.nl$x")
	check "address before $x" "$p$x" "$out"
	out=$(run "example-corp.nl$x" -d)
	check "-d with $x after the name" "$d$x" "$out"
	out=$(run "x.-example-corp.nl$x" -d)
	check "-d with $x after and .- before the name" "x.-$d$x" "$out"
done
out=$(run 'example-corp.nl..example-corp.nl' -d)
check "-d on both sides of two dots" "$d..$d" "$out"
out=$(run 'see...bob@example-corp.nl')
check "an ellipsis is not part of the address" "see...$p" "$out"
out=$(run 'example-corp.nl...bob@example-corp.nl' -d)
check "-d before an ellipsis" "$d...$p" "$out"
long=$(awk 'BEGIN { while (n++ < 40) printf "zebra." }')
longer=$(awk 'BEGIN { while (n++ < 400) printf "zebra." }')
for x in 'zebra..x' 'zebra.' "${long}x" "${longer}x"; do
	out=$(run "<$x@example-corp.nl>")
	case $out in
	*zebra*|*example-corp*)
		notok "local part that breaks the rules kept: $out" ;;
	"<"*"@$d>")
		ok ;;
	*)
		notok "local part that breaks the rules: $out" ;;
	esac
done
out=$(run "${longer}example-corp.nl" -d)
case $out in
*corp.nl)
	notok "-d on a name that is too long: $out" ;;
*)
	ok ;;
esac
out=$(run 'example-corp.xn--p1ai bob@example-corp.xn--p1ai.' -d)
case $out in
*corp*|*xn--*)
	notok "a TLD that starts xn--: $out" ;;
*)
	ok ;;
esac
out=$(run "$(run 'bob@example-corp.nl-2026 example-corp.nl_x' -d)" -d)
check "and again changes nothing" "$p-2026 ${d}_x" "$out"
for x in 'foo.bar.x1' 'a.b.c-d' 'v1.2.3-rc1' '...' '.-.' 'example.com-1'; do
	out=$(run "$x" -d)
	check "-d leaves $x alone" "$x" "$out"
done

x=$(awk 'BEGIN { while (n++ < 115) printf "a." }')
out=$(run "${x}example-corp.nl" -d)
case $out in
a.*|*corp*)
	notok "a name of many labels kept: $out" ;;
*."$d")
	ok ;;
*)
	notok "a name of many labels: $out" ;;
esac

# --- words, with -W ---

printf '# hosts\nweka\nKakapo  # test box\n\n' > "$tmp/words"
w=$(run 'weka' -W "$tmp/words")
differ "-W replaces a listed word" 'weka' "$w"
case $w in
*[!a-z]*|'')
	notok "-W pseudonym is not one lower-case word: $w" ;;
*)
	ok ;;
esac
out=$(run '<selector>weka-rsa</selector> <selector>Weka_ed25519</selector>' \
    -W "$tmp/words")
check "-W inside hyphenated and underscored words" \
    "<selector>$w-rsa</selector> <selector>${w}_ed25519</selector>" "$out"
out=$(run 'wekas weka2 aweka' -W "$tmp/words")
check "-W matches whole words only" 'wekas weka2 aweka' "$out"
out=$(run 'weka' -W "$tmp/words")
check "-W is consistent" "$w" "$out"
k2=$(run 'kakapo' -W "$tmp/words")
differ "-W gives different words different pseudonyms" "$w" "$k2"
out=$(run 'weka-rsa')
check "words kept without -W" 'weka-rsa' "$out"
out=$(run 'bob@weka.example-corp.nl' -W "$tmp/words")
check "-W does not touch replaced addresses" \
    "$(run 'bob@weka.example-corp.nl')" "$out"
printf 'weka-rsa\n' > "$tmp/badwords"
if run 'x' -W "$tmp/badwords" >/dev/null; then
	notok "-W accepts a word with a hyphen"
else
	ok
fi
out=$(printf 'weka kakapo\n' | "$tiny" -k "$k" -W "$tmp/words" 2>/dev/null)
set -- $out
differ "-W collisions are told apart" "${1-}" "${2-}"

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
