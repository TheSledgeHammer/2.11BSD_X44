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
 *	@(#)advvm_volume.c 1.0 	20/02/21
 */

#include <sys/extent.h>
#include <sys/null.h>
#include <sys/tree.h>
#include <lib/libkern/libkern.h>

#include <devel/sys/malloctypes.h>
#include <devel/advvm/advvm_domain.h>
#include <devel/advvm/advvm_var.h>
#include <devel/advvm/advvm_extent.h>
#include <devel/advvm/advvm_volume.h>

/* Extents Maps to manage AdvVM memory. Allocate storage for 32 regions in each, initially. */
static long advvm_volume_fixed_extent[EXTENT_FIXED_STORAGE_SIZE(32)/sizeof(long)];

struct advdomain_list 	domain_list[MAXDOMAIN];

static void advvm_volume_alloc_storage(advvm_volume_t *, uint64_t, uint64_t, caddr_t, uint64_t, int);

void
advvm_volume_init(advvm_volume_t *advol, const char *name, uint32_t id)
{
	snprintf(advol->vol_name, sizeof(advol->vol_name), "%s_volume", name);
	advol->vol_id = id;
	advol->vol_domain = NULL;
	advol->vol_extent = NULL;
	advol->vol_storage = NULL;
	advol->vol_flags = 0;
	advol->vol_domain_allocated = 0;
	advol->vol_domain_used = 0;
}

void
advvm_volume_set_domain(advvm_domain_t *adom, advvm_volume_t *advol)
{
	advol->vol_domain = adom;
}

void
advvm_volume_create(advvm_domain_t *adom, advvm_volume_t *advol,
    uint64_t start, uint64_t end, int storetype)
{
	advvm_volume_set_domain(adom, advol);
	advvm_volume_init_storage(advol, start, end, storetype);
}

advvm_volume_t *
advvm_volume_find(advvm_domain_t *adom, const char *name, uint32_t id)
{
	advvm_volume_t *advol;

	if (adom == NULL) {
		return (NULL);
	}
	TAILQ_FOREACH(advol, &adom->dom_volumes, vol_entries) {
		if (advol->vol_id == id && strcmp(advol->vol_name, name) == 0) {
			return (advol);
		}
	}
	return (NULL);
}

void
advvm_volume_insert(advvm_domain_t *adom, advvm_volume_t *advol)
{
	if (adom == NULL || advol == NULL) {
		return;
	}
	advvm_volume_set_domain(adom, advol);
	TAILQ_INSERT_HEAD(&adom->dom_volumes, advol, vol_entries);
	advol->vol_domain_used++;
}

void
advvm_volume_remove(advvm_domain_t *adom, const char *name, uint32_t id)
{
	advvm_volume_t *advol, *next;

	if (adom == NULL) {
		return;
	}
	for (advol = TAILQ_FIRST(&adom->dom_volumes); advol != NULL; advol = next) {
		next = TAILQ_NEXT(advol, vol_entries);
		if (advol->vol_id == id && strcmp(advol->vol_name, name) == 0) {
			TAILQ_REMOVE(&adom->dom_volumes, advol, vol_entries);
			advol->vol_domain_used--;
		}
	}
}

void
advvm_volume_destroy(advvm_volume_t *advol)
{
	if (advol == NULL) {
		return;
	}
	if (advol->vol_extent != NULL) {
		advvm_extent_destroy(advol->vol_extent);
	}
	advvm_free(advol);
}

/*
 * Volume Storage Allocator
 */
void
advvm_volume_init_storage(advvm_volume_t *advol, uint64_t start, uint64_t end, int storetype)
{
	switch (storetype) {
	case ADVOL_FIXED_STORAGE:
		advvm_volume_alloc_storage(advol, start, end,
		    (caddr_t)advvm_volume_fixed_extent,
		    sizeof(advvm_volume_fixed_extent),
		    (EX_WAITOK | EX_NOCOALESCE));
		break;
	case ADVOL_DYNAMIC_STORAGE:
		advvm_volume_alloc_storage(advol, start, end, NULL, 0,
		    (EX_WAITOK | EX_MALLOCOK));
		break;
	}
}

static void
advvm_volume_alloc_storage(advvm_volume_t *advol, uint64_t start, uint64_t end,
    caddr_t storage, uint64_t storagesize, int flags)
{
	advvm_storage_t *volstore;

	volstore = advvm_extent_create(advol->vol_name, (u_long)start, (u_long)end,
	    storage, (size_t)storagesize, flags);
	if (volstore != NULL) {
		advol->vol_extent = volstore;
		advol->vol_start = (u_long)start;
		advol->vol_end = (u_long)end;
		advol->vol_size = (u_long)(end - start);
		advol->vol_storage = storage;
		advol->vol_storagesize = (u_long)storagesize;
	}
}

int
advvm_volume_allocate_region(advvm_volume_t *advol, uint64_t start, uint64_t size, int flags)
{
	int error;

	if (size > advol->vol_size) {
		size = advol->vol_size;
	}
	error = advvm_extent_allocate_region(advol->vol_extent, (u_long)start, (u_long)size, flags);
	if (error != 0) {
		return (error);
	}
	advvm_volume_insert(advol->vol_domain, advol);
	return (0);
}

int
advvm_volume_allocate_subregion(advvm_volume_t *advol, uint64_t substart, uint64_t subend,
    uint64_t size, uint64_t alignment, uint64_t boundary, int flags)
{
	if (size > advol->vol_size) {
		size = advol->vol_size;
	}
	return (advvm_extent_allocate_subregion(advol->vol_extent,
	    (u_long)substart, (u_long)subend, (u_long)size,
	    (u_long)alignment, (u_long)boundary, flags));
}
