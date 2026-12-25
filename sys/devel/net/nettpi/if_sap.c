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
 */

#include <sys/cdefs.h>

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/errno.h>
#include <sys/malloc.h>
#include <sys/fnv_hash.h>
#include <sys/socket.h>
#include <sys/socketvar.h>
#include <sys/stddef.h>
#include <sys/queue.h>

#include <net/radix.h>

#include "if_sap.h"

static struct sap_tree sap_radix_tree;
static uint32_t sap_hashids[SAP_TABLE_MAX];

static struct sap_select sap_table[] = {
		/* 0 - AF_UNSPEC */
		{
				.ss_sid = SAP_SID_UNKNOWN,
				.ss_af = AF_UNSPEC,
				.ss_type =  { SAP_TYPE_UNKNOWN },
				.ss_subnet = { SAP_SUBNET_UNKNOWN },
				.ss_subtran = { SAP_SUBTRAN_UNKNOWN },
				.ss_class = { SAP_CLASS_UNKNOWN },
		},
		/* 1 - AF_INET */
		{
				.ss_sid = SAP_SID_INET4,
				.ss_af = AF_INET,
				.ss_type =  { SAP_TYPE_SIN4 },
				.ss_subnet = { SAP_SUBNET_IPV4, SAP_SUBNET_IPV6 },
				.ss_subtran = { SAP_SUBTRAN_TCP,  SAP_SUBTRAN_UDP },
				.ss_class = { SAP_CLASS_CONS, SAP_CLASS_CLNS },
		},
		/* 2 - AF_INET6 */
		{
				.ss_sid = SAP_SID_INET6,
				.ss_af = AF_INET6,
				.ss_type =  { SAP_TYPE_SIN6 },
				.ss_subnet = { SAP_SUBNET_IPV4, SAP_SUBNET_IPV6 },
				.ss_subtran = { SAP_SUBTRAN_TCP,  SAP_SUBTRAN_UDP },
				.ss_class = { SAP_CLASS_CONS, SAP_CLASS_CLNS },
		},
		/* 3 - AF_NS */
		{
				.ss_sid = SAP_SID_NS,
				.ss_af = AF_NS,
				.ss_type =  { SAP_TYPE_SNS },
				.ss_subnet = { SAP_SUBNET_IDP },
				.ss_subtran = { SAP_SUBTRAN_SPP },
				.ss_class = { SAP_CLASS_CLNS },
		},
		/* 4 - AF_ISO */
		{
				.ss_sid = SAP_SID_ISO,
				.ss_af = AF_ISO,
				.ss_type =  { SAP_TYPE_SISO },
				.ss_subnet = { SAP_SUBNET_CONS, SAP_SUBNET_CLNS, SAP_SUBNET_CLNP, SAP_SUBNET_ISIS, SAP_SUBNET_ESIS },
				.ss_subtran = { SAP_SUBTRAN_TP0, SAP_SUBTRAN_TP1, SAP_SUBTRAN_TP2, SAP_SUBTRAN_TP3, SAP_SUBTRAN_TP4 },
				.ss_class = { SAP_CLASS_CONS, SAP_CLASS_CLNS },
		},
		/* 5 - AF_CCITT */
		{
				.ss_sid = SAP_SID_X25,
				.ss_af = AF_CCITT,
				.ss_type =  { SAP_TYPE_SX25 },
				.ss_subnet = { SAP_SUBNET_X25 },
				.ss_subtran = { SAP_SUBTRAN_X25 },
				.ss_class = { SAP_CLASS_CONS },
		},
		/* 6 - AF_NATM */
		{
				.ss_sid = SAP_SID_ATM,
				.ss_af = AF_NATM,
				.ss_type =  { SAP_TYPE_SATM },
				.ss_subnet = { SAP_SUBNET_ATM },
				.ss_subtran = { SAP_SUBTRAN_ATM },
				.ss_class = { SAP_CLASS_CONS },
		},
		/* 7 - AF_IPX */
		{
				.ss_sid = SAP_SID_IPX,
				.ss_af = AF_IPX,
				.ss_type =  { SAP_TYPE_SIPX },
				.ss_subnet = { SAP_SUBNET_IPX },
				.ss_subtran = { SAP_SUBTRAN_SPX },
				.ss_class = { SAP_CLASS_CLNS },
		},
		/* 8 - AF_SNA */
		{
				.ss_sid = SAP_SID_SNA,
				.ss_af = AF_SNA,
				.ss_type =  { SAP_TYPE_SSNA },
				.ss_subnet = { SAP_SUBNET_SNA },
				.ss_subtran = { SAP_SUBTRAN_SNA },
				.ss_class = { SAP_CLASS_CLNS },
		},
		/* 9 - AF_MPLS */
		{
				.ss_sid = SAP_SID_MPLS,
				.ss_af = AF_MPLS,
				.ss_type = { SAP_TYPE_SMPLS },
				.ss_subnet = { SAP_SUBNET_MPLS },
				.ss_subtran = { SAP_SUBTRAN_MPLS },
				.ss_class = { SAP_CLASS_CONS, SAP_CLASS_CLNS },
		},
};

