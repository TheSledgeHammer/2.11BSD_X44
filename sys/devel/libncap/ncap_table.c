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
 *	@(#)ncap_table.c 1.0 	18/11/26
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

int
ncap_nbpf_enable(ncap_t *n)
{
	int error;

	error = ioctl(n->fd, BIOCSTARTNBPF, 1);
    if (error < 0) {
    	(void)snprintf(n->errbuf, NCAP_ERRBUF_SIZE, "BIOCSTARTNBPF: %s", strerror(errno));
        return (error);
    }
    return (0);
}

int
ncap_nbpf_disable(ncap_t *n)
{
	int error;

	error = ioctl(n->fd, BIOCSTOPNBPF, 0);
    if (error < 0) {
    	(void)snprintf(n->errbuf, NCAP_ERRBUF_SIZE, "BIOCSTOPNBPF: %s", strerror(errno));
        return (error);
    }
    return (0);
}

static int
ncap_table_set(ncap_t *n, ncap_table_t *t, nbpf_ioctl_table_t *nct)
{
    int error;

    nct->nct_tid = t->tid;
    nct->nct_type = t->type;
    nct->nct_alen = t->alen;
    nct->nct_addr = t->addr;
    nct->nct_mask = t->mask;
    error = ioctl(n->fd, BIOCSETTBLIO, (caddr_t)nct);
    if (error < 0) {
    	(void)snprintf(n->errbuf, NCAP_ERRBUF_SIZE, "BIOCSETTBLIO: %s", strerror(errno));
        return (error);
    }
    return (0);
}

static int
ncap_table_get(ncap_t *n, ncap_table_t *t, nbpf_ioctl_table_t *nct)
{
    int error;

    error = ioctl(n->fd, BIOCGETTBLIO, (caddr_t)nct);
    if (error < 0) {
    	(void)snprintf(n->errbuf, NCAP_ERRBUF_SIZE, "BIOCGETTBLIO: %s", strerror(errno));
        return (error);
    }
    t->tid = nct->nct_tid;
    t->type = nct->nct_type;
    t->alen = nct->nct_alen;
    t->addr = nct->nct_addr;
    t->mask = nct->nct_mask;
    return (0);
}

static int
ncap_table_cntl(ncap_t *n, nbpf_ioctl_table_t *nct)
{
    int error;

    error = ioctl(n->fd, BIOCTBLCNTL, (caddr_t)nct);
    if (error < 0) {
    	(void)snprintf(n->errbuf, NCAP_ERRBUF_SIZE, "BIOCTBLCNTL: %s", strerror(errno));
        return (error);
    }
    return (0);
}

static int
ncap_table_cmds(ncap_t *n, ncap_table_t *t, nbpf_ioctl_table_t *nct, int cmd)
{
	int error;

	t->cmd = cmd;
    error = ncap_table_get(n, t, nct);
    if (error != 0) {
    	if (t->cmd == NBPF_CMD_TABLE_LOOKUP) {
    		return (error);
    	}
    	memset(nct, 0, sizeof(nbpf_ioctl_table_t));
    }

    nct->nct_cmd = t->cmd;
	switch (t->cmd) {
	case NBPF_CMD_TABLE_LOOKUP:
		if ((nct->nct_tid == t->tid)) {
			if ((nct->nct_type == t->type)) {
				if ((t->alen == 0) || (t->addr == 0)
						|| (nct->nct_alen != t->alen)
						|| (nct->nct_addr != t->addr)) {
					error = EINVAL;
					break;
				}
			} else {
				error = EINVAL;
				break;
			}
			error = 0;
		} else {
			error = EINVAL;
		}
		break;
	case NBPF_CMD_TABLE_ADD:
		/* FALLTHROUGH */
	case NBPF_CMD_TABLE_REMOVE:
		/* FALLTHROUGH */
	case NBPF_CMD_TABLE_CREATE:
		/* FALLTHROUGH */
	case NBPF_CMD_TABLE_DESTROY:
		error = ncap_table_set(n, t, nct);
		break;
	default:
		error = EINVAL;
		break;
	}
	return (error);
}

int
ncap_table_lookup(ncap_t *n, ncap_table_t *t)
{
    nbpf_ioctl_table_t nct;
    int error;

    error = ncap_table_cmds(n, t, &nct, NBPF_CMD_TABLE_LOOKUP);
    if (error != 0) {
        return (error);
    }
    return (ncap_table_cntl(n, &nct));
}

int
ncap_table_add(ncap_t *n, ncap_table_t *t)
{
    nbpf_ioctl_table_t nct;
    int error;

    error = ncap_table_cmds(n, t, &nct, NBPF_CMD_TABLE_ADD);
    if (error != 0) {
        return (error);
    }
    return (ncap_table_cntl(n, &nct));
}

int
ncap_table_remove(ncap_t *n, ncap_table_t *t)
{
    nbpf_ioctl_table_t nct;
    int error;

    error = ncap_table_cmds(n, t, &nct, NBPF_CMD_TABLE_REMOVE);
    if (error != 0) {
        return (error);
    }
    return (ncap_table_cntl(n, &nct));
}

int
ncap_table_create(ncap_t *n, ncap_table_t *t)
{
    nbpf_ioctl_table_t nct;
    int error;

    error = ncap_table_cmds(n, t, &nct, NBPF_CMD_TABLE_CREATE);
    if (error != 0) {
        return (error);
    }
    return (ncap_table_cntl(n, &nct));
}

int
ncap_table_destroy(ncap_t *n, ncap_table_t *t)
{
    nbpf_ioctl_table_t nct;
    int error;

    error = ncap_table_cmds(n, t, &nct, NBPF_CMD_TABLE_DESTROY);
    if (error != 0) {
        return (error);
    }
    return (ncap_table_cntl(n, &nct));
}

int
ncap_table_add_entry(ncap_table_t *t, int alen, const nbpf_addr_t *addr, const nbpf_netmask_t mask)
{
	if (t != NULL) {
		t->alen = alen;
		t->addr = addr;
		t->mask = mask;
		return (0);
	}
	return (EINVAL);
}

bool
ncap_table_exists(ncap_t *n, ncap_table_t *t, u_int tid)
{
	int error;

	if (t != NULL) {
		error = ncap_table_lookup(n, t);
		if ((error == 0) && (t->tid == tid)) {
			return (true);
		}
	}
	return (false);
}


int
ncap_setfilter(ncap_t *n)
{
	int error;

	if (n == NULL || n->ncode.nbf_insns == NULL || n->ncode.nbf_len == 0) {
		if (n != NULL) {
			(void)snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
			    "ncap_setfilter: empty n-code program");
		}
		errno = EINVAL;
		return (-1);
	}

	error = ioctl(n->fd, BIOCSETNBPF, (caddr_t)&n->ncode);
	if (error < 0) {
		(void)snprintf(n->errbuf, NCAP_ERRBUF_SIZE,
		    "BIOCSETNBPF: %s", ncap_strerror(errno));
		return (error);
	}
	return (0);
}

