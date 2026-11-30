# tui

tui replaces the email addresses in text, and optionally the domain
names, display names and IP addresses, with readable pseudonyms under
names that RFC 2606 reserves:

    $ echo 'From: Bob <bob@example-corp.nl>' | tui -n -k ~/.tui.key
    From: Reuben Sail <reuben.sail@chocolate-bun-adze.example.com>

Without `-n`, Bob would have stayed Bob: display names are only
replaced when asked, and only in address header fields.

Your pseudonyms will differ from these: they depend on the key.

The same address always gets the same pseudonym, so a corpus can be
shared without the addresses in it while still showing which messages
came from whom. Pseudonyms are chosen by an HMAC keyed with a secret
that never leaves your machine, so nobody can work back from them by
guessing. Addresses at the same domain stay at the same pseudonymous
domain, and subdomains stay under their parent's pseudonym, so the
structure that matters for things like DMARC alignment survives.

With `-i`, IPv4 and IPv6 addresses are replaced too, by Crypto-PAn,
which keeps addresses in the same network in the same network.

The tūī is a New Zealand bird that does a fine impression of others
without being any of them.

See the manual page, [tui.1](tui.1), for the details, and
[docs/decisions](docs/decisions/) for why it works as it does.

## Building

tui is C, and needs only libcrypto: LibreSSL in OpenBSD's base system,
or OpenSSL elsewhere.

    make
    make test
    make install    # to /usr/local; set PREFIX to change it

The Makefile is POSIX make, and the tests are POSIX sh. They run on
Linux and OpenBSD. On OpenBSD, tui runs under pledge(2) and unveil(2).

## Making a key

Any 16 to 1024 bytes will do, in a file that only you can read:

    (umask 077 && openssl rand 32 > ~/.tui.key)

Keep it. A new key gives every address a new pseudonym, and anybody
with the key can confirm a guess at what a pseudonym stands for.

## Crypto-PAn

The `-i` option uses the Crypto-PAn scheme for prefix-preserving IP
address anonymisation, described in:

> Jun Xu, Jinliang Fan, Mostafa H. Ammar and Sue B. Moon,
> "Prefix-Preserving IP Address Anonymization: Measurement-based
> Security Evaluation and a New Cryptography-based Scheme",
> Proceedings of the 10th IEEE International Conference on Network
> Protocols (ICNP 2002), Paris, November 2002.

tui's implementation is a clean-room one, written from that paper
alone, on top of libcrypto's AES. It is not derived from any other
implementation of Crypto-PAn, several of which are under other
licences: ISI's cryptopANT, for example, is GPL-2.0-only. Of
cryptopANT, only the licence notice at the top of its source was read,
to find out what its licence was. tui's output is not meant to match
that of any other implementation.

## Licence

ISC; see [LICENCE](LICENCE). The code and the word lists were written
mostly with an AI model. It is not settled whether copyright applies to
such code. Where it does, these are the terms, and where it does not,
nothing restricts its use: the end of LICENCE says so.