static struct radix_node_head *sap_radix_node_head(struct sap_tree *, int);
static struct radix_node *sap_radix_node_matchaddr(struct sap_tree *, struct sockaddr_sap *, int);
static struct sap_node *sap_hash_lookup(struct sap_tree *, long, long, long, int, int);
static void sap_apply_proto(struct sap_node *, long, long, long, int);
static void sap_set_mask(uint32_t *, long, int, int, int);
static void sap_set_id(uint32_t *, long, int, int);
static uint32_t sap_get_mask(long, int, int, int);
static uint32_t sap_get_id(long, int, int);
static bool_t sap_check(uint32_t, uint32_t, long, int, int);
static int sockaddr_sap_compare_type(const struct sockaddr_sap *, const struct sockaddr_sap *);
static int sockaddr_sap_compare_subnet(const struct sockaddr_sap *, const struct sockaddr_sap *);
static int sockaddr_sap_compare_subtran(const struct sockaddr_sap *, const struct sockaddr_sap *);
static int sockaddr_sap_compare_class(const struct sockaddr_sap *, const struct sockaddr_sap *);
static int sap_addr_compare_addr(const struct sap_addr *, const struct sap_addr *);
static int sap_addr_compare_addrlen(const struct sap_addr *, const struct sap_addr *);
static struct sap_select *sap_selector_create(int);
static void sap_select_selector_setup(void);
static int sap_select_compare_sid(struct sap_select *, struct sap_select *);
static int sap_select_compare_af(struct sap_select *, struct sap_select *);
static int sap_select_compare_selector(struct sap_select *, struct sap_select *);
static uint32_t sap_hash(long, long, long, int);
static uint32_t fnv1a_triple32(const void *, size_t);

/* Hash bucket on (type, sid) so nodes with multiple subnet/subtran/class bits
 * remain discoverable in a single bucket without re-linking st_hash. */
#define SAPHASH(tree, type, sid) \
	(&(tree)->st_hashtbl[(sap_get_id((type), SAP_TYPE_UNKNOWN, SAP_TYPE_MAX) ^ \
	    (uint32_t)(sid)) & (tree)->st_hash])

struct sap_tree *
sap_default_tree(void)
{
	return (&sap_radix_tree);
}

int
sap_init(struct sap_tree *tree)
{
	int sid, off;

	if (tree == NULL) {
		tree = &sap_radix_tree;
	}

	bzero(tree, sizeof(*tree));
	LIST_INIT(&tree->st_endpoints);

	tree->st_hashtbl = hashinit(SAPLEN, M_IFSAP, &tree->st_hash);
	if (tree->st_hashtbl == NULL) {
		return (ENOMEM);
	}

	off = offsetof(struct sockaddr_sap, sasap_type) * NBBY;
	for (sid = 0; sid < SAP_RADIX_MAX; sid++) {
		if (!rn_inithead((void **)&tree->st_tree[sid], off)) {
			return (ENOMEM);
		}
	}
	return (0);
}

int
sap_class_select(int clazz)
{
	int select = -1;

	switch (clazz) {
	case SAP_CLASS_CONS:
		select = SAP_CLASS_CONS;
		break;
	case SAP_CLASS_CLNS:
		select = SAP_CLASS_CLNS;
		break;
	case SAP_CLASS_UNKNOWN:
		/* FALLTHROUGH */
	default:
		select = SAP_CLASS_UNKNOWN;
		break;
	}
	return (select);
}

long
sap_type_select(long type)
{
	long select = -1;

	switch (type) {
	case SAP_TYPE_SIN4:
		select = SAP_TYPE_SIN4;
		break;
	case SAP_TYPE_SIN6:
		select = SAP_TYPE_SIN6;
		break;
	case SAP_TYPE_SNS:
		select = SAP_TYPE_SNS;
		break;
	case SAP_TYPE_SISO:
		select = SAP_TYPE_SISO;
		break;
	case SAP_TYPE_SX25:
		select = SAP_TYPE_SX25;
		break;
	case SAP_TYPE_SATM:
		select = SAP_TYPE_SATM;
		break;
	case SAP_TYPE_SIPX:
		select = SAP_TYPE_SIPX;
		break;
	case SAP_TYPE_SSNA:
		select = SAP_TYPE_SSNA;
		break;
	case SAP_TYPE_SMPLS:
		select = SAP_TYPE_SMPLS;
		break;
	case SAP_TYPE_UNKNOWN:
		/* FALLTHROUGH */
	default:
		select = SAP_TYPE_UNKNOWN;
		break;
	}
	return (select);
}

long
sap_subnet_select(long subnet)
{
	long select = -1;

	switch (subnet) {
	case SAP_SUBNET_IPV4:
		select = SAP_SUBNET_IPV4;
		break;
	case SAP_SUBNET_IPV6:
		select = SAP_SUBNET_IPV6;
		break;
	case SAP_SUBNET_IDP:
		select = SAP_SUBNET_IDP;
		break;
	case SAP_SUBNET_CONS:
		select = SAP_SUBNET_CONS;
		break;
	case SAP_SUBNET_CLNS:
		select = SAP_SUBNET_CLNS;
		break;
	case SAP_SUBNET_CLNP:
		select = SAP_SUBNET_CLNP;
		break;
	case SAP_SUBNET_ISIS:
		select = SAP_SUBNET_ISIS;
		break;
	case SAP_SUBNET_ESIS:
		select = SAP_SUBNET_ESIS;
		break;
	case SAP_SUBNET_X25:
		select = SAP_SUBNET_X25;
		break;
	case SAP_SUBNET_ATM:
		select = SAP_SUBNET_ATM;
		break;
	case SAP_SUBNET_IPX:
		select = SAP_SUBNET_IPX;
		break;
	case SAP_SUBNET_SNA:
		select = SAP_SUBNET_SNA;
		break;
	case SAP_SUBNET_MPLS:
		select = SAP_SUBNET_MPLS;
		break;
	case SAP_SUBNET_UNKNOWN:
		/* FALLTHROUGH */
	default:
		select = SAP_SUBNET_UNKNOWN;
		break;
	}
	return (select);
}

