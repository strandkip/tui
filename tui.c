/*
 * Copyright (c) 2026 Joe Abley
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 * Where any part of this software is not protected by copyright, the
 * author claims no rights in it, and anyone may use, copy, modify and
 * distribute it for any purpose without restriction. The disclaimer
 * above applies to it too.
 */

/*
 * tui: replace email addresses and domain names in text with consistent,
 * readable pseudonyms under names reserved by RFC 2606.
 */

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/socket.h>

#include <netinet/in.h>
#include <arpa/inet.h>

#include <ctype.h>
#include <err.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <openssl/evp.h>
#include <openssl/hmac.h>

#include "words.h"

#ifndef __OpenBSD__
#define pledge(promises, execpromises)	0
#define unveil(path, permissions)	0
#endif

#define KEY_MIN		16	/* bytes */
#define KEY_MAX		1024
#define LOCAL_MAX	1024	/* RFC 5321 says 64, but scrub longer ones too */
#define DOMAIN_MAX	253
#define LABEL_MAX	63
#define LABELS_MAX	127
#define NAME_MAX_	8192	/* longest pseudonym we build: 127 labels */
#define NBUCKETS	65536

struct entry {
	struct entry	*next;
	char		*name;
	char		*value;
};

static struct entry	*claimed[NBUCKETS];	/* pseudonym -> original */
static struct entry	*kept[NBUCKETS];	/* names to leave alone */
static struct entry	*words[NBUCKETS];	/* words to replace, with -W */

static unsigned char	 key[KEY_MAX + 1];
static size_t		 keylen;
static int		 cflag;		/* local parts are case-sensitive */
static int		 dflag;		/* rewrite bare domain names too */
static int		 iflag;		/* rewrite IP addresses too */
static int		 nflag;		/* rewrite display names too */
static int		 inaddr;	/* -n: the last header field held addresses */
static int		 wflag;		/* replace listed words too */
static char		*obuf;		/* output for the current line */
static size_t		 olen, ocap;
static EVP_CIPHER_CTX	*aes;
static unsigned char	 pad4[16], pad6[16];
static char		 base[DOMAIN_MAX + 1] = "example.com";

static const char *const reserved[] = {
	"example", "test", "invalid", "localhost",
	"example.com", "example.net", "example.org",
};

static void		 usage(void);
static void		 readkey(int, const char *);
static void		 readkeep(FILE *, const char *);
static unsigned int	 hash(const char *);
static const char	*lookup(struct entry **, const char *);
static void		 insert(struct entry **, const char *, const char *);
static int		 claim(const char *, const char *);
static int		 suffixin(const char *, int);
static void		 lower(char *);
static void		 mac(int, const char *, const char *,
			    unsigned char [32]);
static uint64_t		 be64(const unsigned char *);
static int		 mapdomain(const char *, char *, size_t);
static void		 maplocal(const char *, const char *, const char *,
			    char *, size_t);
static int		 islocalc(int);
static int		 islabelc(int, int);
static size_t		 domainlen(const char *, size_t, int);
static size_t		 domainend(const char *, size_t, int, size_t *);
static int		 doaddress(const char *, size_t, const char *, size_t,
			    char *, size_t);
static void		 emit(const char *, size_t);
static void		 emitc(int);
static void		 emits(const char *);
static int		 isheader(const char *, size_t);
static void		 displayname(const char *, char *, size_t);
static void		 rename_phrase(size_t, const char *);
static size_t		 rename_comment(const char *, size_t, const char *);
static void		 dobare(const char *, size_t);
static void		 dorun(const char *, size_t);
static void		 emitwords(const char *, size_t);
static size_t		 quad(const char *, size_t, unsigned char [4]);
static void		 dosegment(const char *, size_t);
static void		 readwords(FILE *, const char *);
static void		 doline(const char *, size_t);
static void		 dofile(FILE *, const char *);
static void		 ipinit(void);
static void		 aesblock(const unsigned char [16], unsigned char [16]);
static void		 cryptopan(unsigned char *, size_t,
			    const unsigned char [16]);
static int		 special4(const unsigned char *);
static int		 special6(const unsigned char *);
static int		 parse4(const char *, size_t, unsigned char [4]);
static void		 doip(int, const char *, size_t, unsigned char *);
static size_t		 doip6(const char *, size_t, size_t);

static void
usage(void)
{
	fprintf(stderr, "usage: tui [-cdin] [-K keepfile] -k keyfile "
	    "[-s suffix] [-W wordfile] [file ...]\n");
	exit(1);
}

