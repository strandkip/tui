# 0005. Names with something attached

- **Status:** Proposed
- **Recorded:** 29 December 2026

## Decision

Text that is joined to an address, a domain name or an IP address no
longer hides it. What is recognised is replaced, and the rest kept:

- after a name, `-` or `_` and more, as in `example-corp.nl-2026`, and
  labels that start with a digit, not only labels of digits alone (0004);
- before a name, `.-`, `-.`, or two or more dots;
- after an IP address, a dot and a port, as tcpdump writes it.

A last label that starts with `xn--` counts as a top-level domain. An
IPv6 address after `@` is replaced. A local part that breaks RFC 5321's
rules, with two dots together, a dot at the end, or more than 64
characters, is replaced whole, though three or more dots together are
taken for an ellipsis in front of the address.

## Reason

A security audit found these spellings left as they were, or with the
local part left. tui is for removing people from a corpus, so when in
doubt it should replace too much rather than too little. The cost is a
few false matches: `alert.tls-fail` is taken for `alert.tls` and
`-fail`, and a version number of five parts for an address and a port.
`-K` keeps names that matter.

No pseudonym changes: the same name gets the same one as before.