long
sap_subtran_select(long subtran)
{
	long select = -1;

	switch (subtran) {
	case SAP_SUBTRAN_TCP:
		select = SAP_SUBTRAN_TCP;
		break;
	case SAP_SUBTRAN_UDP:
		select = SAP_SUBTRAN_UDP;
		break;
	case SAP_SUBTRAN_TP0:
		select = SAP_SUBTRAN_TP0;
		break;
	case SAP_SUBTRAN_TP1:
		select = SAP_SUBTRAN_TP1;
		break;
	case SAP_SUBTRAN_TP2:
		select = SAP_SUBTRAN_TP2;
		break;
	case SAP_SUBTRAN_TP3:
		select = SAP_SUBTRAN_TP3;
		break;
	case SAP_SUBTRAN_TP4:
		select = SAP_SUBTRAN_TP4;
		break;
	case SAP_SUBTRAN_SPP:
		select = SAP_SUBTRAN_SPP;
		break;
	case SAP_SUBTRAN_X25:
		select = SAP_SUBTRAN_X25;
		break;
	case SAP_SUBTRAN_ATM:
		select = SAP_SUBTRAN_ATM;
		break;
	case SAP_SUBTRAN_SPX:
		select = SAP_SUBTRAN_SPX;
		break;
	case SAP_SUBTRAN_SNA:
		select = SAP_SUBTRAN_SNA;
		break;
	case SAP_SUBTRAN_MPLS:
		select = SAP_SUBTRAN_MPLS;
		break;
	case SAP_SUBTRAN_UNKNOWN:
		/* FALLTHROUGH */
	default:
		select = SAP_SUBTRAN_UNKNOWN;
		break;
	}
	return (select);
}

/*
 * Parent sap_endpoint management
 */

/*
 * Allocate and register a logical multi-AF SAP endpoint.
 */
struct sap_endpoint *
sap_endpoint_create(struct sap_tree *tree, uint32_t ep_id, struct socket *so, void *priv)
{
	struct sap_endpoint *ep;

	if (tree == NULL) {
		tree = &sap_radix_tree;
	}

	MALLOC(ep, struct sap_endpoint *, sizeof(*ep), M_IFSAP, M_WAITOK | M_ZERO);
	TAILQ_INIT(&ep->se_nodes);
	ep->se_id = ep_id;
	ep->se_so = so;
	ep->se_priv = priv;

	LIST_INSERT_HEAD(&tree->st_endpoints, ep, se_list);
	return (ep);
}

/*
 * Attach a new address family binding (e.g., AF_INET, AF_INET6, AF_ISO, AF_CCITT)
 * to an existing logical sap_endpoint. Allocates a dedicated child sap_node and
 * inserts it into the corresponding per-SID radix tree.
 */
int
sap_endpoint_insert(struct sap_tree *tree, struct sap_endpoint *ep,
    struct sockaddr_sap *sasap, uint8_t prefix_octets, long type, long subnet, long subtran, int clazz, int sid)
{
	struct sap_node *node;
	int error;

	if (tree == NULL) {
		tree = &sap_radix_tree;
	}

	if ((ep == NULL) || (sasap == NULL)) {
		return (EINVAL);
	}

	MALLOC(node, struct sap_node *, sizeof(*node), M_IFSAP, M_WAITOK | M_ZERO);
	node->st_ep = ep;

	error = sap_insert(tree, node, sasap, prefix_octets, type, subnet, subtran, clazz, sid);
	if (error != 0) {
		FREE(node, M_IFSAP);
		return (error);
	}

	TAILQ_INSERT_TAIL(&ep->se_nodes, node, st_ep_link);
	ep->se_af_mask |= SAP_BIT(sid);
	ep->se_nodecnt++;
	return (0);
}

/*
 * Remove and free all child nodes for a given address family from an endpoint.
 */
int
sap_endpoint_remove(struct sap_tree *tree, struct sap_endpoint *ep, int sid)
{
	struct sap_node *node, *next;
	int removed = 0;

	if (tree == NULL) {
		tree = &sap_radix_tree;
	}

	if (ep == NULL) {
		return (EINVAL);
	}

	for (node = TAILQ_FIRST(&ep->se_nodes); node != NULL; node = next) {
		next = TAILQ_NEXT(node, st_ep_link);
		if (node->st_sid == sid) {
			TAILQ_REMOVE(&ep->se_nodes, node, st_ep_link);
			sap_remove(tree, node);
			FREE(node, M_IFSAP);
			ep->se_nodecnt--;
			removed++;
		}
	}

	if (removed == 0) {
		return (ENOENT);
	}
	ep->se_af_mask &= ~SAP_BIT(sid);
	return (0);
}

/*
 * Find the child sap_node for a specific address family on an endpoint.
 */
struct sap_node *
sap_endpoint_find(const struct sap_endpoint *ep, int sid)
{
	struct sap_node *node;

	if (ep == NULL) {
		return (NULL);
	}

	if (!SAP_HAS_BIT(ep->se_af_mask, sid)) {
		return (NULL);
	}

	TAILQ_FOREACH(node, &ep->se_nodes, st_ep_link) {
		if (node->st_sid == sid) {
			return (node);
		}
	}
	return (NULL);
}