int
main(int argc, char *argv[])
{
	FILE		**fps;
	FILE		*kfp = NULL;
	const char	*keyfile = NULL, *keepfile = NULL, *wordfile = NULL;
	int		 ch, i, kfd;

	if (pledge("stdio rpath unveil", NULL) == -1)
		err(1, "pledge");

	while ((ch = getopt(argc, argv, "cdinK:k:s:W:")) != -1) {
		switch (ch) {
		case 'c':
			cflag = 1;
			break;
		case 'd':
			dflag = 1;
			break;
		case 'i':
			iflag = 1;
			break;
		case 'n':
			nflag = 1;
			break;
		case 'W':
			wordfile = optarg;
			wflag = 1;
			break;
		case 'K':
			keepfile = optarg;
			break;
		case 'k':
			keyfile = optarg;
			break;
		case 's':
			if (strlen(optarg) > DOMAIN_MAX)
				errx(1, "suffix too long");
			strlcpy(base, optarg, sizeof(base));
			lower(base);
			if (!suffixin(base, 0))
				errx(1, "%s: suffix must be a name reserved "
				    "by RFC 2606", optarg);
			break;
		default:
			usage();
		}
	}
	argc -= optind;
	argv += optind;

	if (keyfile == NULL)
		usage();

	if (unveil(keyfile, "r") == -1)
		err(1, "unveil %s", keyfile);
	if (keepfile != NULL && unveil(keepfile, "r") == -1)
		err(1, "unveil %s", keepfile);
	if (wordfile != NULL && unveil(wordfile, "r") == -1)
		err(1, "unveil %s", wordfile);
	for (i = 0; i < argc; i++)
		if (strcmp(argv[i], "-") != 0 && unveil(argv[i], "r") == -1)
			err(1, "unveil %s", argv[i]);
	if (pledge("stdio rpath", NULL) == -1)
		err(1, "pledge");

	if ((kfd = open(keyfile, O_RDONLY)) == -1)
		err(1, "%s", keyfile);
	readkey(kfd, keyfile);
	close(kfd);

	if (keepfile != NULL) {
		if ((kfp = fopen(keepfile, "r")) == NULL)
			err(1, "%s", keepfile);
		readkeep(kfp, keepfile);
		fclose(kfp);
	}
	if (wordfile != NULL) {
		if ((kfp = fopen(wordfile, "r")) == NULL)
			err(1, "%s", wordfile);
		readwords(kfp, wordfile);
		fclose(kfp);
	}
	if (iflag)
		ipinit();

	if ((fps = calloc(argc + 1, sizeof(*fps))) == NULL)
		err(1, NULL);
	for (i = 0; i < argc; i++) {
		if (strcmp(argv[i], "-") == 0)
			fps[i] = stdin;
		else if ((fps[i] = fopen(argv[i], "r")) == NULL)
			err(1, "%s", argv[i]);
	}

	if (pledge("stdio", NULL) == -1)
		err(1, "pledge");

	if (argc == 0)
		dofile(stdin, "stdin");
	for (i = 0; i < argc; i++) {
		dofile(fps[i], argv[i]);
		if (fps[i] != stdin)
			fclose(fps[i]);
	}
	free(fps);
	free(obuf);

	if (fflush(stdout) == EOF || ferror(stdout))
		err(1, "stdout");
	return 0;
}

/*
 * The key is any bytes at all, read whole. It must not be readable by
 * anyone but its owner: whoever has it can confirm a guess at what any
 * pseudonym stands for.
 */
static void
readkey(int fd, const char *path)
{
	struct stat	 sb;
	ssize_t		 n;

	if (fstat(fd, &sb) == -1)
		err(1, "%s", path);
	if (!S_ISREG(sb.st_mode))
		errx(1, "%s: key is not a regular file", path);
	if (sb.st_mode & (S_IRWXG | S_IRWXO))
		errx(1, "%s: key must not be accessible by group or others",
		    path);
	while (keylen < sizeof(key)) {
		n = read(fd, key + keylen, sizeof(key) - keylen);
		if (n == -1)
			err(1, "%s", path);
		if (n == 0)
			break;
		keylen += n;
	}
	if (keylen > KEY_MAX)
		errx(1, "%s: key longer than %d bytes", path, KEY_MAX);
	if (keylen < KEY_MIN)
		errx(1, "%s: key shorter than %d bytes", path, KEY_MIN);
}

/*
 * One domain or address per line. A domain keeps itself and every name
 * under it; an address keeps only itself. # starts a comment.
 */
static void
readkeep(FILE *fp, const char *path)
{
	char		*line = NULL, *p, *q, buf[INET6_ADDRSTRLEN];
	unsigned char	 a6[16];
	size_t		 linesize = 0;
	ssize_t		 linelen;

	while ((linelen = getline(&line, &linesize, fp)) != -1) {
		if ((p = strchr(line, '#')) != NULL)
			*p = '\0';
		for (p = line; *p == ' ' || *p == '\t'; p++)
			continue;
		for (q = p + strlen(p); q > p && isspace((unsigned char)q[-1]);
		    q--)
			continue;
		*q = '\0';
		if (q > p && q[-1] == '.')
			*--q = '\0';
		if (*p == '\0')
			continue;
		lower(p);
		/* IPv6 addresses have many spellings; keep the usual one. */
		if (strchr(p, ':') != NULL && inet_pton(AF_INET6, p, a6) == 1) {
			if (inet_ntop(AF_INET6, a6, buf, sizeof(buf)) == NULL)
				err(1, "inet_ntop");
			p = buf;
		}
		if (lookup(kept, p) == NULL)
			insert(kept, p, "");
	}
	free(line);
	if (ferror(fp))
		err(1, "%s", path);
}

/*
 * One word per line, of letters and digits only, to be replaced
 * wherever it appears as a whole word. # starts a comment.
 */
static void
readwords(FILE *fp, const char *path)
{
	char	*line = NULL, *p, *q;
	size_t	 linesize = 0, lineno = 0;
	ssize_t	 linelen;

	while ((linelen = getline(&line, &linesize, fp)) != -1) {
		lineno++;
		if ((p = strchr(line, '#')) != NULL)
			*p = '\0';
		for (p = line; *p == ' ' || *p == '\t'; p++)
			continue;
		for (q = p + strlen(p); q > p && isspace((unsigned char)q[-1]);
		    q--)
			continue;
		*q = '\0';
		if (*p == '\0')
			continue;
		for (q = p; *q != '\0'; q++)
			if (!isalnum((unsigned char)*q))
				errx(1, "%s:%zu: not a word of letters and "
				    "digits: %s", path, lineno, p);
		lower(p);
		if (lookup(words, p) == NULL)
			insert(words, p, "");
	}
	free(line);
	if (ferror(fp))
		err(1, "%s", path);
}

