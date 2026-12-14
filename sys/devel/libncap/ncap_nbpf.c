/*
 * The 3-Clause BSD License:
 * Copyright (c) 2026 Martin Kelly
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. The name of the author may not be used to endorse or promote products
 *    derived from this software without specific prior written permission
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 *	@(#)ncap_nbpf.c 1.0 	18/11/26
 */

#include <sys/file.h>
#include <sys/ioctl.h>

#include <net/bpf.h>

#include <net/nbpf/nbpf.h>
#include <net/nbpf/nbpfdesc.h>

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>

#include "ncap.h"

void
ncap_close(ncap_t *n)
{
	if (n != NULL) {
		if (n->use_nbpf > 0) {
			(void)bpf_disable_nbpf(n);
		}
		ncap_close_bpf(n);
		ncap_freecode(n);
		free(n);
	}
}

ncap_t *
ncap_open_dead(void)
{
	ncap_t *n;

	n = (ncap_t *)zalloc(sizeof(*n));
	if (n == NULL) {
		return (NULL);
	}
	memset(n, 0, sizeof(*n));
	return (n);
}


int __NCAP_MAX_BUFSIZE = (4*1024*1024);

ncap_t *
ncap_open_live(const char *ifname, char *errbuf)
{
	int fd;
	struct ifreq ifr;
	u_int v;
	ncap_t *n;

	if (ifname == NULL || *ifname == '\0') {
		if (errbuf != NULL) {
			(void)snprintf(errbuf, NCAP_ERRBUF_SIZE,
			    "ncap_open_live: missing interface name");
		}
		errno = EINVAL;
		return (NULL);
	}

	n = (ncap_t *)zalloc(sizeof(*n));
	if (n == NULL) {
		(void)snprintf(errbuf, NCAP_ERRBUF_SIZE, "malloc: %s",
		    ncap_strerror(errno));
		return (NULL);
	}

	memset(n, 0, sizeof(*n));
	fd = ncap_open_bpf(n, errbuf);
	if (fd < 0) {
		if (errbuf != NULL) {
			(void)snprintf(errbuf, NCAP_ERRBUF_SIZE,
			    "open bpf: %s", ncap_strerror(errno));
		}
		return (NULL);
	}
	n->fd = fd;

	for (v = __NCAP_MAX_BUFSIZE; v != 0; v >>= 1) {
		(void)ioctl(fd, BIOCSNBLEN, (caddr_t)&v);

		/* Bind the BPF descriptor to the network interface */
		memset(&ifr, 0, sizeof(ifr));
		if (strlcpy(ifr.ifr_name, ifname, sizeof(ifr.ifr_name))
				>= sizeof(ifr.ifr_name)) {
			if (errbuf != NULL) {
				(void)snprintf(errbuf, NCAP_ERRBUF_SIZE,
				    "interface name '%s' too long", ifname);
			}
			errno = ENAMETOOLONG;
			goto bad;
		}

		if (ioctl(fd, BIOCSETIF, (caddr_t)&ifr) < 0) {
			if (errbuf != NULL) {
				(void)snprintf(errbuf, NCAP_ERRBUF_SIZE,
				    "BIOCSETIF (%s): %s", ifname,
				    ncap_strerror(errno));
			}
			goto bad;
		}
	}

	if (v == 0) {
		snprintf(errbuf, NCAP_ERRBUF_SIZE,
			 "BIOCSNBLEN: %s: No buffer size worked", ifname);
		goto bad;
	}

	if (ioctl(fd, BIOCGNBLEN, (caddr_t)&v) < 0) {
		(void)snprintf(errbuf, NCAP_ERRBUF_SIZE, "BIOCGNBLEN: %s",
		    ncap_strerror(errno));
		goto bad;
	}

	n->bufsize = v;
	n->buffer = (u_char *)zalloc(n->bufsize);
	if (n->buffer == NULL) {
		(void)snprintf(errbuf, NCAP_ERRBUF_SIZE, "malloc: %s",
				ncap_strerror(errno));
		goto bad;
	}

	if (n->use_nbpf <= 0) {
		if (bpf_enable_nbpf(n) != 0) {
			(void)snprintf(errbuf, NCAP_ERRBUF_SIZE, "nbpf could not be enabled: %s",
					ncap_strerror(errno));
			goto bad;
		}
	}

	return (n);

bad:
	(void)close(fd);
	free(n);
	return (NULL);
}

static void
ncap_freecode_nbpf(struct nbpf_program *program)
{
	program->nbf_len = 0;
	if (program->nbf_insns != NULL) {
		free((void *)program->nbf_insns);
		program->nbf_insns = NULL;
	}
}

static int
ncap_setfilter_nbpf(ncap_t *n, struct nbpf_program *fp)
{
	int error;

	if (n == NULL || fp == NULL) {
		if (n != NULL) {
			(void)snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
			    "ncap_setfilter: empty n-code program");
			ncap_freecode_nbpf(&n->ncode);
		}
		errno = EINVAL;
		return (-1);
	}

	error = ioctl(n->fd, BIOCSETNF, (caddr_t)fp);
	if (error < 0) {
		(void)snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
		    "BIOCSETNF: %s", ncap_strerror(errno));
		return (error);
	}
	return (0);
}