/*
 * Lookup a packet/bind sockaddr_sap in the radix tree and return its parent
 * logical sap_endpoint.
 */
struct sap_endpoint *
sap_endpoint_lookup(struct sap_tree *tree, struct sockaddr_sap *sasap, long type,
    long subnet, long subtran, int clazz, int sid)
{
	struct sap_node *node;

	node = sap_lookup(tree, sasap, type, subnet, subtran, clazz, sid);
	if (node != NULL) {
		return (node->st_ep);
	}
	return (NULL);
}
/*
 * Unlink all per-AF radix nodes owned by ep across every radix tree and free ep.
 */
void
sap_endpoint_destroy(struct sap_tree *tree, struct sap_endpoint *ep)
{
	struct sap_node *node;

	if (tree == NULL) {
		tree = &sap_radix_tree;
	}
	if (ep == NULL) {
		return;
	}

	while ((node = TAILQ_FIRST(&ep->se_nodes)) != NULL) {
		TAILQ_REMOVE(&ep->se_nodes, node, st_ep_link);
		sap_remove(tree, node);
		FREE(node, M_IFSAP);
	}

	LIST_REMOVE(ep, se_list);
	FREE(ep, M_IFSAP);
}

int
sap_endpoint_insert_af(struct sap_tree *tree, struct sap_endpoint *ep, struct sockaddr_sap *sasap, uint8_t prefix_octets, int af)
{
	long type, subnet, subtran;
	int sid, clazz;

	if (sasap == NULL) {
		return (EINVAL);
	}

	sid = sap_select_af_to_sid(af);
	if (sid <= SAP_SID_UNKNOWN || sid >= SAP_SID_MAX) {
		return (EAFNOSUPPORT);
	}

	type = sap_select_lookup_type(sid, af, sasap->sasap_type);
	subnet = sap_select_lookup_subnet(sid, af, sasap->sasap_subnet);
	subtran = sap_select_lookup_subtran(sid, af, sasap->sasap_subtran);
	clazz = sap_select_lookup_class(sid, af, sasap->sasap_class);

	if ((type == SAP_TYPE_UNKNOWN) ||
			(subnet == SAP_SUBNET_UNKNOWN) ||
			(subtran == SAP_SUBTRAN_UNKNOWN) ||
			(clazz == SAP_CLASS_UNKNOWN)) {
		return (EPROTONOSUPPORT);
	}
	return (sap_endpoint_insert(tree, ep, sasap, prefix_octets, type, subnet, subtran, clazz, sid));
}

int
sap_endpoint_remove_af(struct sap_tree *tree, struct sap_endpoint *ep, int af)
{
	int sid;

	sid = sap_select_af_to_sid(af);
	return (sap_endpoint_remove(tree, ep, sid));
}

struct sap_node *
sap_endpoint_find_af(const struct sap_endpoint *ep, int af)
{
	int sid;

	sid = sap_select_af_to_sid(af);
	return (sap_endpoint_find(ep, sid));
}

struct sap_endpoint *
sap_endpoint_lookup_af(struct sap_tree *tree, struct sockaddr_sap *sasap, int af)
{
	long type, subnet, subtran;
	int sid, clazz;

	if (sasap == NULL) {
		return (EINVAL);
	}

	sid = sap_select_af_to_sid(af);
	if (sid <= SAP_SID_UNKNOWN || sid >= SAP_SID_MAX) {
		return (NULL);
	}
	type = sap_select_lookup_type(sid, af, sasap->sasap_type);
	subnet = sap_select_lookup_subnet(sid, af, sasap->sasap_subnet);
	subtran = sap_select_lookup_subtran(sid, af, sasap->sasap_subtran);
	clazz = sap_select_lookup_class(sid, af, sasap->sasap_class);
	return (sap_endpoint_lookup(tree, sasap, type, subnet, subtran, clazz, sid));
}

/*
 * Build a radix mask for sockaddr_sap.
 * prefix_octets: number of significant address octets in saa_addr (0..SAPLEN).
 * match_proto_fields: if non-zero, also masks sasap_type/subnet/subtran/class;
 *                     if zero, wildcards protocol fields and matches only address prefix.
 */
void
sap_build_mask(struct sockaddr_sap *mask, uint8_t prefix_octets, int match_proto_fields)
{
	uint8_t total_len;

	if (mask == NULL) {
		return;
	}
	if (prefix_octets > SAPLEN) {
		prefix_octets = SAPLEN;
	}

	bzero(mask, sizeof(*mask));
	total_len = (uint8_t)(offsetof(struct sockaddr_sap, sasap_addr.saa_addr[0]) + prefix_octets);
	mask->sasap_len = total_len;
	mask->sasap_family = 0xff;

	if (match_proto_fields) {
		memset(&mask->sasap_type, 0xff, sizeof(mask->sasap_type));
		memset(&mask->sasap_subnet, 0xff, sizeof(mask->sasap_subnet));
		memset(&mask->sasap_subtran, 0xff, sizeof(mask->sasap_subtran));
		memset(&mask->sasap_class, 0xff, sizeof(mask->sasap_class));
	}

	if (prefix_octets > 0) {
		mask->sasap_addr.saa_addrlen = 0xff;
		memset(mask->sasap_addr.saa_addr, 0xff, prefix_octets);
	}
}