static unsigned int
hash(const char *s)
{
	uint32_t	h = 2166136261U;	/* FNV-1a */

	while (*s != '\0') {
		h ^= (unsigned char)*s++;
		h *= 16777619U;
	}
	return h % NBUCKETS;
}

static const char *
lookup(struct entry **t, const char *name)
{
	struct entry	*e;

	for (e = t[hash(name)]; e != NULL; e = e->next)
		if (strcmp(e->name, name) == 0)
			return e->value;
	return NULL;
}

static void
insert(struct entry **t, const char *name, const char *value)
{
	struct entry	*e;
	unsigned int	 h = hash(name);

	if ((e = malloc(sizeof(*e))) == NULL ||
	    (e->name = strdup(name)) == NULL ||
	    (e->value = strdup(value)) == NULL)
		err(1, NULL);
	e->next = t[h];
	t[h] = e;
}

/*
 * Take pseudonym for original, unless something else already has it.
 * Returns 0 on success, -1 if it belongs to another original.
 */
static int
claim(const char *pseudonym, const char *original)
{
	const char	*owner;

	if ((owner = lookup(claimed, pseudonym)) != NULL)
		return strcmp(owner, original) == 0 ? 0 : -1;
	insert(claimed, pseudonym, original);
	return 0;
}

/*
 * Is name, or any domain it is under, in the keep list (which != 0) or
 * reserved by RFC 2606 (which == 0)?
 */
static int
suffixin(const char *name, int which)
{
	const char	*p;
	size_t		 i;

	for (p = name; p != NULL; p = (p = strchr(p, '.')) ? p + 1 : NULL) {
		if (which) {
			if (lookup(kept, p) != NULL)
				return 1;
		} else {
			for (i = 0; i < sizeof(reserved) / sizeof(reserved[0]);
			    i++)
				if (strcmp(p, reserved[i]) == 0)
					return 1;
		}
	}
	return 0;
}

static void
lower(char *s)
{
	for (; *s != '\0'; s++)
		*s = tolower((unsigned char)*s);
}

/*
 * HMAC-SHA256 over a tag byte and two strings, each ended by a NUL so
 * that no two different inputs give the same message.
 */
static void
mac(int tag, const char *a, const char *b, unsigned char md[32])
{
	unsigned char	 msg[1 + DOMAIN_MAX + 1 + DOMAIN_MAX + 1 + LOCAL_MAX];
	unsigned int	 mdlen;
	size_t		 alen = strlen(a), blen = strlen(b);

	if (alen + blen + 3 > sizeof(msg))
		errx(1, "name too long");
	msg[0] = tag;
	memcpy(msg + 1, a, alen + 1);
	memcpy(msg + 2 + alen, b, blen + 1);
	if (HMAC(EVP_sha256(), key, keylen, msg, alen + blen + 3, md,
	    &mdlen) == NULL || mdlen != 32)
		errx(1, "HMAC failed");
}

static uint64_t
be64(const unsigned char *p)
{
	uint64_t	v = 0;
	int		i;

	for (i = 0; i < 8; i++)
		v = v << 8 | p[i];
	return v;
}

/*
 * Map a lower-case domain name so that names under the same domain stay
 * under the same pseudonym. The last two labels are taken together, as
 * a rough stand-in for the registered domain, and become three nouns;
 * each label to their left becomes two nouns. Each is chosen by the
 * HMAC of that label and everything to its right. Labels starting with
 * an underscore, such as _dmarc, name protocols rather than anybody,
 * and are kept as they are.
 */
static int
mapdomain(const char *domain, char *out, size_t outsize)
{
	const char	*label[LABELS_MAX];
	char		 parent[NAME_MAX_], cand[NAME_MAX_], word[NAME_MAX_];
	unsigned char	 md[32];
	size_t		 n = 0, len;
	const char	*p;
	int		 i;

	for (p = domain; p != NULL && n < LABELS_MAX;
	    p = (p = strchr(p, '.')) ? p + 1 : NULL)
		label[n++] = p;
	if (p != NULL)
		errx(1, "too many labels");
	if (n < 2)
		errx(1, "%s: not a domain name", domain);

	strlcpy(parent, base, sizeof(parent));
	for (i = n - 2; i >= 0; i--) {
		if (i < (int)n - 2 && label[i][0] == '_') {
			len = strcspn(label[i], ".");
			if (snprintf(cand, sizeof(cand), "%.*s.%s", (int)len,
			    label[i], parent) >= (int)sizeof(cand))
				errx(1, "name too long");
			strlcpy(parent, cand, sizeof(parent));
			continue;
		}
		/*
		 * label[i] points into domain, so it is this label and
		 * everything to its right: "mail.foo.nl", not "mail".
		 * The same label under two parents therefore maps to two
		 * different pseudonyms. (Lumo's review read it the other
		 * way, which is easy to do; hence this comment.)
		 */
		mac('d', label[i], "", md);
		if (i == (int)n - 2)
			snprintf(word, sizeof(word), "%s-%s-%s",
			    nouns[be64(md) % nnouns],
			    nouns[be64(md + 8) % nnouns],
			    nouns[be64(md + 16) % nnouns]);
		else
			snprintf(word, sizeof(word), "%s-%s",
			    nouns[be64(md) % nnouns],
			    nouns[be64(md + 8) % nnouns]);
		if (snprintf(cand, sizeof(cand), "%s.%s", word, parent) >=
		    (int)sizeof(cand))
			errx(1, "name too long");
		if (claim(cand, label[i]) == -1) {
			warnx("pseudonym collision at %s; adding a suffix",
			    cand);
			if (snprintf(cand, sizeof(cand), "%s-%02x%02x%02x%02x.%s",
			    word, md[24], md[25], md[26], md[27], parent) >=
			    (int)sizeof(cand))
				errx(1, "name too long");
			if (claim(cand, label[i]) == -1)
				errx(1, "pseudonym collision at %s", cand);
		}
		strlcpy(parent, cand, sizeof(parent));
	}
	if (strlcpy(out, parent, outsize) >= outsize)
		errx(1, "name too long");
	return 0;
}

