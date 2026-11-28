# 0004. Report IDs and listed words

- **Status:** Proposed
- **Recorded:** 28 November 2026

## Decision

With `-d`, a domain name followed only by labels of digits, such as the
report ID `example-corp.nl.1795651200.1795737600`, has the domain name
replaced and the digits kept.

With `-W wordfile`, the words in the file are replaced wherever they
appear as a whole word of letters and digits, each by a noun chosen by
the HMAC of the word.

## Reason

Both came from scrubbing kotare's DMARC corpus with tui, where a leak
check found real names that tui had left behind.

Some reporters build report IDs from the domain and two timestamps.
The last label is digits, so `-d` did not see a domain name. The digits
are timestamps, not names, and are kept so that the IDs stay unique and
readable.

DKIM selectors are often named after the host that signs, as in
`weka-rsa`. Nothing about such a word marks it as a name, so tui cannot
find them unaided; a list is the honest way to say which words matter.
Matching whole words only, split at anything other than a letter or
digit, finds `weka` in `weka-rsa` and `weka_ed25519` without touching
`wekas`. One noun keeps the result short and in the same shape as the
original.