static struct radix_node_head *
sap_radix_node_head(struct sap_tree *tree, int sid)
{
	if ((tree == NULL) || (sid < 0) || (sid >= SAP_RADIX_MAX)) {
		return (NULL);
	}
	return (tree->st_tree[sid]);
}

static struct radix_node *
sap_radix_node_matchaddr(struct sap_tree *tree, struct sockaddr_sap *sasap, int sid)
{
	struct radix_node_head *rnh;

	rnh = sap_radix_node_head(tree, sid);
	if ((rnh == NULL) || (sasap == NULL)) {
		return (NULL);
	}
	sasap->sasap_len = sockaddr_sap_calc_len(sasap);
	return (rnh->rnh_matchaddr(sasap, rnh));
}

static struct sap_node *
sap_hash_lookup(struct sap_tree *tree, long type, long subnet, long subtran, int clazz, int sid)
{
	struct sap_head *head;
	struct sap_node *sap;

	if (tree == NULL || tree->st_hashtbl == NULL) {
		return (NULL);
	}
	head = SAPHASH(tree, type, sid);
	LIST_FOREACH(sap, head, st_hash) {
		if ((sap->st_sid == sid) &&
		    sap_id_check(sap, type, subnet, subtran, clazz) == 0) {
			return (sap);
		}
	}
	return (NULL);
}

static void
sap_apply_proto(struct sap_node *sap, long type, long subnet, long subtran, int clazz)
{
	int append = sap->st_in_radix;

	if (!append) {
		/* type_id */
		sap_set_id(&sap->st_type_id, type, SAP_TYPE_UNKNOWN, SAP_TYPE_MAX);
		/* subnet_id */
		sap_set_id(&sap->st_subnet_id, subnet, SAP_SUBNET_UNKNOWN, SAP_SUBNET_MAX);
		/* subtran_id */
		sap_set_id(&sap->st_subtran_id, subtran, SAP_SUBTRAN_UNKNOWN, SAP_SUBTRAN_MAX);
		/* class_id */
		sap_set_id(&sap->st_class_id, clazz, SAP_CLASS_UNKNOWN, SAP_CLASS_MAX);
	}
	/* type_mask */
	sap_set_mask(&sap->st_type_mask, type, SAP_TYPE_UNKNOWN, SAP_TYPE_MAX, append);
	/* subnet_mask */
	sap_set_mask(&sap->st_subnet_mask, subnet, SAP_SUBNET_UNKNOWN, SAP_SUBNET_MAX, append);
	/* subtran_mask */
	sap_set_mask(&sap->st_subtran_mask, subtran, SAP_SUBTRAN_UNKNOWN, SAP_SUBTRAN_MAX, append);
	/* class_mask */
	sap_set_mask(&sap->st_class_mask, clazz, SAP_CLASS_UNKNOWN, SAP_CLASS_MAX, append);
}

int
sap_insert(struct sap_tree *tree, struct sap_node *sap, struct sockaddr_sap *sasap, uint8_t prefix_octets, long type, long subnet, long subtran, int clazz, int sid)
{
	struct radix_node_head *rnh;
	struct radix_node *rn;
	struct sap_head *head;
	int error;

	if (tree == NULL) {
		tree = &sap_radix_tree;
	}
	if (sap == NULL || sasap == NULL) {
		return (EINVAL);
	}
	rnh = sap_radix_node_head(tree, sid);
	if ((rnh == NULL) || (tree->st_hashtbl == NULL)) {
		return (EINVAL);
	}
	if (sap->st_in_radix) {
		if (sap->st_sid != sid) {
			return (EINVAL);
		}
		sap_apply_proto(sap, type, subnet, subtran, clazz);
		return (0);
	}
	bzero(sap->st_nodes, sizeof(sap->st_nodes));
	bcopy(sasap, &sap->st_key, sizeof(*sasap));
	sap->st_key.sasap_type = sap_type_select(type);
	sap->st_key.sasap_len = sockaddr_sap_calc_len(&sap->st_key);
	sap_build_mask(&sap->st_mask, prefix_octets, 0);
	memset(&sap->st_mask.sasap_type, 0xff, sizeof(sap->st_mask.sasap_type));
	rn = rnh->rnh_addaddr(&sap->st_key, &sap->st_mask, rnh, sap->st_nodes);
	if (rn == NULL) {
		return (EEXIST);
	}
	sap->st_sasap = sasap;
	sap->st_sid = sid;
	sap_apply_proto(sap, type, subnet, subtran, clazz);
	sap->st_in_radix = 1;

	head = SAPHASH(tree, type, sid);
	LIST_INSERT_HEAD(head, sap, st_hash);
	sap->st_in_hash = 1;
	return (0);
}

void
sap_delete(struct sap_tree *tree, struct sap_node *sap)
{
	struct radix_node_head *rnh;

	if (tree == NULL) {
		tree = &sap_radix_tree;
	}
	if (sap == NULL) {
		return;
	}
	if (sap->st_in_radix) {
		rnh = sap_radix_node_head(tree, sap->st_sid);
		if (rnh != NULL) {
			rnh->rnh_deladdr(&sap->st_key, &sap->st_mask, rnh);
		}
		sap->st_in_radix = 0;
	}
	if (sap->st_in_hash) {
		LIST_REMOVE(sap, st_hash);
		sap->st_in_hash = 0;
	}
}

