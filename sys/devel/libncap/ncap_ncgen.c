/*	$NetBSD: npf_ncgen.c,v 1.7.2.5.4.1 2013/11/17 19:21:21 bouyer Exp $	*/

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

/*
 * N-code generation interface.
 */

#include <sys/cdefs.h>
__RCSID("$NetBSD: npf_ncgen.c,v 1.7.2.5.4.1 2013/11/17 19:21:21 bouyer Exp $");

#include <stdlib.h>
#include <stddef.h>
#include <inttypes.h>
#include <err.h>

#include <net/nbpf/nbpf.h>
#include <net/nbpf/nbpf_ncode.h>

#include "ncap.h"

/* Reduce re-allocations by expanding in 64 byte blocks. */
#define	NC_ALLOC_MASK		(64 - 1)
#define	NC_ALLOC_ROUND(x)	(((x) + NC_ALLOC_MASK) & ~NC_ALLOC_MASK)

struct ncap_ctx {
	/*
	 * Original buffer address, size of the buffer and instruction
	 * pointer for appending n-code fragments.
	 */
	void 			*nc_buf;
	void 			*nc_iptr;
	size_t			nc_len;
	/* Expected number of words for diagnostic check. */
	size_t			nc_expected;
	/* List of jump values, length of the memory and iterator. */
	ptrdiff_t 		*nc_jmp_list;
	size_t			nc_jmp_len;
	size_t			nc_jmp_it;
	/* Current logical operation for a group and saved iterator. */
	size_t			nc_saved_it;
};

/*
 * ncap_ncgen_getptr: return the instruction pointer and make sure that
 * buffer is large enough to add a new fragment of a given size.
 */
static uint32_t *
ncap_ncgen_getptr(ncap_ctx_t *ctx, size_t nwords)
{
	size_t offset, reqlen;

	/* Save the number of expected words for diagnostic check. */
	assert(ctx->nc_expected == 0);
	ctx->nc_expected = (sizeof(uint32_t) * nwords);

	/*
	 * Calculate the required length.  If buffer size is large enough,
	 * just return the pointer.
	 */
	offset = (uintptr_t)ctx->nc_iptr - (uintptr_t)ctx->nc_buf;
	assert(offset <= ctx->nc_len);
	reqlen = offset + ctx->nc_expected;
	if (reqlen < ctx->nc_len) {
		return ctx->nc_iptr;
	}

	/* Otherwise, re-allocate the buffer and update the pointers. */
	ctx->nc_len = NC_ALLOC_ROUND(reqlen);
	ctx->nc_buf = xrealloc(ctx->nc_buf, ctx->nc_len);
	ctx->nc_iptr = (uint8_t *)ctx->nc_buf + offset;
	return ctx->nc_iptr;
}

/*
 * ncap_ncgen_putptr: perform a diagnostic check whether expected words
 * were appended and save the instruction pointer.
 */
static void
ncap_ncgen_putptr(ncap_ctx_t *ctx, void *nc)
{
	ptrdiff_t diff = (uintptr_t)nc - (uintptr_t)ctx->nc_iptr;

	if ((ptrdiff_t)ctx->nc_expected != diff) {
		errx(EXIT_FAILURE, "unexpected n-code fragment size "
		    "(expected words %zu, diff %td)", ctx->nc_expected, diff);
	}
	ctx->nc_expected = 0;
	ctx->nc_iptr = nc;
}

/*
 * ncap_ncgen_addjmp: add the compare/jump opcode, dummy value and
 * its pointer into the list.
 */
static void
ncap_ncgen_addjmp(ncap_ctx_t *ctx, uint32_t **nc_ptr)
{
	size_t reqlen, i = ctx->nc_jmp_it++;
	uint32_t *nc = *nc_ptr;

	reqlen = NC_ALLOC_ROUND(ctx->nc_jmp_it * sizeof(ptrdiff_t));

	if (reqlen > NC_ALLOC_ROUND(ctx->nc_jmp_len)) {
		ctx->nc_jmp_list = xrealloc(ctx->nc_jmp_list, reqlen);
		ctx->nc_jmp_len = reqlen;
	}

	/* Save the offset (note: we cannot save the pointer). */
	ctx->nc_jmp_list[i] = (uintptr_t)nc - (uintptr_t)ctx->nc_buf;

	/* Note: if OR grouping case, BNE will be replaced with BEQ. */
	*nc++ = NBPF_OPCODE_BNE;
	*nc++ = 0xdeadbeef;
	*nc_ptr = nc;
}

/*
 * ncap_ncgen_create: new n-code generation context.
 */
ncap_ctx_t *
ncap_ncgen_create(void)
{
	return zalloc(sizeof(ncap_ctx_t));
}

