/*	$NetBSD: npf_var.c,v 1.3.2.1 2012/06/26 00:07:20 riz Exp $	*/

/*-
 * Copyright (c) 2011-2012 The NetBSD Foundation, Inc.
 * All rights reserved.
 *
 * This code is derived from software contributed to The NetBSD Foundation
 * by Christos Zoulas.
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

#include <err.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ncap.h"

struct ncapvar {
	char 	*v_name;
	u_int 	v_tid;
	struct ncapvar *v_next;
};
typedef struct ncapvar ncapvar_t;

static ncapvar_t *var_list = NULL;

#ifdef notyet

static size_t var_num = 0;

ncapvar_t *ncapvar_create(const char *, u_int);
ncapvar_t *ncapvar_lookup(const char *);
void ncapvar_destroy(ncapvar_t *);

ncapvar_t *
ncapvar_create(const char *name, u_int tid)
{
	ncapvar_t *vp = zalloc(sizeof(*vp));
	vp->v_name = strdup(name);
	vp->v_tid = tid;
	var_num++;
	return (vp);
}

ncapvar_t *
ncapvar_lookup(const char *name)
{
	ncapvar_t *it;

    for (it = var_list; it != NULL; it = it->v_next) {
        if (strcmp(it->v_name, name) == 0) {
            return it;
        }
    }
    return (NULL);
}

void
ncapvar_destroy(ncapvar_t *vp)
{
    free(vp->v_name);
    free(vp);
    var_num--;
}
#endif /* notyet */

int
ncapvar_register(const char *name, u_int tid)
{
	ncapvar_t *vp;

	for (vp = var_list; vp != NULL; vp = vp->v_next) {
		if (strcmp(vp->v_name, name) == 0) {
			if (vp->v_tid == tid) {
				return (0);
			}
			return (EEXIST);
		}
	}

	vp = zalloc(*vp);
	vp->v_name = strdup(name);
	if (vp->v_name == NULL) {
		free(vp);
		return (ENOMEM);
	}
	vp->v_tid = tid;
    vp->v_next = var_list;
    var_list = vp;
    return (0);
}

void
ncapvar_unregister(const char *name)
{
	ncapvar_t *vp, *vpp;

	if (name == NULL) {
		return;
	}
	for (vpp = &var_list; (vp = *vpp) != NULL; vpp = &vp->v_next) {
		if (strcmp(vp->v_name, name) == 0) {
			*vpp = vp->v_next;
			free(vp->v_name);
			free(vp);
			return;
		}
	}
}

bool
ncapvar_lookup_id(const char *name, u_int *tid_out)
{
	ncapvar_t *vp;

	if (name == NULL) {
		return (false);
	}

	for (vp = var_list; vp != NULL; vp = vp->v_next) {
		if (strcmp(vp->v_name, name) == 0) {
			if (tid_out != NULL) {
				*tid_out = vp->v_tid;
			}
			return (true);
		}
	}
	return (false);
}

void
ncapvar_flush(void)
{
	ncapvar_t *cur, *next;

	for (cur = var_list; cur != NULL; cur = next) {
		next = cur->v_next;
		free(cur->v_name);
		free(cur);
	}
	var_list = NULL;
}