void
ncap_freecode(ncap_t *n)
{
	if (n != NULL) {
		ncap_freecode_nbpf(&n->ncode);
	}
}

int
ncap_setfilter(ncap_t *n)
{
	return (ncap_setfilter_nbpf(n, &n->ncode));
}

static bool
parse_table_entry(const char *str, int *alen, nbpf_addr_t *addr, nbpf_netmask_t *mask)
{
	char buf[128];
	char *slash;

	if (strlen(str) >= sizeof(buf)) {
		return (false);
	}
	strcpy(buf, str);

	memset(addr, 0, sizeof(*addr));
	slash = strchr(buf, '/');
	if (slash != NULL) {
		char *end = NULL;
		unsigned long m;

		*slash++ = '\0';
		if (!isdigit((unsigned char)*slash)) {
			return (false);
		}
		errno = 0;
		m = strtoul(slash, &end, 10);
		if (errno != 0 || *end != '\0' || m > 128) {
			return (false);
		}
		*mask = (nbpf_netmask_t)m;
	} else {
		*mask = NBPF_NO_NETMASK;
	}

	if (inet_pton(AF_INET, buf, addr) == 1) {
		if (*mask != NBPF_NO_NETMASK && *mask > 32) {
			return (false);
		}
		*alen = sizeof(struct in_addr);
		return (true);
	}
	if (inet_pton(AF_INET6, buf, addr) == 1) {
		*alen = sizeof(struct in6_addr);
		return (true);
	}
	return (false);
}

/*
 * Populate an existing kernel table from a flat IP/CIDR list file.
 * Ignores blank lines and '#' comments.
 */
int
ncap_table_load_file(ncap_t *n, ncap_table_t *t, const char *path)
{
	FILE *fp;
	char line[256];
	unsigned int lineno = 0;

	fp = fopen(path, "r");
	if (fp == NULL) {
		snprintf(n->errbuf, NCAP_ERRBUF_SIZE, "%s: %s",
		    path, ncap_strerror(errno));
		return (-1);
	}

	while (fgets(line, sizeof(line), fp) != NULL) {
		char *p = line, *end;

		lineno++;
		while (*p != '\0' && isspace((unsigned char)*p))
			p++;
		if (*p == '\0' || *p == '#')
			continue;

		/* Strip inline comments and trailing whitespace */
		end = strchr(p, '#');
		if (end != NULL)
			*end = '\0';
		end = p + strlen(p);
		while (end > p && isspace((unsigned char)end[-1]))
			*--end = '\0';

		if (!parse_table_entry(p, &t->alen, &t->addr, &t->mask)) {
			snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
			    "%s:%u: invalid address '%s'", path, lineno, p);
			fclose(fp);
			return (-1);
		}
		if (ncap_table_add(n, t) != 0) {
			fclose(fp);
			return (-1);
		}
	}

	fclose(fp);
	return (0);
}

static int
load_brace_block(ncap_t *n, ncap_table_t *tbl, FILE *fp, char *cursor, const char *path, unsigned int *lineno)
{
	char line[1024];
	bool done = false;

	while (!done) {
		char *comment, *rbrace, *tok;

		/* Strip '#' comments on the current line */
		comment = strchr(cursor, '#');
		if (comment != NULL)
			*comment = '\0';

		/* Check if '}' closes the block on this line */
		rbrace = strchr(cursor, '}');
		if (rbrace != NULL) {
			*rbrace = '\0';
			done = true;

			/* Ensure nothing unexpected trails after '}' */
			char *trail = rbrace + 1;
			while (*trail != '\0' && isspace((unsigned char)*trail))
				trail++;
			if (*trail != '\0' && *trail != '#') {
				snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
				    "%s:%u: unexpected trailing tokens after '}'",
				    path, *lineno);
				return (-1);
			}
		}

		/* Parse all comma- or whitespace-separated IP/CIDR entries */
		for (tok = strtok(cursor, ", \t\r\n"); tok != NULL;
				tok = strtok(NULL, ", \t\r\n")) {
			if (!parse_table_entry(tok, &tbl->alen, &tbl->addr, &tbl->mask)) {
				snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
						"%s:%u: invalid address '%s'", path, *lineno, tok);
				return (-1);
			}
			if (ncap_table_add(n, tbl) != 0) {
				return (-1);
			}
		}

		if (!done) {
			if (fgets(line, sizeof(line), fp) == NULL) {
				snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
				    "%s:%u: unterminated '{' block",
				    path, *lineno);
				return (-1);
			}
			(*lineno)++;
			cursor = line;
		}
	}

	return (0);
}

/*
 * Parse table definitions from a config file:
 *   table <blocklist> type tree file "/etc/blocklist"
 *   table <allowlist> type hash { 10.0.0.1, 192.168.1.0/24 }
 *   table <servers> type hash {
 *       10.0.1.10,
 *       10.0.1.11   # inline comment
 *       2001:db8::/64
 *   }
 */
