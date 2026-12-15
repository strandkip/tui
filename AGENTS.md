# tui

Read [strandkip/conventions](https://github.com/strandkip/conventions)
first: it covers licensing, AI disclosure, languages, tests and
writing for every Strandkip repository. This file covers what is
specific to tui.

## What it is for

A filter that replaces email addresses and domain names with
consistent, readable pseudonyms under RFC 2606 names. Its first user is
kotare's DMARC test corpus, which needs real reports with the real
people taken out. The design is in
[docs/decisions/0001-design.md](docs/decisions/0001-design.md).

## Layout

- `tui.c`: the program, style(9).
- `words/names`, `words/nouns`: the word lists. `mkwords.awk` turns
  them into `words.c` at build time, and refuses bad or duplicate
  words.
- `tui.1`: the manual, mdoc. `make lint` runs `mandoc -T lint`.
- `regress/run.sh`: the tests, POSIX sh, run by `make test`.
  `regress/tui-tiny` is tui built with one-word lists, so that every
  pseudonym collides and the collision code gets exercised.
- `regress/golden.in`, `regress/golden-ip.in`: fixed corpora whose
  output must not change; see below.

## Things to know

- **The mapping is a compatibility promise.** Any change to the word
  lists, to what goes into the HMAC, or to how words are picked changes
  every pseudonym, and breaks comparisons with corpora pseudonymised
  before. The golden outputs exist to catch that: if one changes,
  that is a decision for the maintainer, not a fixture to regenerate.
- The test key in `regress/key` is public on purpose. Real keys never
  go into any repository.
- Names under RFC 2606 names are left alone, which makes tui
  idempotent for names and addresses. Keep it that way. IP addresses
  under `-i` cannot be, because no reserved range is big enough.
- The Crypto-PAn code is written from the paper. cryptopANT is
  GPL-2.0-only: do not copy from it or adapt its code.
- Word picks use a 64-bit value modulo the list length; the bias is
  negligible at these sizes, and the lists need not be a power of two.

## Building and testing

    make && make test

Run the tests under `dash` and `bash --posix` as well as `sh`. For
memory errors, build with `CC=gcc CFLAGS="-g -O1
-fsanitize=address,undefined" LDFLAGS="-fsanitize=address,undefined"`
and run the tests and some random input through it.

`.github/workflows/test.yml` does all of that on Linux for every push and
pull request, and builds the word lists with busybox awk. There is no
OpenBSD job yet: GitHub has no hosted OpenBSD runners. Before a release,
run `make && make test` on OpenBSD by hand, where pledge and unveil are
real and sh is OpenBSD's own.

`.github/workflows/review.yml` has Lumo review each pull request once,
when it is opened or marked ready, as strandkip/conventions decision
0011 describes. Check each finding against the code and answer it by
number before changing anything; add the label `review` to ask again.
Once every finding is answered, add the label `answered`: Lumo then
checks the answers against the code, once, and labels the pull
request `consensus` or `no-consensus` (decision 0012).
