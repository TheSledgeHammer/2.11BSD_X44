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
 *	@(#)ncap_compile.c 1.0 	18/11/26
 */

#include <sys/cdefs.h>

#include <sys/types.h>
#include <sys/socket.h>

#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <net/nbpf/nbpf.h>
#include <net/nbpf/nbpf_ncode.h>

#include "ncap.h"

/* Token types */
enum ncap_token_type {
	TOK_EOF = 0,
	TOK_LPAREN,
	TOK_RPAREN,
	TOK_AND,
	TOK_OR,
	TOK_SRC,
	TOK_DST,
	TOK_HOST,
	TOK_NET,
	TOK_PORT,
	TOK_PORTRANGE,
	TOK_TABLE,
	TOK_PROTO,
	TOK_ETHER,
	TOK_TCP,
	TOK_UDP,
	TOK_ICMP,
	TOK_ICMP6,
	TOK_IP,
	TOK_IP6,
	TOK_TCPFLAGS,
	TOK_ICMPTYPE,
	TOK_CODE,
	/* Low-level RISC VM instructions */
	TOK_MOVE,
	TOK_LW,
	TOK_ADVR,
	TOK_CMP,
	TOK_CMPR,
	TOK_ADD,
	TOK_SUB,
	TOK_MULT,
	TOK_DIV,
	TOK_NOT,
	TOK_ANDB,
	TOK_ORB,
	TOK_XORB,
	TOK_SLL,
	TOK_SRL,
	TOK_REG,
	TOK_WORD,
	TOK_ERR
};
typedef enum ncap_token_type ncap_token_type_t;

struct ncap_token_table {
	ncap_token_type_t token;
	const char *word;
} ncap_token_table[] = {
		{ .token = TOK_AND, .word = "and", },
		{ .token = TOK_OR, .word = "or", },
		{ .token = TOK_SRC, .word = "src", },
		{ .token = TOK_DST, .word = "dst", },
		{ .token = TOK_HOST, .word = "host", },
		{ .token = TOK_NET, .word = "net", },
		{ .token = TOK_PORT, .word = "port", },
		{ .token = TOK_PORTRANGE, .word = "portrange", },
		{ .token = TOK_TABLE, .word = "table", },
		{ .token = TOK_PROTO, .word = "proto", },
		{ .token = TOK_ETHER, .word = "ether", },
		{ .token = TOK_TCP, .word = "tcp", },
		{ .token = TOK_UDP, .word = "udp", },
		{ .token = TOK_ICMP, .word = "icmp", },
		{ .token = TOK_ICMP6, .word = "icmp6", },
		{ .token = TOK_IP, .word = "ip", },
		{ .token = TOK_IP6, .word = "ip6", },
		{ .token = TOK_TCPFLAGS, .word = "tcpflags", },
		{ .token = TOK_ICMPTYPE, .word = "icmptype", },
		{ .token = TOK_CODE, .word = "code", },
		/* Low-level RISC VM instructions */
		{ .token = TOK_MOVE, .word = "move", },
		{ .token = TOK_LW, .word = "lw", },
		{ .token = TOK_ADVR, .word = "advr", },
		{ .token = TOK_CMP, .word = "cmp", },
		{ .token = TOK_CMPR, .word = "cmpr", },
		{ .token = TOK_ADD, .word = "add", },
		{ .token = TOK_SUB, .word = "sub", },
		{ .token = TOK_MULT, .word = "mult", },
		{ .token = TOK_DIV, .word = "div", },
		{ .token = TOK_NOT, .word = "not", },
		{ .token = TOK_ANDB, .word = "andb", },
		{ .token = TOK_ORB, .word = "orb", },
		{ .token = TOK_XORB, .word = "xorb", },
		{ .token = TOK_SLL, .word = "sll", },
		{ .token = TOK_SRL, .word = "srl", },
};

#define NCAP_TOKEN_TABLE_SIZE (sizeof(ncap_token_table)/sizeof(ncap_token_table[0]))

struct ncap_token {
	ncap_token_type_t 	type;
	uint8_t				reg;
	char			 	text[128];
};
typedef struct ncap_token ncap_token_t;

struct ncap_parser {
	ncap_t		 		*ncap;
	ncap_ctx_t	 		*ctx;
	const char	 		*src;
	size_t		 		pos;
	ncap_token_t 		cur;
	int			 		proto_hint;	/* NCAP_MATCH_TCP | NCAP_MATCH_UDP | ... */
	bool		 		in_group;	/* Tracks active ncap_ncgen_group() */
	bool		 		failed;
};
typedef struct ncap_parser ncap_parser_t;

static void ncap_ncode_parse_primitive(ncap_parser_t *);

static void
ncap_ncode_parse_err(ncap_parser_t *p, const char *fmt, ...)
{
	va_list ap;

	if (p->failed)
		return;
	p->failed = true;
	va_start(ap, fmt);
	vsnprintf(p->ncap->errbuf, NCAP_ERRBUF_SIZE, fmt, ap);
	va_end(ap);
}

static ncap_token_type_t
ncap_ncode_classify_word(const char *w, uint8_t *reg_out)
{
	int i;

	if ((w[0] == 'r' || w[0] == 'R') && w[1] >= '0' && w[1] <= '3'
			&& w[2] == '\0') {
		*reg_out = (uint8_t) (w[1] - '0');
		return (TOK_REG);
	}

	for (i = 0; i < NCAP_TOKEN_TABLE_SIZE; i++) {
		if (strcmp(w, &ncap_token_table[i].word) == 0) {
			return (&ncap_token_table[i].token);
		}
	}
	return (TOK_WORD);
}

static void
ncap_ncode_next_token(ncap_parser_t *p)
{
	const char *s = p->src;
	size_t i = p->pos;

	while (s[i] != '\0' && isspace((unsigned char)s[i]))
		i++;

	if (s[i] == '\0') {
		p->pos = i;
		p->cur.type = TOK_EOF;
		p->cur.text[0] = '\0';
		return;
	}

	if (s[i] == '(') {
		p->pos = i + 1;
		p->cur.type = TOK_LPAREN;
		strcpy(p->cur.text, "(");
		return;
	}
	if (s[i] == ')') {
		p->pos = i + 1;
		p->cur.type = TOK_RPAREN;
		strcpy(p->cur.text, ")");
		return;
	}
	if (s[i] == '&' && s[i + 1] == '&') {
		p->pos = i + 2;
		p->cur.type = TOK_AND;
		strcpy(p->cur.text, "&&");
		return;
	}
	if (s[i] == '|' && s[i + 1] == '|') {
		p->pos = i + 2;
		p->cur.type = TOK_OR;
		strcpy(p->cur.text, "||");
		return;
	}

	/* Read word token (IPs, CIDRs, ports, ranges, flags, identifiers) */
	size_t len = 0;
	while (s[i] != '\0' && !isspace((unsigned char)s[i]) &&
	    s[i] != '(' && s[i] != ')') {
		if (len + 1 >= sizeof(p->cur.text)) {
			ncap_ncode_parse_err(p, "token too long near offset %zu", i);
			p->cur.type = TOK_ERR;
			return;
		}
		p->cur.text[len++] = s[i++];
	}
	p->cur.text[len] = '\0';
	p->pos = i;
	p->cur.type = ncap_ncode_classify_word(p->cur.text, &p->cur.reg);
}

static bool
ncap_ncode_parse_u32(const char *s, uint32_t *out)
{
	char *end = NULL;
	unsigned long v;

	if (*s == '\0')
		return false;
	errno = 0;
	v = strtoul(s, &end, 0);
	if (errno != 0 || *end != '\0' || v > 0xffffffffUL)
		return false;
	*out = (uint32_t)v;
	return true;
}

static bool
ncap_ncode_parse_u16(const char *s, uint16_t *out)
{
	uint32_t v;

	if (!ncap_ncode_parse_u32(s, &v) || v > 65535)
		return false;
	*out = (uint16_t)v;
	return true;
}

static bool
ncap_ncode_parse_u8(const char *s, uint8_t *out)
{
	uint16_t v;

	if (!ncap_ncode_parse_u32(s, &v) || v > 255)
		return false;
	*out = (uint8_t)v;
	return true;
}

static bool
ncap_ncode_parse_ethertype(const char *s, uint16_t *out)
{
	if (strcmp(s, "ip") == 0) {
		*out = 0x0800;
		return true;
	}
	if (strcmp(s, "arp") == 0) {
		*out = 0x0806;
		return true;
	}
	if (strcmp(s, "vlan") == 0) {
		*out = 0x8100;
		return true;
	}
	if (strcmp(s, "ip6") == 0) {
		*out = 0x86dd;
		return true;
	}
	return parse_u16(s, out);
}

static uint8_t
ncap_ncode_parse_tcp_flag_str(const char *s, bool *ok)
{
	uint8_t flags = 0;

	*ok = true;
	if (*s == '\0') {
		*ok = false;
		return 0;
	}
	for (; *s != '\0'; s++) {
		switch (toupper((unsigned char)*s)) {
		case 'F':
			flags |= TH_FIN;
			break;
		case 'S':
			flags |= TH_SYN;
			break;
		case 'R':
			flags |= TH_RST;
			break;
		case 'P':
			flags |= TH_PUSH;
			break;
		case 'A':
			flags |= TH_ACK;
			break;
		case 'U':
			flags |= TH_URG;
			break;
		case 'E':
			flags |= TH_ECE;
			break;
		case 'C':
			flags |= TH_CWR;
			break;
		default:
			*ok = false;
			return 0;
		}
	}
	return flags;
}

static bool
ncap_ncode_parse_addr_cidr(const char *str, int *af, nbpf_addr_t *addr,
    nbpf_netmask_t *mask, bool allow_cidr)
{
	char buf[128];
	char *slash;

	if (strlen(str) >= sizeof(buf))
		return false;
	strcpy(buf, str);

	memset(addr, 0, sizeof(*addr));
	slash = strchr(buf, '/');
	if (slash != NULL) {
		uint8_t m;
		if (!allow_cidr)
			return false;
		*slash++ = '\0';
		if (!ncap_ncode_parse_u8(slash, &m))
			return false;
		*mask = m;
	} else {
		*mask = NBPF_NO_NETMASK;
	}

	if (inet_pton(AF_INET, buf, addr) == 1) {
		if (*mask != NBPF_NO_NETMASK && *mask > 32)
			return false;
		*af = AF_INET;
		return true;
	}
	if (inet_pton(AF_INET6, buf, addr) == 1) {
		if (*mask != NBPF_NO_NETMASK && *mask > 128)
			return false;
		*af = AF_INET6;
		return true;
	}
	return false;
}

/* Emit an address or CIDR check for SRC, DST, or both (OR-grouped). */
static void
ncap_ncode_emit_addr_match(ncap_parser_t *p, int dir, int af, const nbpf_addr_t *addr,
    nbpf_netmask_t mask)
{
	if (dir == 0) {
		if (p->in_group) {
			ncap_ncode_parse_err(p, "unqualified host/net cannot be nested inside 'or'");
			return;
		}
		ncap_ncgen_group(p->ctx);
		if (af == AF_INET) {
			ncap_gennc_v4cidr(p->ctx, NCAP_MATCH_SRC, addr, mask);
			ncap_gennc_v4cidr(p->ctx, NCAP_MATCH_DST, addr, mask);
		} else {
			ncap_gennc_v6cidr(p->ctx, NCAP_MATCH_SRC, addr, mask);
			ncap_gennc_v6cidr(p->ctx, NCAP_MATCH_DST, addr, mask);
		}
		ncap_ncgen_endgroup(p->ctx);
		return;
	}

	if (af == AF_INET)
		ncap_gennc_v4cidr(p->ctx, dir, addr, mask);
	else
		ncap_gennc_v6cidr(p->ctx, dir, addr, mask);
}

/* Emit a port or portrange check for TCP/UDP and SRC/DST. */
static void
ncap_ncode_emit_port_match(ncap_parser_t *p, int dir, int proto_flags, uint16_t from, uint16_t to)
{
	in_port_t nfrom = htons(from);
	in_port_t nto = htons(to);
	int protos[2];
	int nprotos = 0;

	if (proto_flags & NCAP_MATCH_TCP) {
		protos[nprotos++] = NCAP_MATCH_TCP;
	}
	if (proto_flags & NCAP_MATCH_UDP) {
		protos[nprotos++] = NCAP_MATCH_UDP;
	}
	if (nprotos == 0) {
		protos[nprotos++] = NCAP_MATCH_TCP;
		protos[nprotos++] = NCAP_MATCH_UDP;
	}

	/* Single protocol + explicit direction: no group needed */
	if (nprotos == 1 && dir != 0) {
		ncap_gennc_ports(p->ctx, dir | protos[0], nfrom, nto);
		return;
	}

	if (p->in_group) {
		ncap_ncode_parse_err(p, "unqualified port cannot be nested inside 'or'");
		return;
	}

	ncap_ncgen_group(p->ctx);
	for (int i = 0; i < nprotos; i++) {
		if (dir != 0) {
			ncap_gennc_ports(p->ctx, dir | protos[i], nfrom, nto);
		} else {
			ncap_gennc_ports(p->ctx, NCAP_MATCH_SRC | protos[i], nfrom, nto);
			ncap_gennc_ports(p->ctx, NCAP_MATCH_DST | protos[i], nfrom, nto);
		}
	}
	ncap_ncgen_endgroup(p->ctx);
}


/* Parse "<value> <reg>" for MOVE, CMP, ADD, SUB, MULT, DIV, NOT, ANDB, ORB, XORB, SLL, SRL */
static bool
ncap_ncode_parse_val_reg(ncap_parser_t *p, uint32_t *val, uint8_t *reg, const char *opname)
{
	ncap_ncode_next_token(p);
	if (p->cur.type != TOK_WORD || !parse_u32(p->cur.text, val)) {
		ncap_ncode_parse_err(p, "expected value after '%s', got '%s'", opname,
				p->cur.text);
		return false;
	}
	ncap_ncode_next_token(p);
	if (p->cur.type != TOK_REG) {
		ncap_ncode_parse_err(p, "expected register R0..R3 in '%s', got '%s'", opname,
				p->cur.text);
		return false;
	}
	*reg = p->cur.reg;
	ncap_ncode_next_token(p);
	return true;
}

static void
ncap_ncode_parse_and_expr(ncap_parser_t *p)
{
	ncap_ncode_parse_primitive(p);
	while (!p->failed && p->cur.type == TOK_AND) {
		if (p->in_group) {
			ncap_ncode_parse_err(p,
					"'and' inside 'or' group is not supported by flat n-code groups");
			return;
		}
		ncap_ncode_next_token(p);
		ncap_ncode_parse_primitive(p);
	}
}

static void
ncap_ncode_parse_or_expr(ncap_parser_t *p)
{
	ncap_ncode_parse_and_expr(p);
	if (!p->failed && p->cur.type == TOK_OR) {
		if (p->in_group) {
			ncap_ncode_parse_err(p, "nested 'or' groups are not supported");
			return;
		}
		/*
		 * Note: The first branch has already emitted 1 fragment into ctx.
		 * Because ncap_ncgen_group() snapshots nc_jmp_it before the first
		 * branch, group-aware OR expressions should ideally be wrapped at
		 * the group boundary. To support A or B cleanly without backtracking,
		 * see ncap_ncode_compile() entry below.
		 */
	}
}

static void
ncap_ncode_parse_primitive(ncap_parser_t *p)
{
	int dir = 0;
	int local_proto = p->proto_hint;

	if (p->failed)
		return;

	if (p->cur.type == TOK_LPAREN) {
		ncap_ncode_next_token(p);
		ncap_ncode_parse_or_expr(p);
		if (p->cur.type != TOK_RPAREN) {
			ncap_ncode_parse_err(p, "expected ')' got '%s'", p->cur.text);
			return;
		}
		ncap_ncode_next_token(p);
		return;
	}

	/* Optional direction qualifier: src | dst */
	if (p->cur.type == TOK_SRC) {
		dir = NCAP_MATCH_SRC;
		ncap_ncode_next_token(p);
	} else if (p->cur.type == TOK_DST) {
		dir = NCAP_MATCH_DST;
		ncap_ncode_next_token(p);
	}

	/* Optional inline protocol qualifier before port/portrange: e.g., "tcp dst port 80" */
	if (dir == 0 && (p->cur.type == TOK_TCP || p->cur.type == TOK_UDP)) {
		ncap_token_type_t pt = p->cur.type;

		ncap_ncode_next_token(p);
		if (p->cur.type == TOK_SRC || p->cur.type == TOK_DST ||
		    p->cur.type == TOK_PORT || p->cur.type == TOK_PORTRANGE) {
			local_proto = (pt == TOK_TCP) ? NCAP_MATCH_TCP : NCAP_MATCH_UDP;
			if (p->cur.type == TOK_SRC) {
				dir = NCAP_MATCH_SRC;
				ncap_ncode_next_token(p);
			} else if (p->cur.type == TOK_DST) {
				dir = NCAP_MATCH_DST;
				ncap_ncode_next_token(p);
			}
		} else {
			/* Standalone "tcp" or "udp" protocol match */
			uint8_t pr = (pt == TOK_TCP) ? IPPROTO_TCP : IPPROTO_UDP;
			p->proto_hint = (pt == TOK_TCP) ? NCAP_MATCH_TCP : NCAP_MATCH_UDP;
			ncap_gennc_proto(p->ctx, 0, pr);
			return;
		}
	}

	switch (p->cur.type) {
	case TOK_TCP:
		p->proto_hint = NCAP_MATCH_TCP;
		ncap_gennc_proto(p->ctx, 0, IPPROTO_TCP);
		ncap_ncode_next_token(p);
		break;

	case TOK_UDP:
		p->proto_hint = NCAP_MATCH_UDP;
		ncap_gennc_proto(p->ctx, 0, IPPROTO_UDP);
		ncap_ncode_next_token(p);
		break;

	case TOK_ICMP:
		p->proto_hint = NCAP_MATCH_ICMP;
		ncap_gennc_proto(p->ctx, 0, IPPROTO_ICMP);
		ncap_ncode_next_token(p);
		break;

	case TOK_ICMP6:
		p->proto_hint = NCAP_MATCH_ICMP6;
		ncap_gennc_proto(p->ctx, 0, IPPROTO_ICMPV6);
		ncap_ncode_next_token(p);
		break;

	case TOK_IP:
		ncap_gennc_proto(p->ctx, 4, 0xff);
		ncap_ncode_next_token(p);
		break;

	case TOK_IP6:
		ncap_gennc_proto(p->ctx, 16, 0xff);
		ncap_ncode_next_token(p);
		break;

	case TOK_PROTO: {
		uint8_t pr;
		ncap_ncode_next_token(p);
		if (p->cur.type != TOK_WORD || !ncap_ncode_parse_u8(p->cur.text, &pr)) {
			parse_err(p, "expected protocol number after 'proto'");
			return;
		}
		ncap_gennc_proto(p->ctx, 0, pr);
		ncap_ncode_next_token(p);
		break;
	}

	case TOK_ETHER: {
		uint16_t etype;
		nbpf_addr_t addr;
		nbpf_netmask_t mask;
		int af;

		memset(&addr, 0, sizeof(addr));
		ncap_ncode_next_token(p);
		if (p->cur.type != TOK_WORD || !ncap_ncode_parse_ethertype(p->cur.text, &etype)) {
			ncap_ncode_parse_err(p, "invalid ethertype '%s'", p->cur.text);
			return;
		}
		ncap_ncode_next_token(p);
		/* Optional IPv4 target address after ethertype (e.g. "src ether arp 10.0.0.1") */
		if (p->cur.type == TOK_WORD && ncap_ncode_parse_addr_cidr(p->cur.text, &af, &addr, &mask, false) && af == AF_INET) {
			ncap_ncode_next_token(p);
		}
		if (dir == 0) {
			if (p->in_group) {
				ncap_ncode_parse_err(p, "unqualified ether cannot be nested inside 'or'");
				return;
			}
			ncap_ncgen_group(p->ctx);
			ncap_gennc_ether(p->ctx, NCAP_MATCH_SRC, &addr, etype);
			ncap_gennc_ether(p->ctx, NCAP_MATCH_DST, &addr, etype);
			ncap_ncgen_endgroup(p->ctx);
		} else {
			ncap_gennc_ether(p->ctx, dir, &addr, etype);
		}
		break;
	}

	case TOK_HOST:
	case TOK_NET: {
		bool allow_cidr = (p->cur.type == TOK_NET);
		nbpf_addr_t addr;
		nbpf_netmask_t mask;
		int af;

		ncap_ncode_next_token(p);
		if (p->cur.type != TOK_WORD ||
		    !ncap_ncode_parse_addr_cidr(p->cur.text, &af, &addr, &mask, allow_cidr)) {
			parse_err(p, "invalid address '%s'", p->cur.text);
			return;
		}
		ncap_ncode_emit_addr_match(p, dir, af, &addr, mask);
		ncap_ncode_next_token(p);
		break;
	}

	case TOK_PORT: {
		uint16_t port;

		ncap_ncode_next_token(p);
		if (p->cur.type != TOK_WORD || !ncap_ncode_parse_u16(p->cur.text, &port)) {
			parse_err(p, "invalid port '%s'", p->cur.text);
			return;
		}
		ncap_ncode_emit_port_match(p, dir, local_proto, port, port);
		ncap_ncode_next_token(p);
		break;
	}

	case TOK_PORTRANGE: {
		char buf[128], *dash;
		uint16_t p1, p2;

		ncap_ncode_next_token(p);
		if (p->cur.type != TOK_WORD || strlen(p->cur.text) >= sizeof(buf)) {
			parse_err(p, "expected portrange -");
			return;
		}
		strcpy(buf, p->cur.text);
		dash = strchr(buf, '-');
		if (dash == NULL) {
			parse_err(p, "invalid portrange '%s'", p->cur.text);
			return;
		}
		*dash++ = '\0';
		if (!ncap_ncode_parse_u16(buf, &p1) || !ncap_ncode_parse_u16(dash, &p2) || p1 > p2) {
			parse_err(p, "invalid portrange bounds '%s'", p->cur.text);
			return;
		}
		ncap_ncode_emit_port_match(p, dir, local_proto, p1, p2);
		ncap_ncode_next_token(p);
		break;
	}

	case TOK_TABLE: {
		uint16_t raw_id;
		u_int tid;

		ncap_ncode_next_token(p);
		if (p->cur.type != TOK_WORD) {
			parse_err(p, "expected table name or id after 'table'");
			return;
		}
		if (ncap_ncode_parse_u16(p->cur.text, &raw_id)) {
			tid = raw_id;
		} else if (!ncap_table_lookup_id(p->cur.text, &tid)) {
			parse_err(p, "unknown table '%s'", p->cur.text);
			return;
		}

		if (dir == 0) {
			if (p->in_group) {
				parse_err(p, "unqualified table cannot be nested inside 'or'");
				return;
			}
			ncap_ncgen_group(p->ctx);
			ncap_gennc_tbl(p->ctx, NCAP_MATCH_SRC, tid);
			ncap_gennc_tbl(p->ctx, NCAP_MATCH_DST, tid);
			ncap_ncgen_endgroup(p->ctx);
		} else {
			ncap_gennc_tbl(p->ctx, dir, tid);
		}
		ncap_ncode_next_token(p);
		break;
	}

	case TOK_TCPFLAGS: {
		char buf[128], *slash;
		uint8_t tf, tf_mask;
		bool ok;

		ncap_ncode_next_token(p);
		if (p->cur.type != TOK_WORD || strlen(p->cur.text) >= sizeof(buf)) {
			ncap_ncode_parse_err(p, "expected tcpflags [/]");
			return;
		}
		strcpy(buf, p->cur.text);
		slash = strchr(buf, '/');
		if (slash != NULL) {
			*slash++ = '\0';
			tf = ncap_ncode_parse_tcp_flag_str(buf, &ok);
			if (!ok) {
				ncap_ncode_parse_err(p, "invalid tcp flags '%s'", buf);
				return;
			}
			tf_mask = ncap_ncode_parse_tcp_flag_str(slash, &ok);
			if (!ok) {
				ncap_ncode_parse_err(p, "invalid tcp flag mask '%s'", slash);
				return;
			}
		} else {
			tf = ncap_ncode_parse_tcp_flag_str(buf, &ok);
			if (!ok) {
				ncap_ncode_parse_err(p, "invalid tcp flags '%s'", buf);
				return;
			}
			tf_mask = tf;
		}
		ncap_gennc_tcpfl(p->ctx, tf, tf_mask);
		ncap_ncode_next_token(p);
		break;
	}

	case TOK_ICMPTYPE: {
		uint8_t itype;
		int icode = -1;

		ncap_ncode_next_token(p);
		if (p->cur.type != TOK_WORD || !ncap_ncode_parse_u8(p->cur.text, &itype)) {
			ncap_ncode_parse_err(p, "invalid icmp type '%s'", p->cur.text);
			return;
		}
		ncap_ncode_next_token(p);
		if (p->cur.type == TOK_CODE) {
			uint8_t c;
			ncap_ncode_next_token(p);
			if (p->cur.type != TOK_WORD || !ncap_ncode_parse_u8(p->cur.text, &c)) {
				ncap_ncode_parse_err(p, "invalid icmp code '%s'", p->cur.text);
				return;
			}
			icode = c;
			ncap_ncode_next_token(p);
		}
		if (local_proto == NCAP_MATCH_ICMP6)
			ncap_gennc_icmp6(p->ctx, itype, icode);
		else
			ncap_gennc_icmp(p->ctx, itype, icode);
		break;
	}

	/* Low-level RISC VM instructions matching nbpf_ncode.h */
	case TOK_MOVE: {
		uint32_t val;
		uint8_t reg;

		if (ncap_ncode_parse_val_reg(p, &val, &reg, "move"))
			ncap_gennc_move(p->ctx, val, reg);
		break;
	}
	case TOK_LW: {
		uint32_t len;
		uint8_t reg;

		if (ncap_ncode_parse_val_reg(p, &len, &reg, "lw"))
			ncap_gennc_lw(p->ctx, len, reg);
		break;
	}

	case TOK_ADVR: {
		ncap_ncode_next_token(p);
		if (p->cur.type != TOK_REG) {
			ncap_ncode_parse_err(p, "expected register R0..R3 after 'advr'");
			return;
		}
		ncap_gennc_advr(p->ctx, p->cur.reg);
		ncap_ncode_next_token(p);
		break;
	}

	case TOK_CMP: {
		uint32_t val;
		uint8_t reg;

		if (ncap_ncode_parse_val_reg(p, &val, &reg, "cmp"))
			ncap_gennc_cmp(p->ctx, val, reg);
		break;
	}

	case TOK_CMPR: {
		uint8_t r1, r2;
		ncap_ncode_next_token(p);
		if (p->cur.type != TOK_REG) {
			ncap_ncode_parse_err(p, "expected first register after 'cmpr'");
			return;
		}
		r1 = p->cur.reg;
		ncap_ncode_next_token(p);
		if (p->cur.type != TOK_REG) {
			ncap_ncode_parse_err(p, "expected second register after 'cmpr'");
			return;
		}
		r2 = p->cur.reg;
		ncap_gennc_cmpr(p->ctx, r1, r2);
		ncap_ncode_next_token(p);
		break;
	}

	case TOK_ADD: {
		uint32_t v;
		uint8_t r;

		if (ncap_ncode_parse_val_reg(p, &v, &r, "add"))
			ncap_gennc_alu(p->ctx, NBPF_OPCODE_ADD, v, r);
		break;
	}

	case TOK_SUB: {
		uint32_t v;
		uint8_t r;

		if (ncap_ncode_parse_val_reg(p, &v, &r, "sub"))
			ncap_gennc_alu(p->ctx, NBPF_OPCODE_SUB, v, r);
		break;
	}

	case TOK_MULT: {
		uint32_t v;
		uint8_t r;

		if (ncap_ncode_parse_val_reg(p, &v, &r, "mult"))
			ncap_gennc_alu(p->ctx, NBPF_OPCODE_MULT, v, r);
		break;
	}

	case TOK_DIV: {
		uint32_t v;
		uint8_t r;

		if (ncap_ncode_parse_val_reg(p, &v, &r, "div"))
			ncap_gennc_alu(p->ctx, NBPF_OPCODE_DIV, v, r);
		break;
	}

	case TOK_NOT: {
		uint32_t v;
		uint8_t r;

		if (ncap_ncode_parse_val_reg(p, &v, &r, "not"))
			ncap_gennc_alu(p->ctx, NBPF_OPCODE_NOT, v, r);
		break;
	}

	case TOK_ANDB: {
		uint32_t v;
		uint8_t r;

		if (parse_val_reg(p, &v, &r, "andb"))
			ncap_gennc_alu(p->ctx, NBPF_OPCODE_AND, v, r);
		break;
	}

	case TOK_ORB: {
		uint32_t v;
		uint8_t r;

		if (ncap_ncode_parse_val_reg(p, &v, &r, "orb"))
			ncap_gennc_alu(p->ctx, NBPF_OPCODE_OR, v, r);
		break;
	}

	case TOK_XORB: {
		uint32_t v;
		uint8_t r;

		if (ncap_ncode_parse_val_reg(p, &v, &r, "xorb"))
			ncap_gennc_alu(p->ctx, NBPF_OPCODE_XOR, v, r);
		break;
	}

	case TOK_SLL: {
		uint32_t v;
		uint8_t r;

		if (ncap_ncode_parse_val_reg(p, &v, &r, "sll"))
			ncap_gennc_alu(p->ctx, NBPF_OPCODE_SLL, v, r);
		break;
	}

	case TOK_SRL: {
		uint32_t v;
		uint8_t r;

		if (ncap_ncode_parse_val_reg(p, &v, &r, "srl"))
			ncap_gennc_alu(p->ctx, NBPF_OPCODE_SRL, v, r);
		break;
	}

	default:
		ncap_ncode_parse_err(p, "unexpected token '%s'", p->cur.text);
		break;
	}
}

/*
 • Top-level helper: compiles a pcap-like filter string into n->ncode.
 • Returns 0 on success, -1 on error (with details in n->errbuf).
 */
int
ncap_ncode_compile(ncap_t *n, const char *expr)
{
	ncap_parser_t p;
	void *code;
	size_t sz;

	memset(&p, 0, sizeof(p));
	p.ncap = n;
	p.ctx = ncap_ncgen_create();
	p.src = expr;
	ncap_ncode_next_token(&p);
	if (p.cur.type == TOK_EOF) {
		/* Empty filter: match everything (just RET 0x0) */
		code = ncap_ncgen_complete(p.ctx, &sz);
		n->ncode.nbf_insns = code;
		n->ncode.nbf_len = sz / sizeof(uint32_t);
		return 0;
	}
	while (!p.failed && p.cur.type != TOK_EOF) {
		/* Handle parenthesized OR group: (prim1 or prim2 or ...) */
		if (p.cur.type == TOK_LPAREN) {
			ncap_ncode_next_token(&p);
			ncap_ncgen_group(p.ctx);
			p.in_group = true;
			ncap_ncode_parse_primitive(&p);
			while (!p.failed && p.cur.type == TOK_OR) {
				ncap_ncode_next_token(&p);
				ncap_ncode_parse_primitive(&p);
			}
			if (!p.failed && p.cur.type != TOK_RPAREN) {
				ncap_ncode_parse_err(&p, "expected ')' at end of group, got '%s'",
						p.cur.text);
			}
			if (!p.failed) {
				ncap_ncode_next_token(&p);
				ncap_ncgen_endgroup(p.ctx);
				p.in_group = false;
			}
		} else {
			ncap_ncode_parse_primitive(&p);
		}
		if (p.failed || p.cur.type == TOK_EOF)
			break;
		if (p.cur.type == TOK_AND) {
			ncap_ncode_next_token(&p);
			if (p.cur.type == TOK_EOF) {
				ncap_ncode_parse_err(&p, "trailing 'and'");
				break;
			}
		} else {
			ncap_ncode_parse_err(&p, "expected 'and' or end of expression, got '%s'",
					p.cur.text);
			break;
		}
	}
	if (p.failed) {
		if (p.in_group) {
			ncap_ncgen_endgroup(p.ctx);
		}
		/* Clean up ctx on failure */
		code = ncap_ncgen_complete(p.ctx, &sz);
		free(code);
		return -1;
	}
	code = ncap_ncgen_complete(p.ctx, &sz);
	n->ncode.nbf_insns = code;
	n->ncode.nbf_len = (sz / sizeof(uint32_t));
	return 0;
}

#ifdef notyet
static int
ncap_ncode_compile1(ncap_t *n, ncap_ctx_t *ctx, struct nbpf_program *program, ncap_parser_t *p, const char *expr)
{
	void *code;
	size_t sz;

	p = (ncap_parser_t *)zalloc(sizeof(*p));
	if (p == NULL) {
		return (-1);
	}
	memset(p, 0, sizeof(*p));
	p->ncap = n;
	p->ctx = ctx;
	p->src = expr;
	ncap_ncode_next_token(p);
	if (p->cur.type == TOK_EOF) {
		/* Empty filter: match everything (just RET 0x0) */
		code = ncap_ncgen_complete(ctx, &sz);
		program->nbf_insns = code;
		program->nbf_len = (sz / sizeof(uint32_t));
		return (0);
	}
	while (!p->failed && p->cur.type != TOK_EOF) {
		/* Handle parenthesized OR group: (prim1 or prim2 or ...) */
		if (p->cur.type == TOK_LPAREN) {
			ncap_ncode_next_token(p);
			ncap_ncgen_group(ctx);
			p->in_group = true;
			ncap_ncode_parse_primitive(p);
			while (!p->failed && p->cur.type == TOK_OR) {
				ncap_ncode_next_token(p);
				ncap_ncode_parse_primitive(p);
			}
			if (!p->failed && p->cur.type != TOK_RPAREN) {
				ncap_ncode_parse_err(p, "expected ')' at end of group, got '%s'",
						p->cur.text);
			}
			if (!p->failed) {
				ncap_ncode_next_token(p);
				ncap_ncgen_endgroup(ctx);
				p->in_group = false;
			}
		} else {
			ncap_ncode_parse_primitive(p);
		}
		if (p->failed || p->cur.type == TOK_EOF) {
			break;
		}
		if (p->cur.type == TOK_AND) {
			ncap_ncode_next_token(p);
			if (p->cur.type == TOK_EOF) {
				ncap_ncode_parse_err(p, "trailing 'and'");
				break;
			}
		} else {
			ncap_ncode_parse_err(p, "expected 'and' or end of expression, got '%s'",
					p->cur.text);
			break;
		}
	}
	if (p->failed) {
		if (p->in_group) {
			ncap_ncgen_endgroup(ctx);
		}
		/* Clean up ctx on failure */
		code = ncap_ncgen_complete(ctx, &sz);
		free(code);
		return (-1);
	}
	code = ncap_ncgen_complete(ctx, &sz);
	program->nbf_insns = code;
	program->nbf_len = (sz / sizeof(uint32_t));
	return (0);
}

int
ncap_ncode_compile(ncap_t *n, const char *expr)
{
	ncap_parser_t p = NULL;
	ncap_ctx_t *ctx = ncap_ncgen_create();
	int error;

	error = ncap_ncode_compile1(n, ctx, &n->ncode, &p, expr);
	if (error != 0) {
		return (error);
	}
	return (0);
}
#endif
