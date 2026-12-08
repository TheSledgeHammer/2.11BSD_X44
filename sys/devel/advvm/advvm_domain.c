/*
 * The 3-Clause BSD License:
 * Copyright (c) 2020, 2026 Martin Kelly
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
 *	@(#)advvm_domain.c 1.0 	20/02/21
 */

#include <sys/extent.h>
#include <sys/tree.h>
#include <sys/null.h>

#include <sys/malloc.h>
#include <devel/advvm/advvm_var.h>
#include <devel/advvm/advvm_domain.h>

struct advdomain_list domain_list[MAXDOMAIN];
static struct simplelock domain_list_lock;

void
advvm_domain_subsystem_init(void)
{
	int i;

	simple_lock_init(&domain_list_lock, "advvm_domlist");
	for (i = 0; i < MAXDOMAIN; i++) {
		TAILQ_INIT(&domain_list[i]);
	}
}

void
advvm_domain_init(advvm_domain_t *adom)
{
	TAILQ_INIT(&adom->dom_volumes);
	TAILQ_INIT(&adom->dom_filesets);
	TAILQ_INIT(&adom->dom_vdisks);
	adom->dom_log = NULL;
	adom->dom_storage = NULL;
	adom->dom_cluster_bytes = 4096;
	simple_lock_init(&adom->dom_lock, "advvm_domain_lock");
}

uint32_t
advvm_domain_hash(const char *name, uint32_t id)
{
	Fnv32_t h = fnv_32_str(name, FNV1_32_INIT);
	h = fnv_32_buf(&id, sizeof(id), h);
	return (h % MAXDOMAIN);
}

void
advvm_domain_create(advvm_domain_t *adom, const char *name, uint32_t id,
    u_long start, u_long end, int flags)
{
	advvm_domain_init(adom);
	snprintf(adom->dom_name, sizeof(adom->dom_name), "%s_domain", name);
	adom->dom_id = id;
	adom->dom_start = start;
	adom->dom_end = end;
	adom->dom_size = (end >= start) ? (end - start) : 0;
	adom->dom_flags = flags;
	adom->dom_refcnt = 0;
}

advvm_domain_t *
advvm_domain_find(const char *name, uint32_t id)
{
	struct advdomain_list *bucket;
	advvm_domain_t *adom;

	bucket = &domain_list[advvm_domain_hash(name, id)];
	simple_lock(&domain_list_lock);
	TAILQ_FOREACH(adom, bucket, dom_entries) {
		if (adom->dom_id == id && strcmp(adom->dom_name, name) == 0) {
			simple_unlock(&domain_list_lock);
			return (adom);
		}
	}
	simple_unlock(&domain_list_lock);
	return (NULL);
}

void
advvm_domain_insert(advvm_domain_t *adom)
{
	struct advdomain_list *bucket;

	if (adom == NULL) {
		return;
	}

	bucket = &domain_list[advvm_domain_hash(adom->dom_name, adom->dom_id)];
	simple_lock(&domain_list_lock);
	TAILQ_INSERT_HEAD(bucket, adom, dom_entries);
	adom->dom_refcnt++;
	simple_unlock(&domain_list_lock);
}

void
advvm_domain_remove(const char *name, uint32_t id)
{
	struct advdomain_list *bucket;
	advvm_domain_t *adom, *next;

	bucket = &domain_list[advvm_domain_hash(name, id)];
	simple_lock(&domain_list_lock);
	for (adom = TAILQ_FIRST(bucket); adom != NULL; adom = next) {
		next = TAILQ_NEXT(adom, dom_entries);
		if (adom->dom_id == id && strcmp(adom->dom_name, name) == 0) {
			TAILQ_REMOVE(bucket, adom, dom_entries);
			adom->dom_refcnt--;
			simple_unlock(&domain_list_lock);
			advvm_domain_destroy(adom);
			return;
		}
	}
	simple_unlock(&domain_list_lock);
}

void
advvm_domain_destroy(advvm_domain_t *adom)
{
	if (adom == NULL) {
		return;
	}
	if (adom->dom_storage != NULL) {
		advvm_extent_destroy(adom->dom_storage);
	}
	advvm_free(adom);
}