/*
 * Map a local part to a given name and a noun, chosen by the HMAC of
 * the local part and its real domain, so that the same mailbox name at
 * two domains gives two different pseudonyms.
 */
static void
maplocal(const char *local, const char *domain, const char *pdomain,
    char *out, size_t outsize)
{
	char		 orig[LOCAL_MAX + 1 + DOMAIN_MAX + 1];
	char		 word[NAME_MAX_];
	unsigned char	 md[32];

	mac('l', local, domain, md);
	snprintf(orig, sizeof(orig), "%s@%s", local, domain);
	snprintf(word, sizeof(word), "%s.%s", names[be64(md) % nnames],
	    nouns[be64(md + 8) % nnouns]);
	if (snprintf(out, outsize, "%s@%s", word, pdomain) >= (int)outsize)
		errx(1, "name too long");
	if (claim(out, orig) == -1) {
		warnx("pseudonym collision at %s; adding a suffix", out);
		if (snprintf(out, outsize, "%s.%02x%02x%02x%02x@%s", word,
		    md[24], md[25], md[26], md[27], pdomain) >= (int)outsize)
			errx(1, "name too long");
		if (claim(out, orig) == -1)
			errx(1, "pseudonym collision at %s", out);
	}
}

/*
 * Characters that may make up a local part, deliberately fewer than RFC
 * 5322 allows, so that punctuation around an address in running text is
 * not taken for part of it. They include every character of a domain
 * name, so one run of them covers both.
 */
static int
islocalc(int c)
{
	return isalnum(c) || (c != '\0' && strchr("._%+=-", c) != NULL);
}

static int
islabelc(int c, int bare)
{
	return isalnum(c) || c == '-' || (bare && c == '_');
}

/*
 * Return the length of the domain name at the start of s, or 0 if there
 * is none: at least two labels of letters, digits and hyphens (and
 * underscores, if bare), no label starting or ending with a hyphen, and
 * a last label of two or more letters, which rules out IP addresses,
 * version numbers and "e.g", or one starting "xn--", as in xn--p1ai.
 */
static size_t
domainlen(const char *s, size_t len, int bare)
{
	size_t	 i = 0, start, end = 0, lstart = 0, nlabels = 0, j;

	for (;;) {
		start = i;
		while (i < len && islabelc((unsigned char)s[i], bare))
			i++;
		if (i == start || i - start > LABEL_MAX || s[start] == '-' ||
		    s[i - 1] == '-')
			break;
		nlabels++;
		end = i;
		lstart = start;
		if (i + 1 < len && s[i] == '.' &&
		    islabelc((unsigned char)s[i + 1], bare))
			i++;
		else
			break;
	}
	if (nlabels < 2 || end > DOMAIN_MAX || end - lstart < 2)
		return 0;
	if (end - lstart > 4 && strncasecmp(s + lstart, "xn--", 4) == 0)
		return end;
	for (j = lstart; j < end; j++)
		if (!isalpha((unsigned char)s[j]))
			return 0;
	return end;
}

/*
 * Find a domain name in the stretch of labels that s starts with, and
 * leave where it starts in start. Returns where it ends, or 0 if there
 * is none. What follows the last label with '-' or '_' is not part of the
 * name, as in "corp.nl-2026", nor are labels after it, which must start
 * with a digit if bare, as in "corp.nl.1795651200". What comes before it
 * is left out if it cannot be part of a name, such as a leading hyphen.
 */
static size_t
domainend(const char *s, size_t len, int bare, size_t *start)
{
	size_t	 a, b, k, t;

	for (b = 0; b < len && (s[b] == '.' ||
	    islabelc((unsigned char)s[b], 1)); b++)
		continue;
	for (;; b = k - 1) {
		for (k = b; k > 0 && s[k - 1] != '.'; k--)
			continue;
		if (b - k > 4 && strncasecmp(s + k, "xn--", 4) == 0)
			for (t = b; t > k && !isalnum((unsigned char)s[t - 1]);
			    t--)
				continue;
		else
			for (t = k; t < b && isalpha((unsigned char)s[t]); t++)
				continue;
		if (t - k >= 2 && t - k <= LABEL_MAX && (t == b ||
		    s[t] == '-' || s[t] == '_')) {
			/* As many labels to the left as can be in a name. */
			for (*start = k; *start > 1; *start = a) {
				for (a = *start - 1; a > 0 &&
				    islabelc((unsigned char)s[a - 1], bare); a--)
					continue;
				while (a < *start - 1 && s[a] == '-')
					a++;
				if (a == *start - 1 || s[*start - 2] == '-' ||
				    *start - 1 - a > LABEL_MAX || t - a > DOMAIN_MAX)
					break;
				if (a == 0 || s[a - 1] != '.') {
					*start = a;
					break;
				}
			}
			if (domainlen(s + *start, t - *start, bare) ==
			    t - *start)
				return t;
		}
		if (k == 0 || (bare && k < b && !isdigit((unsigned char)s[k])))
			return 0;
	}
}

