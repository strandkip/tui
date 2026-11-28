# 0003. Display names from the address's pseudonym, in address fields only

- **Status:** Proposed
- **Recorded:** 28 November 2026

## Decision

With `-n`, tui replaces display names in the header fields that hold
addresses (From, To, Cc and the rest, and their continuation lines):
the phrase before an address in angle brackets, back to the previous
`:`, `,` or `;`, and a comment just after an address. The new name is
made from the address's pseudonym, so `Bob Smith <bob@...>` becomes
`Reuben Sail <reuben.sail@...>`. It is off by default.

## Reason

The maintainer pointed out that keeping `Bob` in `Bob <bob@...>` leaks
exactly what the address pseudonym hides.

Making the name from the address's pseudonym needs no second mapping,
cannot collide on its own, and reads naturally next to the address. The
cost is that one person with two addresses gets two names, which is no
worse than what happens to the addresses.

Only address fields are touched because only there is the text before
an address reliably a name. In a Received field, a Subject or a message
body, the same words are trace information or a sentence, and replacing
them would mangle the text without making it any safer. Finding
personal names in free text is guesswork, and tui does not pretend to
do it.

## Open

- Names on a different line from their address, in a folded field, are
  missed. Unfolding fields first would catch them.
- tui now buffers each line, and with `-n` keeps one bit of state between
  lines (whether the last field held addresses).
