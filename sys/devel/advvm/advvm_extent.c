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
 *	@(#)advvm_extent.c 1.0 	20/02/21
 */

/*
 * AdvVM Extent Memory Allocation. Using an extent allocator.
 */

#include <sys/user.h>

#include <devel/sys/malloctypes.h>
#include <devel/advvm/advvm_extent.h>
#include <devel/advvm/advvm_var.h>
#include <devel/advvm/advvm_domain.h>

advvm_storage_t *
advvm_extent_create(char *name, u_long start, u_long end, caddr_t storage,
    size_t storagesize, int flags)
{
	return (extent_create(name, start, end, M_ADVVM, storage, storagesize, flags));
}

int
advvm_extent_allocate_region(advvm_storage_t *pool, u_long start, u_long size, int flags)
{
	if (!advvm_extent_check(pool)) {
		return (ADVVM_NOEXTENT);
	}
	if (start < pool->ex_start || start > pool->ex_end) {
		return (EINVAL);
	}
	if (size > (pool->ex_end - pool->ex_start) + 1) {
		panic("advvm_extent_allocate_region: extent region size too big");
	}
	return (extent_alloc_region(pool, start, size, flags));
}

int
advvm_extent_allocate_subregion(advvm_storage_t *pool, u_long substart, u_long subend,
    u_long size, u_long alignment, u_long boundary, int flags)
{
	u_long result;

	if (!advvm_extent_check(pool)) {
		return (ADVVM_NOEXTENT);
	}
	if (substart < pool->ex_start || subend > pool->ex_end || subend < substart) {
		return (EINVAL);
	}
	return (extent_alloc_subregion(pool, substart, subend, size, alignment, boundary, flags, &result));
}

/* free's advvm extent only */
int
advvm_extent_free(advvm_storage_t *pool, u_long start, u_long size, int flags)
{
	if (!advvm_extent_check(pool)) {
		return (ADVVM_NOEXTENT);
	}
	return (extent_free(pool, start, size, flags));
}

/* destroys advvm extent and free's advvm storage */
void
advvm_extent_destroy(advvm_storage_t *pool)
{
	if (advvm_extent_check(pool)) {
		extent_destroy(pool);
	} else {
		printf("advvm_extent_destroy: no extent to destroy\n");
	}
}

bool_t
advvm_extent_check(advvm_storage_t *pool)
{
	return (pool != NULL ? TRUE : FALSE);
}

void *
advvm_malloc(size_t size, int flags)
{
	return (malloc(size, M_ADVVM, flags));
}

void *
advvm_calloc(size_t num, size_t size, int flags)
{
	void *ptr = malloc(num * size, M_ADVVM, flags | M_ZERO);
	return (ptr);
}

void
advvm_free(void *addr)
{
	if (addr != NULL) {
		free(addr, M_ADVVM);
	}
}