/*
 * Output for the current line goes to a buffer, so that -n can go back
 * and replace a display name once it has found the address after it.
 */
static void
emit(const char *s, size_t n)
{
	char	*p;
	size_t	 cap;

	if (n == 0)
		return;
	if (olen + n > ocap) {
		for (cap = ocap ? ocap : 256; cap < olen + n; cap *= 2)
			continue;
		if ((p = realloc(obuf, cap)) == NULL)
			err(1, NULL);
		obuf = p;
		ocap = cap;
	}
	memcpy(obuf + olen, s, n);
	olen += n;
}

static void
emitc(int c)
{
	char	 ch = c;

	emit(&ch, 1);
}

static void
emits(const char *s)
{
	emit(s, strlen(s));
}

/*
 * Is this line an RFC 5322 header field that holds addresses, such as
 * From or To, or the continuation of one? Display names are only
 * replaced there: elsewhere, the words before an address are as likely
 * to be a sentence, or a Received trace, as a name.
 */
static int
isheader(const char *s, size_t len)
{
	static const char *const fields[] = {
		"from", "to", "cc", "bcc", "reply-to", "sender",
		"resent-from", "resent-to", "resent-cc", "resent-bcc",
		"resent-sender", "mail-followup-to", "mail-reply-to",
		"disposition-notification-to", "x-original-from",
	};
	size_t		 i, f;

	if (len > 0 && (s[0] == ' ' || s[0] == '\t'))
		return inaddr;
	inaddr = 0;
	for (i = 0; i < len && s[i] > ' ' && s[i] <= '~' && s[i] != ':'; i++)
		continue;
	if (i == 0 || i == len || s[i] != ':')
		return 0;
	for (f = 0; f < sizeof(fields) / sizeof(fields[0]); f++)
		if (strlen(fields[f]) == i && strncasecmp(s, fields[f], i) == 0)
			inaddr = 1;
	return inaddr;
}

/*
 * Turn a pseudonymous local part, such as reuben.sail, into a display
 * name, Reuben Sail.
 */
static void
displayname(const char *addr, char *out, size_t outsize)
{
	size_t	 i;
	int	 start = 1;

	for (i = 0; i + 1 < outsize && addr[i] != '\0' && addr[i] != '@';
	    i++) {
		out[i] = addr[i] == '.' ? ' ' : addr[i];
		if (start)
			out[i] = toupper((unsigned char)out[i]);
		start = addr[i] == '.';
	}
	out[i] = '\0';
}

/*
 * With -n, the address just written began at obuf[at] and was preceded
 * by '<'. Replace the phrase before the '<', back to the previous ':',
 * ',' or ';' or the start of the line, skipping over quoted strings,
 * with name.
 */
static void
rename_phrase(size_t at, const char *name)
{
	char	*tail;
	size_t	 lt, end, start, taillen;

	if (at == 0 || obuf[at - 1] != '<')
		return;
	lt = at - 1;
	for (end = lt; end > 0 && (obuf[end - 1] == ' ' ||
	    obuf[end - 1] == '\t'); end--)
		continue;
	for (start = end; start > 0; start--) {
		if (obuf[start - 1] == '"') {
			for (start--; start > 0 && !(obuf[start - 1] == '"' &&
			    (start < 2 || obuf[start - 2] != '\\')); start--)
				continue;
			if (start == 0)
				return;	/* unbalanced: leave it */
			continue;
		}
		if (strchr(":,;<>", obuf[start - 1]) != NULL)
			break;
	}
	while (start < end && (obuf[start] == ' ' || obuf[start] == '\t'))
		start++;
	if (start == end)
		return;

	taillen = olen - end;
	if ((tail = malloc(taillen)) == NULL)
		err(1, NULL);
	memcpy(tail, obuf + end, taillen);
	olen = start;
	emits(name);
	emit(tail, taillen);
	free(tail);
}

/*
 * With -n, replace a comment holding a display name just after an
 * address, as in bob@example-corp.nl (Bob Smith). Returns how much of
 * s it used.
 */
static size_t
rename_comment(const char *s, size_t len, const char *name)
{
	size_t	 i, j;

	for (i = 0; i < len && (s[i] == ' ' || s[i] == '\t'); i++)
		continue;
	if (i == len || s[i] != '(')
		return 0;
	for (j = i + 1; j < len && s[j] != ')' && s[j] != '('; j++)
		continue;
	if (j == len || s[j] != ')')
		return 0;
	emit(s, i);
	emitc('(');
	emits(name);
	emitc(')');
	return j + 1;
}

/*
 * Write the replacement for an address. Returns 1 and puts its display
 * name in name if it was replaced, 0 if it was kept.
 */
static int
doaddress(const char *l, size_t llen, const char *d, size_t dlen,
    char *name, size_t namesize)
{
	char	 local[LOCAL_MAX + 1], domain[DOMAIN_MAX + 1];
	char	 addr[LOCAL_MAX + 1 + DOMAIN_MAX + 1];
	char	 pdomain[NAME_MAX_], out[NAME_MAX_];

	memcpy(local, l, llen);
	local[llen] = '\0';
	memcpy(domain, d, dlen);
	domain[dlen] = '\0';
	lower(domain);
	snprintf(addr, sizeof(addr), "%s@%s", local, domain);
	lower(addr);
	if (!cflag)
		lower(local);

	if (suffixin(domain, 0) || suffixin(domain, 1) ||
	    lookup(kept, addr) != NULL) {
		emit(l, llen);
		emitc('@');
		emit(d, dlen);
		return 0;
	}
	mapdomain(domain, pdomain, sizeof(pdomain));
	maplocal(local, domain, pdomain, out, sizeof(out));
	emits(out);
	displayname(out, name, namesize);
	return 1;
}