/*
 * ncap_ncgen_complete: complete generation, destroy the context and
 * return a pointer to the final buffer containing n-code.
 */
void *
ncap_ncgen_complete(ncap_ctx_t *ctx, size_t *sz)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 4 /* words */);
	ptrdiff_t foff;
	size_t i;

	assert(ctx->nc_saved_it == 0);

	/* Success path (return 0x0). */
	*nc++ = NBPF_OPCODE_RET;
	*nc++ = 0x0;

	/* Failure path (return 0xff). */
	foff = ((uintptr_t)nc - (uintptr_t)ctx->nc_buf) / sizeof(uint32_t);
	*nc++ = NBPF_OPCODE_RET;
	*nc++ = 0xff;

	/* + 4 words. */
	ncap_ncgen_putptr(ctx, nc);

	/* Change the jump values. */
	for (i = 0; i < ctx->nc_jmp_it; i++) {
		ptrdiff_t off = ctx->nc_jmp_list[i] / sizeof(uint32_t);
		uint32_t *jmpop = (uint32_t *)ctx->nc_buf + off;
		uint32_t *jmpval = jmpop + 1;

		assert(foff > off);
		assert(*jmpop == NBPF_OPCODE_BNE);
		assert(*jmpval == 0xdeadbeef);
		*jmpval = foff - off;
	}

	/* Return the buffer, destroy the context. */
	void *buf = ctx->nc_buf;
	*sz = (uintptr_t)ctx->nc_iptr - (uintptr_t)ctx->nc_buf;
	free(ctx->nc_jmp_list);
	free(ctx);
	return buf;
}

/*
 * ncap_ncgen_group: begin a logical group.
 */
void
ncap_ncgen_group(ncap_ctx_t *ctx)
{
	assert(ctx->nc_expected == 0);
	assert(ctx->nc_saved_it == 0);
	ctx->nc_saved_it = ctx->nc_jmp_it;
}

/*
 * ncap_ncgen_endgroup: end a logical group, fix up the code accordingly.
 */
void
ncap_ncgen_endgroup(ncap_ctx_t *ctx)
{
	uint32_t *nc;

	/* If there are no fragments or only one - nothing to do. */
	if ((ctx->nc_jmp_it - ctx->nc_saved_it) <= 1) {
		ctx->nc_saved_it = 0;
		return;
	}

	/* Append failure return for OR grouping. */
	nc = ncap_ncgen_getptr(ctx, 2 /* words */);
	*nc++ = NBPF_OPCODE_RET;
	*nc++ = 0xff;
	ncap_ncgen_putptr(ctx, nc);

	/* Update any group jumps values on success to the current point. */
	for (size_t i = ctx->nc_saved_it; i < ctx->nc_jmp_it; i++) {
		ptrdiff_t off = ctx->nc_jmp_list[i] / sizeof(uint32_t);
		uint32_t *jmpop = (uint32_t *)ctx->nc_buf + off;
		uint32_t *jmpval = jmpop + 1;

		assert(*jmpop == NBPF_OPCODE_BNE);
		assert(*jmpval == 0xdeadbeef);

		*jmpop = NBPF_OPCODE_BEQ;
		*jmpval = nc - jmpop;
		ctx->nc_jmp_list[i] = 0;
	}

	/* Reset the iterator. */
	ctx->nc_jmp_it = ctx->nc_saved_it;
	ctx->nc_saved_it = 0;
}

/*
 * ncap_gennc_v6cidr: fragment to match IPv6 CIDR.
 */
void
ncap_gennc_v6cidr(ncap_ctx_t *ctx, int opts, const nbpf_addr_t *netaddr,
    const nbpf_netmask_t mask)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 9 /* words */);
	const uint32_t *addr = (const uint32_t *)netaddr;

	assert(((opts & NCAP_MATCH_SRC) != 0) ^ ((opts & NCAP_MATCH_DST) != 0));
	assert((mask && mask <= NBPF_MAX_NETMASK) || mask == NBPF_NO_NETMASK);

	/* OP, direction, netaddr/subnet (7 words) */
	*nc++ = NBPF_OPCODE_IP6MASK;
	*nc++ = (opts & (NCAP_MATCH_DST | NCAP_MATCH_SRC)) >> 1;
	*nc++ = addr[0];
	*nc++ = addr[1];
	*nc++ = addr[2];
	*nc++ = addr[3];
	*nc++ = mask;

	/* Comparison block (2 words). */
	ncap_ncgen_addjmp(ctx, &nc);

	/* + 9 words. */
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_v4cidr: fragment to match IPv4 CIDR.
 */