int
ncap_table_load_config(ncap_t *n, const char *path)
{
	FILE *fp;
	char line[1024];
	unsigned int lineno = 0;
	u_int next_tid = 0;

	fp = fopen(path, "r");
	if (fp == NULL) {
		snprintf(n->errbuf, NCAP_ERRBUF_SIZE, "%s: %s",
		    path, ncap_strerror(errno));
		return (-1);
	}

	while (fgets(line, sizeof(line), fp) != NULL) {
		char *p = line, *end;
		char name[64];
		ncap_table_t tbl;

		lineno++;
		while (*p != '\0' && isspace((unsigned char)*p))
			p++;
		if (*p == '\0' || *p == '#') {
			continue;
		}

		/* Expect "table" keyword */
		if (strncmp(p, "table", 5) != 0 || !isspace((unsigned char)p[5])) {
			continue;
		}
		p += 5;
		while (*p != '\0' && isspace((unsigned char)*p)) {
			p++;
		}

		/* Parse <name> */
		if (*p != '<') {
			snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
					"%s:%u: expected '<table_name>'", path, lineno);
			fclose(fp);
			return (-1);
		}
		p++;
		end = strchr(p, '>');
		if (end == NULL || (size_t)(end - p) >= sizeof(name) || end == p) {
			snprintf(n->errbuf, NCAP_ERRBUF_SIZE, "%s:%u: invalid table name",
					path, lineno);
			fclose(fp);
			return (-1);
		}
		memcpy(name, p, (size_t)(end - p));
		name[end - p] = '\0';
		p = end + 1;

		/* Expect "type" */
		while (*p != '\0' && isspace((unsigned char)*p)) {
			p++;
		}
		if (strncmp(p, "type", 4) != 0 || !isspace((unsigned char)p[4])) {
			snprintf(n->errbuf, NCAP_ERRBUF_SIZE, "%s:%u: expected 'type'",
					path, lineno);
			fclose(fp);
			return (-1);
		}
		p += 4;
		while (*p != '\0' && isspace((unsigned char)*p)) {
			p++;
		}

		memset(&tbl, 0, sizeof(tbl));
		if (strncmp(p, "tree", 4) == 0 && isspace((unsigned char)p[4])) {
			tbl.type = NBPF_TABLE_TREE;
			p += 4;
		} else if (strncmp(p, "hash", 4) == 0 && isspace((unsigned char)p[4])) {
			tbl.type = NBPF_TABLE_HASH;
			p += 4;
		} else if (strncmp(p, "lpm", 3) == 0 && isspace((unsigned char)p[3])) {
			tbl.type = NBPF_TABLE_LPM;
			p += 3;
		} else {
			snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
					"%s:%u: unknown table type (expected 'tree', 'hash' or 'lpm')",
					path, lineno);
			fclose(fp);
			return (-1);
		}

		if (ncapvar_lookup_id(name, NULL)) {
			snprintf(n->errbuf, NCAP_ERRBUF_SIZE, "%s:%u: duplicate table '%s'",
					path, lineno, name);
			fclose(fp);
			return (-1);
		}

		tbl.tid = next_tid++;
		if (ncap_table_create(n, &tbl) != 0) {
			fclose(fp);
			return (-1);
		}
		if (ncapvar_register(name, tbl.tid) != 0) {
			snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
					"%s:%u: failed to register table '%s'", path, lineno,
					name);
			fclose(fp);
			return (-1);
		}

		while (*p != '\0' && isspace((unsigned char)*p)) {
			p++;
		}

		/* Allow '{' on the next line if the header ends with a comment or newline */
		if (*p == '\0' || *p == '#') {
			if (fgets(line, sizeof(line), fp) == NULL) {
				snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
						"%s:%u: expected 'file' or '{'", path, lineno);
				fclose(fp);
				return (-1);
			}
			lineno++;
			p = line;
			while (*p != '\0' && isspace((unsigned char)*p)) {
				p++;
			}
		}

		/* Source: file "/path/to/list" OR single/multi-line { ... } */
		if (strncmp(p, "file", 4) == 0 && isspace((unsigned char)p[4])) {
			char fpath[256];

			p += 4;
			while (*p != '\0' && isspace((unsigned char)*p)) {
				p++;
			}
			if (*p != '"') {
				snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
						"%s:%u: expected '\"' after 'file'", path, lineno);
				fclose(fp);
				return (-1);
			}
			p++;
			end = strchr(p, '"');
			if (end == NULL || (size_t)(end - p) >= sizeof(fpath)) {
				snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
						"%s:%u: unterminated file path", path, lineno);
				fclose(fp);
				return (-1);
			}
			memcpy(fpath, p, (size_t)(end - p));
			fpath[end - p] = '\0';

			if (ncap_table_load_file(n, &tbl, fpath) != 0) {
				fclose(fp);
				return (-1);
			}
		} else if (*p == '{') {
			if (load_brace_block(n, &tbl, fp, p + 1, path, &lineno) != 0) {
				fclose(fp);
				return (-1);
			}
		} else {
			snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
					"%s:%u: expected 'file' or '{'", path, lineno);
			fclose(fp);
			return (-1);
		}
	}

	fclose(fp);
	return (0);
}