static void
dobare(const char *d, size_t dlen)
{
	char	 domain[DOMAIN_MAX + 1], out[NAME_MAX_];

	memcpy(domain, d, dlen);
	domain[dlen] = '\0';
	lower(domain);
	if (suffixin(domain, 0) || suffixin(domain, 1)) {
		emit(d, dlen);
		return;
	}
	mapdomain(domain, out, sizeof(out));
	emits(out);
}

/*
 * IP addresses, with -i, by Crypto-PAn, as described in J. Xu, J. Fan,
 * M. H. Ammar and S. B. Moon, "Prefix-Preserving IP Address
 * Anonymization: Measurement-based Security Evaluation and a New
 * Cryptography-based Scheme", ICNP 2002. This is a clean-room
 * implementation written from the paper alone, and is not derived
 * from any other implementation; see README.md.
 *
 * Bit i of the output is bit i of the input exclusive-ored with the
 * first bit of AES of a block holding the first i input bits followed
 * by a secret pad, so two addresses that share their first n bits come
 * out sharing exactly their first n bits. The AES key and the pads are
 * derived from the tui key, so there is still only one secret.
 */
static void
ipinit(void)
{
	unsigned char	 md[32];

	mac('a', "", "", md);
	if ((aes = EVP_CIPHER_CTX_new()) == NULL ||
	    EVP_EncryptInit_ex(aes, EVP_aes_128_ecb(), NULL, md, NULL) != 1 ||
	    EVP_CIPHER_CTX_set_padding(aes, 0) != 1)
		errx(1, "AES setup failed");
	mac('p', "", "", md);
	aesblock(md, pad4);
	mac('q', "", "", md);
	aesblock(md, pad6);
}

static void
aesblock(const unsigned char in[16], unsigned char out[16])
{
	int	 len;

	if (EVP_EncryptUpdate(aes, out, &len, in, 16) != 1 || len != 16)
		errx(1, "AES failed");
}

static void
cryptopan(unsigned char *addr, size_t n, const unsigned char pad[16])
{
	unsigned char	 in[16], out[16], res[16];
	size_t		 p, nb, nr;

	memcpy(res, addr, n);
	for (p = 0; p < n * 8; p++) {
		nb = p / 8;
		nr = p % 8;
		memcpy(in, pad, 16);
		memcpy(in, addr, nb);
		if (nr != 0)
			in[nb] = (addr[nb] & (0xff00 >> nr)) |
			    (pad[nb] & (0xff >> nr));
		aesblock(in, out);
		if (out[0] & 0x80)
			res[nb] ^= 0x80 >> nr;
	}
	memcpy(addr, res, n);
}

/*
 * Addresses that identify nobody in particular, and are left alone:
 * RFC 6890's special-purpose ranges. 198.18.0.0/15 (RFC 2544) was
 * missing until Lumo's review pointed it out, December 2026.
 */
static int
special4(const unsigned char *a)
{
	return a[0] == 0 || a[0] == 10 || a[0] == 127 ||
	    (a[0] & 0xf0) == 224 ||			/* multicast, 224/4 */
	    (a[0] & 0xf0) == 240 ||			/* reserved, 240/4 */
	    (a[0] == 198 && (a[1] & 0xfe) == 18) ||	/* benchmarking */
	    (a[0] == 100 && (a[1] & 0xc0) == 64) ||
	    (a[0] == 169 && a[1] == 254) ||
	    (a[0] == 172 && (a[1] & 0xf0) == 16) ||
	    (a[0] == 192 && a[1] == 168) ||
	    (a[0] == 192 && a[1] == 0 && (a[2] == 0 || a[2] == 2)) ||
	    (a[0] == 198 && a[1] == 51 && a[2] == 100) ||
	    (a[0] == 203 && a[1] == 0 && a[2] == 113);
}

static int
special6(const unsigned char *a)
{
	static const unsigned char	 zero[16];
	static const unsigned char	 mapped[12] = {
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff
	};

	return memcmp(a, zero, 15) == 0 ||		/* :: and ::1 */
	    memcmp(a, mapped, 12) == 0 ||		/* ::ffff:0:0/96 */
	    (a[0] == 0xfe && (a[1] & 0xc0) == 0x80) ||	/* fe80::/10 */
	    (a[0] & 0xfe) == 0xfc ||			/* fc00::/7 */
	    a[0] == 0xff ||				/* ff00::/8 */
	    (a[0] == 0x20 && a[1] == 0x01 && a[2] == 0x0d &&
	    a[3] == 0xb8);				/* 2001:db8::/32 */
}

/*
 * Parse a dotted quad strictly: four parts of one to three digits, at
 * most 255, and no leading zeros, which some parsers read as octal.
 */
static int
parse4(const char *s, size_t len, unsigned char a[4])
{
	size_t	 i = 0, start;
	int	 part, v;

	for (part = 0; part < 4; part++) {
		if (part > 0) {
			if (i >= len || s[i] != '.')
				return 0;
			i++;
		}
		start = i;
		v = 0;
		while (i < len && i - start < 4 && isdigit((unsigned char)s[i]))
			v = v * 10 + (s[i++] - '0');
		if (i == start || i - start > 3 || v > 255 ||
		    (s[start] == '0' && i - start > 1))
			return 0;
		a[part] = v;
	}
	return i == len;
}

