# 0002. IP addresses by Crypto-PAn, written here

- **Status:** Proposed
- **Recorded:** 28 November 2026

## Decision

With `-i`, tui replaces IPv4 and IPv6 addresses using Crypto-PAn (Xu,
Fan, Ammar and Moon, ICNP 2002), implemented in tui.c from the paper on
top of libcrypto's AES. The AES key and the two pads (one for IPv4, one
for IPv6) are derived from the tui key by HMAC, so there is still one
secret. Addresses in RFC 6890's special-purpose ranges, and dotted
quads with leading zeros, are left alone. The keep list may name IP
addresses, which match exactly.

## Reason

Mapping into the documentation ranges cannot be consistent for IPv4,
which has only 768 such addresses. Crypto-PAn keeps the length of the
prefix any two addresses share, so addresses in the same network stay
in the same network. That is what a DMARC corpus needs: which reports
came from the same sender's network.

ISI's cryptopANT implements Crypto-PAn, but is GPL-2.0-only, so linking
it would make tui's binary GPL. The algorithm is a few dozen lines once
AES is to hand, so tui has its own, written without reference to
cryptopANT's code. Its output is not meant to match cryptopANT's or any
other implementation's.

Special-purpose addresses identify nobody outside their own network,
and leaving them alone keeps a report readable. Leading-zero dotted
quads are ambiguous (some parsers read them as octal), so tui does not
guess.

## Consequences

Pseudonymous IP addresses are ordinary addresses, and some belong to
somebody else; they cannot be marked as fake the way RFC 2606 names
can. Running tui twice with `-i` maps them twice.