struct sap_node *
sap_lookup(struct sap_tree *tree, struct sockaddr_sap *sasap, long type, long subnet, long subtran, int clazz, int sid)
{
	struct radix_node *rn;
	struct sap_node *sap;

	if (tree == NULL) {
		tree = &sap_radix_tree;
	}

	/* 1. Longest-prefix radix match on sockaddr_sap */
	if (sasap != NULL) {
		rn = sap_radix_node_matchaddr(tree, sasap, sid);
		if (rn != NULL && (rn->rn_flags & RNF_ROOT) == 0) {
			sap = (struct sap_node *)rn;
			if (sap_id_check(sap, type, subnet, subtran, clazz) == 0) {
				return (sap);
			}
		}
	}
	/* 2. Fallback hash lookup by protocol selector tuple */
	return (sap_hash_lookup(tree, type, subnet, subtran, clazz, sid));
}

int
sap_acknowledge(struct sockaddr_sap *sasap, struct sap_addr *sapa, long type, long subnet, long subtran, int clazz, int sid)
{
	struct sap_node *sap;
	int error;

	sap = sap_lookup(&sap_radix_tree, sasap, type, subnet, subtran, clazz, sid);
	if (sap == NULL) {
		return (ENOENT);
	}

	if ((sap->st_sasap != NULL) && (sasap != NULL)) {
		error = sockaddr_sap_compare(sap->st_sasap, sasap);
		if (error != 0) {
			return (error);
		}
	}

	if ((sap->st_sapa != NULL) && (sapa != NULL)) {
		error = sap_addr_compare(sap->st_sapa, sapa);
		if (error != 0) {
			return (error);
		}
	}
	return (sap_id_check(sap, type, subnet, subtran, clazz));
}

static void
sap_set_mask(uint32_t *mask, long val, int min, int max, int in_radix)
{
    if ((val > min) && (val < max)) {
		if (in_radix) {
			*mask |= SAP_BIT(val);
		} else {
			*mask = SAP_BIT(val);
		}
    } else if (!in_radix) {
        *mask = 0;
    }
}

static void
sap_set_id(uint32_t *id, long val, int min, int max)
{
	uint32_t v;

	if ((val > min) && (val < max)) {
		v = (uint32_t)val;
		*id = fnv1a_triple32(&v, sizeof(v));
	} else {
		*id = 0;
	}
}

static uint32_t
sap_get_mask(long val, int min, int max, int in_radix)
{
	uint32_t mask = 0;

	sap_set_mask(&mask, val, min, max, in_radix);
	return (mask);
}

static uint32_t
sap_get_id(long val, int min, int max)
{
	uint32_t id = 0;

	sap_set_id(&id, val, min, max);
	return (id);
}

static bool_t
sap_check(uint32_t mask, uint32_t id, long val, int min, int max)
{
	if ((val > min) && (val < max) && !SAP_HAS_BIT(mask, val) && (id != sap_get_id(val, min, max))) {
		return (TRUE);
	}
	return (FALSE);
}

int
sap_id_check(const struct sap_node *sap, long type, long subnet, long subtran, int clazz)
{
	if (sap == NULL) {
		return (EINVAL);
	}
	if (sap_check(sap->st_type_mask, sap->st_type_id, type, SAP_TYPE_UNKNOWN, SAP_TYPE_MAX)) {
		return (EPROTOTYPE);
	}
	if (sap_check(sap->st_subnet_mask, sap->st_subnet_id, subnet, SAP_SUBNET_UNKNOWN, SAP_SUBNET_MAX)) {
		return (EPROTONOSUPPORT);
	}
	if (sap_check(sap->st_subtran_mask, sap->st_subtran_id, subtran, SAP_SUBTRAN_UNKNOWN, SAP_SUBTRAN_MAX)) {
		return (EPROTONOSUPPORT);
	}
	if (sap_check(sap->st_class_mask, sap->st_class_id, clazz, SAP_CLASS_UNKNOWN, SAP_CLASS_MAX)) {
		return (EOPNOTSUPP);
	}
	return (0);
}

/*
 * sockaddr_sap functions
 */
uint8_t
sockaddr_sap_calc_len(const struct sockaddr_sap *sasap)
{
	uint8_t alen = sasap->sasap_addr.saa_addrlen;

	if (alen > SAPLEN) {
		alen = SAPLEN;
	}
	return ((uint8_t)(offsetof(struct sockaddr_sap, sasap_addr.saa_addr[0]) + alen));
}

void
sockaddr_sap_init(struct sockaddr_sap *sasap, sa_family_t family, long type, long subnet, long subtran, int clazz)
{
	if (sasap == NULL) {
		return;
	}
	bzero(sasap, sizeof(*sasap));
	sasap->sasap_family = family;
	sasap->sasap_type = sap_type_select(type);
	sasap->sasap_subnet = sap_subnet_select(subnet);
	sasap->sasap_subtran = sap_subtran_select(subtran);
	sasap->sasap_class = sap_class_select(clazz);
	sasap->sasap_len = sockaddr_sap_calc_len(sasap);
}

static int
sockaddr_sap_compare_type(const struct sockaddr_sap *a, const struct sockaddr_sap *b)
{
	if (a->sasap_type > b->sasap_type) {
		return (-1);
	} else if (a->sasap_type < b->sasap_type) {
		return (1);
	} else {
		return (0);
	}
}