static void
doip(int af, const char *s, size_t len, unsigned char *a)
{
	char	 buf[INET6_ADDRSTRLEN];

	if (inet_ntop(af, a, buf, sizeof(buf)) == NULL)
		err(1, "inet_ntop");
	if ((af == AF_INET ? special4(a) : special6(a)) ||
	    lookup(kept, buf) != NULL) {
		emit(s, len);
		return;
	}
	cryptopan(a, af == AF_INET ? 4 : 16, af == AF_INET ? pad4 : pad6);
	if (inet_ntop(af, a, buf, sizeof(buf)) == NULL)
		err(1, "inet_ntop");
	emits(buf);
}

/*
 * Whether s[i] follows a tag that ends in a colon and comes before an
 * IPv6 address: "IPv6:" in an address literal, "ip6:" in SPF.
 */
static int
ip6tag(const char *s, size_t i)
{
	size_t	 n;

	if (i >= 5 && strncasecmp(s + i - 5, "ipv6:", 5) == 0)
		n = 5;
	else if (i >= 4 && strncasecmp(s + i - 4, "ip6:", 4) == 0)
		n = 4;
	else
		return 0;
	return i == n || !isalnum((unsigned char)s[i - n - 1]);
}

/*
 * The length of the IPv6 address at s[i], left in a, or 0 if there is
 * none.
 */
static size_t
parse6(const char *s, size_t len, size_t i, unsigned char *a)
{
	char	 buf[INET6_ADDRSTRLEN];
	size_t	 j, k, n;
	int	 colon = 0;

	if (i > 0 && (isalnum((unsigned char)s[i - 1]) ||
	    strchr(":.", s[i - 1]) != NULL) && !ip6tag(s, i))
		return 0;
	for (j = i; j < len && (isxdigit((unsigned char)s[j]) ||
	    s[j] == ':' || s[j] == '.'); j++)
		colon |= s[j] == ':';
	while (j > i && s[j - 1] == '.')
		j--;
	if (j - i >= 2 && s[j - 1] == ':' && s[j - 2] != ':')
		j--;
	n = j - i;
	if (!colon)
		return 0;
	if (n < sizeof(buf) && (j == len ||
	    (!isalnum((unsigned char)s[j]) && s[j] != '_'))) {
		memcpy(buf, s + i, n);
		buf[n] = '\0';
		if (inet_pton(AF_INET6, buf, a) == 1)
			return n;
	}
	/* Or all but a port after a dot, as tcpdump(8) writes it. */
	for (k = j; k > i && s[k - 1] != '.'; k--)
		continue;
	if (k == i || (n = k - 1 - i) >= sizeof(buf))
		return 0;
	memcpy(buf, s + i, n);
	buf[n] = '\0';
	return inet_pton(AF_INET6, buf, a) == 1 ? n : 0;
}

/*
 * With -i, is there an IPv6 address at s[i]? If so, write its
 * replacement and return its length; otherwise return 0.
 */
static size_t
doip6(const char *s, size_t len, size_t i)
{
	unsigned char	 a[16];
	size_t		 n;

	if ((n = parse6(s, len, i, a)) > 0)
		doip(AF_INET6, s + i, n, a);
	return n;
}

/*
 * With -W, write a run, replacing any of the listed words in it. A word
 * is a maximal stretch of letters and digits, so "weka" is found in
 * "weka-rsa" and "weka_ed25519" but not in "wekas". Each becomes a noun
 * chosen by the HMAC of the word.
 */
static void
emitwords(const char *s, size_t len)
{
	char		 word[NAME_MAX_], pseudo[NAME_MAX_ + 8], out[NAME_MAX_];
	unsigned char	 md[32];
	size_t		 i = 0, j;

	if (!wflag) {
		emit(s, len);
		return;
	}
	while (i < len) {
		if (!isalnum((unsigned char)s[i])) {
			emitc(s[i++]);
			continue;
		}
		for (j = i; j < len && isalnum((unsigned char)s[j]); j++)
			continue;
		if (j - i >= sizeof(word)) {
			emit(s + i, j - i);
			i = j;
			continue;
		}
		memcpy(word, s + i, j - i);
		word[j - i] = '\0';
		lower(word);
		if (lookup(words, word) == NULL) {
			emit(s + i, j - i);
			i = j;
			continue;
		}
		mac('w', word, "", md);
		snprintf(out, sizeof(out), "%s", nouns[be64(md) % nnouns]);
		snprintf(pseudo, sizeof(pseudo), "word:%s", out);
		if (claim(pseudo, word) == -1) {
			warnx("pseudonym collision at %s; adding a suffix", out);
			snprintf(out, sizeof(out), "%s%02x%02x%02x%02x",
			    nouns[be64(md) % nnouns], md[24], md[25], md[26],
			    md[27]);
			snprintf(pseudo, sizeof(pseudo), "word:%s", out);
			if (claim(pseudo, word) == -1)
				errx(1, "pseudonym collision at %s", out);
		}
		emits(out);
		i = j;
	}
}

/*
 * The length of the IPv4 address that s is, left in a, less a port after
 * a fifth dot, as tcpdump(8) writes it; otherwise 0.
 */
static size_t
quad(const char *s, size_t len, unsigned char a[4])
{
	size_t	 i = len;
	int	 port = 0, unit = 1;

	if (parse4(s, len, a))
		return len;
	for (; i > 0 && len - i < 5 && isdigit((unsigned char)s[i - 1]);
	    i--) {
		port += (s[i - 1] - '0') * unit;
		unit *= 10;
	}
	if (i == len || i == 0 || s[i - 1] != '.' || port > 65535)
		return 0;
	return parse4(s, i - 1, a) ? i - 1 : 0;
}

