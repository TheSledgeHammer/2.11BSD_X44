/*	$NetBSD: npfctl.c,v 1.10.2.6 2012/10/01 20:05:57 riz Exp $	*/

/*-
 * Copyright (c) 2009-2012 The NetBSD Foundation, Inc.
 * All rights reserved.
 *
 * This material is based upon work partially supported by The
 * NetBSD Foundation under a contract with Mindaugas Rasiukevicius.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE NETBSD FOUNDATION, INC. AND CONTRIBUTORS
 * ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
 * TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE FOUNDATION OR CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#include <sys/cdefs.h>
__RCSID("$NetBSD: npfctl.c,v 1.10.2.6 2012/10/01 20:05:57 riz Exp $");

#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <net/bpf.h>

#include <net/nbpf/nbpf.h>
#include <net/nbpf/nbpfdesc.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <err.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

#include "ncap.h"

void *
zalloc(size_t sz)
{
	void *p = malloc(sz);

	if (p == NULL) {
		err(EXIT_FAILURE, "zalloc");
	}
	memset(p, 0, sz);
	return p;
}

void *
xrealloc(void *ptr, size_t size)
{
	void *p = realloc(ptr, size);

	if (p == NULL) {
		err(EXIT_FAILURE, "xrealloc");
	}
	return p;
}

char *
ncap_strerror(int errnum)
{
	return (strerror(errnum));
}

void
ncap_build_table(ncap_t *n, const char *path, const char *desc)
{
	if (ncap_table_load_config(n, path) < 0) {
		errx(EXIT_FAILURE, "%s", n->errbuf);
	}

	if (ncap_ncode_compile(n, desc) < 0) {
		errx(EXIT_FAILURE, "%s", n->errbuf);
	}
}


ncap_build(ncap_t *n, const char *path, const char *desc)
{
	ncap_t n;

	if (ncap_table_load_config(&n, path) < 0) {

	}

	if (ncap_compile(&n, "tcp and src table blocklist and dst port 22") < 0)
		errx(EXIT_FAILURE, "%s", n.errbuf);

	if (ncap_setfilter(&n) < 0)
		errx(EXIT_FAILURE, "%s", n.errbuf);

	ncap_freecode(&n);

	if (bpf_ncap_enable(&n) < 0)
		errx(EXIT_FAILURE, "%s", n.errbuf);
}