void
ncap_gennc_v4cidr(ncap_ctx_t *ctx, int opts, const nbpf_addr_t *netaddr,
    const nbpf_netmask_t mask)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 6 /* words */);
	const uint32_t *addr = (const uint32_t *)netaddr;

	assert(((opts & NCAP_MATCH_SRC) != 0) ^ ((opts & NCAP_MATCH_DST) != 0));
	assert((mask && mask <= NBPF_MAX_NETMASK) || mask == NBPF_NO_NETMASK);

	/* OP, direction, netaddr/subnet (4 words) */
	*nc++ = NBPF_OPCODE_IP4MASK;
	*nc++ = (opts & (NCAP_MATCH_DST | NCAP_MATCH_SRC)) >> 1;
	*nc++ = addr[0];
	*nc++ = mask;

	/* Comparison block (2 words). */
	ncap_ncgen_addjmp(ctx, &nc);

	/* + 6 words. */
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_ports: fragment to match TCP or UDP ports.
 */
void
ncap_gennc_ports(ncap_ctx_t *ctx, int opts, in_port_t from, in_port_t to)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 5 /* words */);

	assert(((opts & NCAP_MATCH_SRC) != 0) ^ ((opts & NCAP_MATCH_DST) != 0));
	assert(((opts & NCAP_MATCH_TCP) != 0) ^ ((opts & NCAP_MATCH_UDP) != 0));

	/* OP, direction, port range (3 words). */
	*nc++ = (opts & NCAP_MATCH_TCP) ?
	    NBPF_OPCODE_TCP_PORTS : NBPF_OPCODE_UDP_PORTS;
	*nc++ = (opts & (NCAP_MATCH_DST | NCAP_MATCH_SRC)) >> 1;
	*nc++ = ((uint32_t)ntohs(from) << 16) | ntohs(to);

	/* Comparison block (2 words). */
	ncap_ncgen_addjmp(ctx, &nc);

	/* + 5 words. */
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_icmp: fragment to match ICMP type and code.
 */
void
ncap_gennc_icmp(ncap_ctx_t *ctx, int type, int code)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 4 /* words */);

	/* OP, code, type (2 words) */
	*nc++ = NBPF_OPCODE_ICMP4;
	*nc++ = (type == -1 ? 0 : (1 << 31) | ((type & 0xff) << 8)) |
		(code == -1 ? 0 : (1 << 30) | (code & 0xff));

	/* Comparison block (2 words). */
	ncap_ncgen_addjmp(ctx, &nc);

	/* + 4 words. */
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_icmp6: fragment to match ICMPV6 type and code.
 */
void
ncap_gennc_icmp6(ncap_ctx_t *ctx, int type, int code)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 4 /* words */);

	/* OP, code, type (2 words) */
	*nc++ = NBPF_OPCODE_ICMP6;
	*nc++ = (type == -1 ? 0 : (1 << 31) | ((type & 0xff) << 8)) |
		(code == -1 ? 0 : (1 << 30) | (code & 0xff));

	/* Comparison block (2 words). */
	ncap_ncgen_addjmp(ctx, &nc);

	/* + 4 words. */
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_tbl: fragment to match IPv4 source/destination address of
 * the packet against table specified by ID.
 */
void
ncap_gennc_tbl(ncap_ctx_t *ctx, int opts, u_int tableid)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 5 /* words */);

	assert(((opts & NCAP_MATCH_SRC) != 0) ^ ((opts & NCAP_MATCH_DST) != 0));

	/* OP, direction, table ID (3 words). */
	*nc++ = NBPF_OPCODE_TABLE;
	*nc++ = (opts & (NCAP_MATCH_DST | NCAP_MATCH_SRC)) >> 1;
	*nc++ = tableid;

	/* Comparison block (2 words). */
	ncap_ncgen_addjmp(ctx, &nc);

	/* + 5 words. */
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_tcpfl: fragment to match TCP flags/mask.
 */
void
ncap_gennc_tcpfl(ncap_ctx_t *ctx, uint8_t tf, uint8_t tf_mask)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 4 /* words */);

	/* OP, code, type (2 words) */
	*nc++ = NBPF_OPCODE_TCP_FLAGS;
	*nc++ = (tf << 8) | tf_mask;

	/* Comparison block (2 words). */
	ncap_ncgen_addjmp(ctx, &nc);

	/* + 4 words. */
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_proto: fragment to match the protocol.
 */
