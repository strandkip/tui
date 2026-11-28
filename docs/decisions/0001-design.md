# 0001. Keyed, readable, structure-preserving pseudonyms

- **Status:** Proposed
- **Recorded:** 28 November 2026

## Decision

tui is a filter, in C with libcrypto, that replaces email addresses
(and with `-d`, bare domain names) with pseudonyms under names reserved
by RFC 2606, `example.com` by default.

- Each pseudonym is picked by HMAC-SHA256, keyed with a secret read
  from a file that only its owner can read, and never given on the
  command line.
- Domains are mapped from the right. The last two labels together
  become three nouns; each label to their left becomes two nouns,
  keyed by that label and everything to its right. Labels starting
  with an underscore are kept. Local parts become a given name and a
  noun, keyed by the local part and its real domain.
- Domains are compared without regard to case, and so are local parts
  unless `-c` is given.
- Names under RFC 2606 names, and names in a keep list, are left
  alone.
- Collisions within a run are detected; the later name gets eight hex
  digits from its HMAC appended, with a warning.

## Reason

An unkeyed hash of an address can be reversed by hashing guesses: the
set of plausible domains is small. A keyed hash cannot, without the key.

Readable pseudonyms (`alice.spaghetti`) are easier to follow in a
corpus than hex, which is the point of keeping them consistent.

Mapping domains label by label keeps the relationship between a domain
and its subdomains. DMARC's relaxed alignment depends on exactly that,
so a corpus that lost it would be no use for testing. Treating the last
two labels as one unit stands in for the Public Suffix List without
shipping it: for `co.uk` the registered domain just becomes a two-noun
label under a three-noun one, and the structure still survives.

Three nouns for the base unit give about 30 bits, so even thousands of
domains rarely collide; two for labels under it, and a name and a noun
for local parts, give about 20 bits among siblings, which are few. The
word lists are 790 names and 1152 nouns.

C, not POSIX sh and awk, because POSIX awk has no bitwise operations
and a hash written in it would be slow and hard to review. libcrypto is
LibreSSL in OpenBSD base, so this adds no dependency there.

## Open

- IP addresses. Mapping into the documentation ranges cannot be
  consistent for IPv4, which has only 768 such addresses. cryptopANT
  (Crypto-PAn, from ISI) preserves prefixes and is the likely route,
  as an optional `-i`, once its licence and LibreSSL build are checked.
- Collision resolution depends on input order. A persistent map file
  would fix that, at the cost of keeping data that has to have a
  declared retention.