static int
sockaddr_sap_compare_subnet(const struct sockaddr_sap *a, const struct sockaddr_sap *b)
{
	if (a->sasap_subnet > b->sasap_subnet) {
		return (-1);
	} else if (a->sasap_subnet < b->sasap_subnet) {
		return (1);
	} else {
		return (0);
	}
}

static int
sockaddr_sap_compare_subtran(const struct sockaddr_sap *a, const struct sockaddr_sap *b)
{
	if (a->sasap_subtran > b->sasap_subtran) {
		return (-1);
	} else if (a->sasap_subtran < b->sasap_subtran) {
		return (1);
	} else {
		return (0);
	}
}

static int
sockaddr_sap_compare_class(const struct sockaddr_sap *a, const struct sockaddr_sap *b)
{
	if (a->sasap_class > b->sasap_class) {
		return (-1);
	} else if (a->sasap_class < b->sasap_class) {
		return (1);
	} else {
		return (0);
	}
}

/*
 * sockaddr_nsap_compare:
 * - compares type, subnet, subtran, class and sap_addr.
 * returns -1 if a, 1 if b and 0 if equal
 */
int
sockaddr_sap_compare(const struct sockaddr_sap *a, const struct sockaddr_sap *b)
{
	const struct sap_addr *aa, *bb;
	int error;

	aa = &a->sasap_addr;
	bb = &b->sasap_addr;

	if (a != b) {
		error = sockaddr_sap_compare_type(a, b);
		if (error != 0) {
			return (error);
		}
		error = sockaddr_sap_compare_subnet(a, b);
		if (error != 0) {
			return (error);
		}
		error = sockaddr_sap_compare_subtran(a, b);
		if (error != 0) {
			return (error);
		}
		error = sockaddr_sap_compare_class(a, b);
		if (error != 0) {
			return (error);
		}
		error = sap_addr_compare(aa, bb);
		if (error != 0) {
			return (error);
		}
	}
	return (0);
}

/*
 * sap_addr functions
 */
void
sap_addr_init(struct sap_addr *sapa, const void *addr, uint8_t addrlen)
{
	if (sapa == NULL) {
		return;
	}
	bzero(sapa, sizeof(*sapa));
	if ((addr != NULL) && (addrlen > 0)) {
		if (addrlen > SAPLEN) {
			addrlen = SAPLEN;
		}
		bcopy(addr, sapa->saa_addr, addrlen);
		sapa->saa_addrlen = addrlen;
	}
}

static int
sap_addr_compare_addr(struct sap_addr *a, struct sap_addr *b)
{
	if (bcmp(a->saa_addr, b->saa_addr, sizeof(a->saa_addr)) != 0) {
		return (1);
	}
	return (0);
}

static int
sap_addr_compare_addrlen(struct sap_addr *a, struct sap_addr *b)
{
	if (a->saa_addrlen > b->saa_addrlen) {
		return (-1);
	} else if (a->saa_addrlen < b->saa_addrlen) {
		return (1);
	} else {
		return (0);
	}
}

/*
 * sap_addr_compare:
 * - compares addr, addrlen.
 * returns -1 if a, 1 if b and 0 if equal
 */
int
sap_addr_compare(struct sap_addr *a, struct sap_addr *b)
{
	int error;

	if (a != b) {
		error = sap_addr_compare_addr(a, b);
		if (error != 0) {
			return (error);
		}
		error = sap_addr_compare_addrlen(a, b);
		if (error != 0) {
			return (error);
		}
	}
	return (0);
}

/*
 * sap_select functions
 */
static struct sap_select *
sap_selector_create(int idx)
{
	struct sap_select *select;

	select = &sap_table[idx];
	if (select != NULL) {
		sap_hashids[idx] = sap_hash(select->ss_type[0], select->ss_subnet[0], select->ss_subtran[0], select->ss_class[0]);
		return (select);
	}
	return (NULL);
}

static void
sap_select_selector_setup(void)
{
	struct sap_select *select;
	int i;

	for (i = 1; i < SAP_TABLE_MAX; i++) {
		select = sap_selector_create(i);
	}
}

void
sap_select_init(struct sap_select *select, int sid, int af)
{
	struct sap_select *entry;

	if (select == NULL) {
		return;
	}

	bzero(select, sizeof(*select));
	entry = sap_select_lookup(sid, af);
	if (entry != NULL) {
		sap_select_selector_setup();
		entry->ss_selector[sid] = sap_hashids[sid];
		bcopy(entry, select, sizeof(*select));
	}
}

struct sap_select *
sap_select_lookup(int sid, int af)
{
	struct sap_select *select;

	if ((sid < 0) || (sid >= SAP_TABLE_MAX)) {
		return (NULL);
	}

	select = &sap_table[sid];
	if (select != NULL) {
		if ((select->ss_sid == sid) && (select->ss_af == af)) {
			return (select);
		}
	}
	return (NULL);
}

/*
 * sap item lookup:
 * search sap_array for sap_item
 * returns sap_item if found or -1 if not found.
 */
long
sap_item_lookup(long sap_item, const long *sap_array, int nelems)
{
	int i;

	for (i = 0; i < nelems; i++) {
		if (sap_array[i] == sap_item) {
			return (sap_item);
		}
	}
	return (-1);
}