void
ncap_gennc_proto(ncap_ctx_t *ctx, uint8_t addrlen, uint8_t proto)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 4 /* words */);

	/* OP, code, type (2 words) */
	*nc++ = NBPF_OPCODE_PROTO;
	*nc++ = ((addrlen & 0xff) << 8) | (proto & 0xff);

	/* Comparison block (2 words). */
	ncap_ncgen_addjmp(ctx, &nc);

	/* + 4 words. */
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_ether: match MAC/ARP/EtherType (4 words + 2 jump words = 6 words).
 * Matches nbpf_instructions[NBPF_OPCODE_ETHER]:
 *   op[0] = NBPF_OPERAND_SD
 *   op[1] = NBPF_OPERAND_NET_ADDRESS4 (4-byte target/IPv4 address)
 *   op[2] = NBPF_OPERAND_ETHER_TYPE
 */
void
ncap_gennc_ether(ncap_ctx_t *ctx, int opts, const nbpf_addr_t *addr,
    uint16_t etype)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 6 /* words */);
	const uint32_t *a = (const uint32_t *)addr;

	assert(((opts & NCAP_MATCH_SRC) != 0) ^ ((opts & NCAP_MATCH_DST) != 0));

	*nc++ = NBPF_OPCODE_ETHER;
	*nc++ = (opts & (NCAP_MATCH_DST | NCAP_MATCH_SRC)) >> 1;
	*nc++ = (a != NULL) ? a[0] : 0;
	*nc++ = (uint32_t)etype;

	ncap_ncgen_addjmp(ctx, &nc);
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_move: move immediate value into register R0..R3 (3 words).
 * op[0] = NBPF_OPERAND_VALUE, op[1] = NBPF_OPERAND_REGISTER
 */
void
ncap_gennc_move(ncap_ctx_t *ctx, uint32_t val, uint8_t reg)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 3 /* words */);

	assert((reg & ~0x3) == 0);
	*nc++ = NBPF_OPCODE_MOVE;
	*nc++ = val;
	*nc++ = (uint32_t)reg;
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_lw: load word/bytes of length (1, 2, or 4) at current offset into reg (3 words).
 * op[0] = NBPF_OPERAND_LENGTH, op[1] = NBPF_OPERAND_REGISTER
 */
void
ncap_gennc_lw(ncap_ctx_t *ctx, uint32_t len, uint8_t reg)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 3 /* words */);

	assert((reg & ~0x3) == 0);
	*nc++ = NBPF_OPCODE_LW;
	*nc++ = len;
	*nc++ = (uint32_t)reg;
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_advr: advance packet offset by value in reg (2 words).
 * op[0] = NBPF_OPERAND_REGISTER
 */
void
ncap_gennc_advr(ncap_ctx_t *ctx, uint8_t reg)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 2 /* words */);

	assert((reg & ~0x3) == 0);
	*nc++ = NBPF_OPCODE_ADVR;
	*nc++ = (uint32_t)reg;
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_alu: immediate ALU/bitwise op on reg (ADD, SUB, MULT, DIV, NOT, AND, OR, XOR, SLL, SRL).
 * op[0] = NBPF_OPERAND_VALUE, op[1] = NBPF_OPERAND_REGISTER
 */
void
ncap_gennc_alu(ncap_ctx_t *ctx, uint32_t opcode, uint32_t val, uint8_t reg)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 3 /* words */);

	assert((reg & ~0x3) == 0);
	*nc++ = opcode;
	*nc++ = val;
	*nc++ = (uint32_t)reg;
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_cmp: compare immediate value with reg and branch on mismatch (5 words).
 * op[0] = NBPF_OPERAND_VALUE, op[1] = NBPF_OPERAND_REGISTER + BNE
 */
void
ncap_gennc_cmp(ncap_ctx_t *ctx, uint32_t val, uint8_t reg)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 5 /* words */);

	assert((reg & ~0x3) == 0);
	*nc++ = NBPF_OPCODE_CMP;
	*nc++ = val;
	*nc++ = (uint32_t)reg;

	ncap_ncgen_addjmp(ctx, &nc);
	ncap_ncgen_putptr(ctx, nc);
}

/*
 * ncap_gennc_cmpr: compare two registers and branch on mismatch (5 words).
 * op[0] = NBPF_OPERAND_REGISTER, op[1] = NBPF_OPERAND_REGISTER + BNE
 */
void
ncap_gennc_cmpr(ncap_ctx_t *ctx, uint8_t reg1, uint8_t reg2)
{
	uint32_t *nc = ncap_ncgen_getptr(ctx, 5 /* words */);

	assert((reg1 & ~0x3) == 0);
	assert((reg2 & ~0x3) == 0);
	*nc++ = NBPF_OPCODE_CMPR;
	*nc++ = (uint32_t)reg1;
	*nc++ = (uint32_t)reg2;

	ncap_ncgen_addjmp(ctx, &nc);
	ncap_ncgen_putptr(ctx, nc);
}