void
ncap_freecode(ncap_t *n)
{
	if (n != NULL && n->ncode.nbf_insns != NULL) {
		free(n->ncode.nbf_insns);
		n->ncode.nbf_insns = NULL;
		n->ncode.nbf_len = 0;
	}
}

ncap_t *
ncap_open_live(const char *ifname, char *errbuf)
{
	ncap_t *n;
	struct ifreq ifr;
	char dev[32];
	int fd = -1;

	if (ifname == NULL || *ifname == '\0') {
		if (errbuf != NULL) {
			(void)snprintf(errbuf, NCAP_ERRBUF_SIZE,
			    "ncap_open_live: missing interface name");
		}
		errno = EINVAL;
		return (NULL);
	}

	/* Try /dev/bpf first (cloning), then fall back to /dev/bpf0..255 */
	fd = open("/dev/bpf", O_RDWR);
	if (fd < 0 && errno == ENOENT) {
		for (int i = 0; i < 256; i++) {
			(void)snprintf(dev, sizeof(dev), "/dev/bpf%d", i);
			fd = open(dev, O_RDWR);
			if (fd >= 0 || errno != EBUSY)
				break;
		}
	}
	if (fd < 0) {
		if (errbuf != NULL) {
			(void)snprintf(errbuf, NCAP_ERRBUF_SIZE,
			    "open bpf: %s", ncap_strerror(errno));
		}
		return (NULL);
	}

	/* Bind the BPF descriptor to the network interface */
	memset(&ifr, 0, sizeof(ifr));
	if (strlcpy(ifr.ifr_name, ifname, sizeof(ifr.ifr_name)) >=
	    sizeof(ifr.ifr_name)) {
		if (errbuf != NULL) {
			(void)snprintf(errbuf, NCAP_ERRBUF_SIZE,
			    "interface name '%s' too long", ifname);
		}
		(void)close(fd);
		errno = ENAMETOOLONG;
		return (NULL);
	}

	if (ioctl(fd, BIOCSETIF, (caddr_t)&ifr) < 0) {
		if (errbuf != NULL) {
			(void)snprintf(errbuf, NCAP_ERRBUF_SIZE,
			    "BIOCSETIF (%s): %s", ifname,
			    ncap_strerror(errno));
		}
		(void)close(fd);
		return (NULL);
	}

	n = zalloc(sizeof(*n));
	n->fd = fd;
	return (n);
}

void
ncap_close(ncap_t *n)
{
	if (n == NULL)
		return;

	if (n->fd >= 0) {
		(void)bpf_ncap_disable(n);
		(void)close(n->fd);
		n->fd = -1;
	}
	ncap_freecode(n);
	free(n);
}