long
sap_select_lookup_type(int sid, int af, long type)
{
	struct sap_select *select;
	long sap_type;

	select = sap_select_lookup(sid, af);
	if (select != NULL) {
		sap_type = sap_item_lookup(type, select->ss_type, SAP_TYPE_MAX);
		if (sap_type != sap_type_select(type)) {
			sap_type = SAP_TYPE_UNKNOWN;
		}
	}
	return (sap_type);
}

long
sap_select_lookup_subnet(int sid, int af, long subnet)
{
	struct sap_select *select;
	long sap_subnet;

	select = sap_select_lookup(sid, af);
	if (select != NULL) {
		sap_subnet = sap_item_lookup(subnet, select->ss_subnet, SAP_SUBNET_MAX);
		if (sap_subnet != sap_subnet_select(subnet)) {
			sap_subnet = SAP_SUBNET_UNKNOWN;
		}
	}
	return (sap_subnet);
}

long
sap_select_lookup_subtran(int sid, int af, long subtran)
{
	struct sap_select *select;
	long sap_subtran;

	select = sap_select_lookup(sid, af);
	if (select != NULL) {
		sap_subtran = sap_item_lookup(subtran, select->ss_subtran,
				SAP_SUBTRAN_MAX);
		if (sap_subtran != sap_subtran_select(subtran)) {
			sap_subtran = SAP_SUBTRAN_UNKNOWN;
		}
	}
	return (sap_subtran);
}

int
sap_select_lookup_class(int sid, int af, int clazz)
{
	struct sap_select *select;
	long sap_class;

	select = sap_select_lookup(sid, af);
	if (select != NULL) {
		sap_class = sap_item_lookup(clazz, select->ss_class, SAP_CLASS_MAX);
		if (sap_class != sap_class_select(clazz)) {
			sap_class = SAP_CLASS_UNKNOWN;
		}
	}
	return (sap_class);
}

uint32_t
sap_select_lookup_selector(struct sap_select *select, int sid)
{
	if ((select != NULL) && (sid >= SAP_SID_UNKNOWN) && (sid < SAP_SID_MAX)) {
		if (select->ss_selector[sid] == 0) {
			select->ss_selector[sid] = sap_hashids[sid];
		}
		return (select->ss_selector[sid]);
	}
	return (0);
}

/*
 * get sap select af from sid
 */
int
sap_select_sid_to_af(int sid)
{
    int sap_af = sap_table[sid].ss_af;
    return (sap_af);
}

/*
 * get sap select sid from af
 */
int
sap_select_af_to_sid(int af)
{
    int i, sap_sid;

    for (i = 0; i < SAP_TABLE_MAX; i++) {
        if (af == sap_table[i].ss_af) {
            sap_sid = i;
            break;
        }
    }
    return (sap_sid);
}

static int
sap_select_compare_sid(struct sap_select *a, struct sap_select *b)
{
	if (a->ss_sid > b->ss_sid) {
		return (-1);
	} else if (a->ss_sid < b->ss_sid) {
		return (1);
	} else {
		return (0);
	}
}

static int
sap_select_compare_af(struct sap_select *a, struct sap_select *b)
{
	if (a->ss_af > b->ss_af) {
		return (-1);
	} else if (a->ss_af < b->ss_af) {
		return (1);
	} else {
		return (0);
	}
}

static int
sap_select_compare_selector(struct sap_select *a, struct sap_select *b)
{
	if (a->ss_selector > b->ss_selector) {
		return (-1);
	} else if (a->ss_selector < b->ss_selector) {
		return (1);
	} else {
		return (0);
	}
}

/*
 * sap_select_compare:
 * - compares selector, sid and af.
 * returns -1 if a, 1 if b and 0 if equal
 */
int
sap_select_compare(struct sap_select *a, struct sap_select *b)
{
	int error;

	if (a != b) {
		error = sap_select_compare_sid(a, b);
		if (error != 0) {
			return (error);
		}
		error = sap_select_compare_af(a, b);
		if (error != 0) {
			return (error);
		}
		error = sap_select_compare_selector(a, b);
		if (error != 0) {
			return (error);
		}
	}
	return (0);
}

/*
 * sap hash functions
 */
static uint32_t
sap_hash(long type, long subnet, long subtran, int clazz)
{
	uint32_t sap_id, type_id, subnet_id, subtran_id, class_id, hash_id;
	int len = SAPLEN;

	/* type */
	sap_set_id(&type_id, type, SAP_TYPE_UNKNOWN, SAP_TYPE_MAX);
	/* subnet */
	sap_set_id(&subnet_id, subnet, SAP_SUBNET_UNKNOWN, SAP_SUBNET_MAX);
	/* subtran */
	sap_set_id(&subtran_id, subtran, SAP_SUBTRAN_UNKNOWN, SAP_SUBTRAN_MAX);
	/* class */
	sap_set_id(&class_id, clazz, SAP_CLASS_UNKNOWN, SAP_CLASS_MAX);

	if ((type_id == 0) || (subnet_id == 0) || (subtran_id == 0) || (class_id == 0)) {
        if (len != 1) {
            len = 1;
        }
    }
    hash_id = (type_id + (subnet_id + (len - 1)) + (subtran_id + (len - 2)) + (class_id + (len - 2))) - len;
    return (fnv1a_triple32(&hash_id, sizeof(hash_id)));
}

static uint32_t
fnv1a_triple32(const void *buf, size_t len)
{
	uint32_t hash;

	hash = fnva_32_buf(buf, len, FNV1_32_INIT);
	return (triple32(hash));
}