/*
 * With -i, write a piece in which IPv4 addresses are joined to other
 * text by '-' or '_', as in a range, replacing them. Returns 0, having
 * written nothing, if there are none.
 */
static int
dojoined(const char *s, size_t len)
{
	unsigned char	 a4[4];
	size_t		 i, j, n;
	int		 found = 0, write;

	for (write = 0; write < 2; write++) {
		for (i = 0; i < len; i = j + 1) {
			for (j = i; j < len && s[j] != '-' && s[j] != '_'; j++)
				continue;
			if ((n = quad(s + i, j - i, a4)) > 0) {
				found = 1;
				if (write) {
					doip(AF_INET, s + i, n, a4);
					emit(s + i + n, j - i - n);
				}
			} else if (write)
				emitwords(s + i, j - i);
			if (write && j < len)
				emitc(s[j]);
		}
		if (!found)
			return 0;
	}
	return 1;
}

/*
 * Part of a run with no "..", ".-" or "-." in it: with -i, replace IPv4
 * addresses in it, and with -d a domain name. Write the rest, less any
 * words listed with -W.
 */
static void
dosegment(const char *s, size_t len)
{
	unsigned char	 a4[4];
	size_t		 start, end, n;

	if (iflag && (n = quad(s, len, a4)) > 0) {
		doip(AF_INET, s, n, a4);
		emit(s + n, len - n);
		return;
	}
	if (dflag && (end = domainend(s, len, 1, &start)) > 0) {
		if (!iflag || !dojoined(s, start))
			emitwords(s, start);
		dobare(s + start, end - start);
		s += end;
		len -= end;
	}
	if (!iflag || !dojoined(s, len))
		emitwords(s, len);
}

/*
 * A piece of a run. A dot next to another dot or a hyphen is not in a
 * name or an IP address, so it divides the piece into segments.
 */
static void
dopiece(const char *s, size_t len)
{
	size_t	 i = 0, j;

	if (!dflag && !iflag) {
		emitwords(s, len);
		return;
	}
	while (i < len) {
		if (s[i] == '.') {
			emitc(s[i++]);
			continue;
		}
		for (j = i; j < len; j++)
			if (s[j] == '.' && (j + 1 == len || s[j - 1] == '-' ||
			    s[j + 1] == '.' || s[j + 1] == '-'))
				break;
		dosegment(s + i, j - i);
		i = j;
	}
}

/*
 * A run of local-part characters not followed by an address. The ones
 * that cannot be in a name or an IP address divide it into pieces, as
 * in "d=example.com" and "client-ip=192.0.2.1".
 */
static void
dorun(const char *s, size_t len)
{
	size_t	 i, j;

	for (i = 0; i < len; i = j + 1) {
		for (j = i; j < len && strchr("=%", s[j]) == NULL; j++)
			continue;
		dopiece(s + i, j - i);
		if (j < len)
			emitc(s[j]);
	}
}

static void
doline(const char *s, size_t len)
{
	char		 name[NAME_MAX_];
	unsigned char	 a6[16];
	size_t		 i = 0, j, a, dlen, at, start;
	int		 header = nflag && isheader(s, len);

	olen = 0;
	while (i < len) {
		if (iflag && (isxdigit((unsigned char)s[i]) || s[i] == ':') &&
		    (dlen = doip6(s, len, i)) > 0) {
			i += dlen;
			continue;
		}
		if (!islocalc((unsigned char)s[i])) {
			emitc(s[i++]);
			continue;
		}
		/* An IPv6 address starts afresh after "=", as after "-". */
		for (j = i; j < len && islocalc((unsigned char)s[j]); j++)
			if (iflag && j > i && strchr("=%-_", s[j - 1]) !=
			    NULL && parse6(s, len, j, a6) > 0)
				break;
		if (j < len && s[j] == '@') {
			/*
			 * The local part, less an ellipsis before it and what
			 * comes before that. It may break RFC 5321's rules,
			 * as some real ones do.
			 */
			for (a = j; a > i && !(a - i >= 3 &&
			    strncmp(s + a - 3, "...", 3) == 0); a--)
				continue;
			while (a < j && s[a] == '.')
				a++;
			dlen = domainend(s + j + 1, len - j - 1, 0, &start);
			if (dlen > 0 && start == 0 && a < j) {
				dorun(s + i, a - i);
				/* Too long to be true: no more of it than fits. */
				if (j - a > LOCAL_MAX)
					a = j - LOCAL_MAX;
				at = olen;
				if (doaddress(s + a, j - a, s + j + 1, dlen,
				    name, sizeof(name)) && header) {
					rename_phrase(at, name);
					i = j + 1 + dlen;
					i += rename_comment(s + i, len - i, name);
				} else
					i = j + 1 + dlen;
				continue;
			}
		}
		dorun(s + i, j - i);
		i = j;
	}
	if (olen > 0 && fwrite(obuf, 1, olen, stdout) != olen)
		err(1, "stdout");
}

static void
dofile(FILE *fp, const char *path)
{
	char	*line = NULL;
	size_t	 linesize = 0;
	ssize_t	 linelen;

	/*
	 * Each file starts afresh: an indented first line is not a
	 * continuation of the last header field of the file before.
	 * Lumo (Proton's AI assistant) found this in a review for Joe
	 * Abley in December 2026.
	 */
	inaddr = 0;
	while ((linelen = getline(&line, &linesize, fp)) != -1)
		doline(line, linelen);
	free(line);
	if (ferror(fp))
		err(1, "%s", path);
}
