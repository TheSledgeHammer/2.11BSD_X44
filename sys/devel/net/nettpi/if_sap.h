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

#ifndef _NET_IF_SAP_H_
#define _NET_IF_SAP_H_

/* malloctypes */
#define M_IFSAP 	103 	/* service access point */

#define SAPLEN 		64 		/* SAP MAX LEN */

/* sap class types */
enum sap_classes {
	/* unknown should alway be first */
	SAP_CLASS_UNKNOWN,
	/* iso (native) */
	/* Connection Oriented */
	SAP_CLASS_CONS,
	/* Connection-less Oriented */
	SAP_CLASS_CLNS,
	/* max should alway be last */
	SAP_CLASS_MAX
};

/* sap stack types (sockaddr names) */
enum sap_types {
	/* unknown should alway be first */
	SAP_TYPE_UNKNOWN,
	SAP_TYPE_SIN4,
	SAP_TYPE_SIN6,
	SAP_TYPE_SNS,
	SAP_TYPE_SISO,
	SAP_TYPE_SX25,
	SAP_TYPE_SATM,
	SAP_TYPE_SIPX,
	SAP_TYPE_SSNA,
	SAP_TYPE_SMPLS,
	/* max should alway be last */
	SAP_TYPE_MAX
};

/* sap subnet types (Network Layer Protocols) */
enum sap_subnets {
	/* unknown should alway be first */
	SAP_SUBNET_UNKNOWN,
	/* inet (v4 and v6) */
	SAP_SUBNET_IPV4,
	SAP_SUBNET_IPV6,
	/* iso (native) */
	SAP_SUBNET_CONS,
	SAP_SUBNET_CLNS,
	SAP_SUBNET_CLNP,
	SAP_SUBNET_ISIS,
	SAP_SUBNET_ESIS,
	/* xns */
	SAP_SUBNET_IDP,
	/* x25 */
	SAP_SUBNET_X25,
	/* atm */
	SAP_SUBNET_ATM,
	/* ipx */
	SAP_SUBNET_IPX,
	/* sna */
	SAP_SUBNET_SNA,
	/* mpls */
	SAP_SUBNET_MPLS,
	/* max should alway be last */
	SAP_SUBNET_MAX
};

/* sap subtran types (Transport Layer Protocols) */
enum sap_subtran {
	/* unknown should alway be first */
	SAP_SUBTRAN_UNKNOWN,
	/* inet (v4 and v6) */
	SAP_SUBTRAN_TCP,
	SAP_SUBTRAN_UDP,
	/* iso */
	SAP_SUBTRAN_TP0,
	SAP_SUBTRAN_TP1,
	SAP_SUBTRAN_TP2,
	SAP_SUBTRAN_TP3,
	SAP_SUBTRAN_TP4,
	/* xns */
	SAP_SUBTRAN_SPP,
	/* x25 */
	SAP_SUBTRAN_X25,
	/* atm */
	SAP_SUBTRAN_ATM,
	/* ipx */
	SAP_SUBTRAN_SPX,
	/* sna */
	SAP_SUBTRAN_SNA,
	/* mpls */
	SAP_SUBTRAN_MPLS,
	/* max should alway be last */
	SAP_SUBTRAN_MAX
};

/* sap select id's */
/* Note: Remember to update the corresponding sap_table
 * in if_sap.c, when adding or changing the order of
 * sap_sids. The sap_table is vital to if_sap.c working
 * correctly.
 */
enum sap_sids {
	SAP_SID_UNKNOWN,/* 0 - AF_UNSPEC */
	SAP_SID_INET4,	/* 1 - AF_INET */
	SAP_SID_INET6,	/* 2 - AF_INET6 */
	SAP_SID_NS,		/* 3 - AF_NS */
	SAP_SID_ISO,	/* 4 - AF_ISO */
	SAP_SID_X25, 	/* 5 - AF_CCITT */
	SAP_SID_ATM,	/* 6 - AF_NATM */
	SAP_SID_IPX,	/* 7 - AF_IPX */
	SAP_SID_SNA,	/* 8 - AF_SNA */
	SAP_SID_MPLS,	/* 9 - AF_MPLS */
	SAP_SID_MAX		/* 10 */
};

#define SAP_TABLE_MAX SAP_SID_MAX
#define SAP_RADIX_MAX SAP_TABLE_MAX

/* Protocol capability bitmask helpers (avoids duplicate list/radix inserts) */
#define SAP_BIT(x)				(1U << (x))
#define SAP_HAS_BIT(mask, x)	(((mask) & SAP_BIT(x)) != 0)

struct sap_select {
	uint32_t 		ss_selector[SAP_TABLE_MAX];		/* selector id cksum */
	int 			ss_sid;							/* sap select id */
	int 			ss_af;							/* address family */
	long 			ss_type[SAP_TYPE_MAX];			/* sockaddr array */
	long 			ss_subnet[SAP_SUBNET_MAX];		/* network protocol array */
	long	 		ss_subtran[SAP_SUBTRAN_MAX];	/* transport protocol array */
	int 			ss_class[SAP_CLASS_MAX];		/* connection orientation array */
};

/* service access point */
struct sap_addr {
	uint8_t			saa_addr[SAPLEN];		/* active address length (0..SAPLEN) */
	unsigned char 	saa_addrlen; 			/* address bytes */
};

struct sockaddr_sap {
	uint8_t			sasap_len;				/* total sockaddr length */
	sa_family_t		sasap_family;			/* address family (AF_SAP / AF_*) */
	long 			sasap_type;				/* stack type (address family) */
	long 			sasap_subnet;			/* subnet type (network layer protocols) */
	long 			sasap_subtran;			/* subtran type (transport layer protocols) */
	int 			sasap_class;			/* class type (connection or connection-less) */
	struct sap_addr sasap_addr;
};

struct sap_head;
struct sap_ep_nodelist;
struct sap_ep_list;
LIST_HEAD(sap_head, sap_node);
TAILQ_HEAD(sap_ep_nodelist, sap_node);
LIST_HEAD(sap_ep_list, sap_endpoint);

/* sap tree */
struct sap_tree {
	struct radix_node_head 	*st_tree[SAP_RADIX_MAX];	/* radix head per af */
	struct sap_head 		*st_hashtbl;				/* sap hashtable */
	u_long 					st_hash;					/* sap hash mask */
	struct sap_ep_list	 	st_endpoints;		 		/* registered logical endpoints */
};

/*
 * Logical multi-protocol SAP endpoint:
 * Groups distinct per-AF sap_node radix entries (e.g. AF_INET, AF_INET6,
 * AF_ISO, AF_CCITT) belonging to a single logical service or tunnel.
 */
struct sap_endpoint {
	LIST_ENTRY(sap_endpoint) se_list;		/* linkage in sap_tree.st_endpoints */
	struct sap_ep_nodelist	 se_nodes;		/* child per-AF sap_node leaves */
	uint32_t			 	 se_id;			/* logical endpoint / selector ID */
	uint32_t		 		 se_af_mask;	/* bitmask of active SAP_SID_* entries */
	u_int			 		 se_nodecnt;	/* count of attached sap_nodes */
	struct socket			 *se_so;		/* optional owning socket */
	void					 *se_priv;		/* upper-layer TSAP/PCB context */
};

/* sap node: Per-AF radix leaf node */
struct sap_node {
	struct radix_node	 	st_nodes[2];	/* radix leaf + internal node (must be first) */
	LIST_ENTRY(sap_node)	st_hash;		/* hash bucket linkage */
	TAILQ_ENTRY(sap_node)	st_ep_link;		/* linkage in parent sap_endpoint.se_nodes */
	struct sap_endpoint		*st_ep;			/* parent logical endpoint (NULL if standalone) */
	struct sockaddr_sap	 	st_key;			/* embedded radix key */
	struct sockaddr_sap	 	st_mask;		/* embedded radix mask */
	struct sockaddr_sap 	*st_sasap;		/* external/bound sockaddr_sap */
	struct sap_addr			*st_sapa;		/* external/bound sap_addr */
	int			 			st_sid;			/* owning sap_sid */
	uint32_t		 		st_type_id;		/* hashed type id */
	uint32_t		 		st_subnet_id;	/* hashed subnet id */
	uint32_t		 		st_subtran_id;	/* hashed subtran id */
	uint32_t		 		st_class_id;	/* hashed class id */
	uint32_t		 		st_type_mask;	/* bitmask of supported SAP_TYPE_* */
	uint32_t		 		st_subnet_mask;	/* bitmask of supported SAP_SUBNET_* */
	uint32_t		 		st_subtran_mask;/* bitmask of supported SAP_SUBTRAN_* */
	uint32_t		 		st_class_mask;	/* bitmask of supported SAP_CLASS_* */
	uint8_t			 		st_in_radix;	/* 1 if linked in st_tree[st_sid] */
	uint8_t			 		st_in_hash;		/* 1 if linked in st_hashtbl */
};


/* Initialization & tree management */
int	sap_init(struct sap_tree *);
struct sap_tree *sap_default_tree(void);

/* Parent sap_endpoint management */
struct sap_endpoint *sap_endpoint_create(struct sap_tree *, uint32_t, struct socket *, void *);
int	sap_endpoint_insert(struct sap_tree *, struct sap_endpoint *, struct sockaddr_sap *, uint8_t, int);
int	sap_endpoint_remove(struct sap_tree *, struct sap_endpoint *, int);
struct sap_node *sap_endpoint_find(const struct sap_endpoint *, int);
struct sap_endpoint *sap_endpoint_lookup(struct sap_tree *, struct sockaddr_sap *, long, long, long, int, int);
void sap_endpoint_destroy(struct sap_tree *, struct sap_endpoint *);
int	sap_endpoint_insert_af(struct sap_tree *, struct sap_endpoint *, struct sockaddr_sap *, uint8_t, int);
int	sap_endpoint_remove_af(struct sap_tree *, struct sap_endpoint *, int);
struct sap_node *sap_endpoint_find_af(const struct sap_endpoint *, int);
struct sap_endpoint *sap_endpoint_lookup_af(struct sap_tree *, struct sockaddr_sap *, int);

/* sockaddr_sap & sap_addr helpers */
uint8_t	sockaddr_sap_calc_len(const struct sockaddr_sap *);
void sockaddr_sap_init(struct sockaddr_sap *, sa_family_t, long, long, long, int);
int	sockaddr_sap_compare(const struct sockaddr_sap *, const struct sockaddr_sap *);
void sap_addr_init(struct sap_addr *, const void *, uint8_t);
int	sap_addr_compare(const struct sap_addr *, const struct sap_addr *);
void sap_build_mask(struct sockaddr_sap *, uint8_t, int);

/* Node lookup, insertion, removal */
int	sap_acknowledge(struct sockaddr_sap *, struct sap_addr *, long, long, long, int, int);
struct sap_node *sap_lookup(struct sap_tree *, struct sockaddr_sap *, long, long, long, int, int);
int	sap_insert(struct sap_tree *, struct sap_node *, struct sockaddr_sap *, uint8_t, long, long, long, int, int);
void sap_remove(struct sap_tree *, struct sap_node *);
int sap_id_check(const struct sap_node *, long, long, long, int, int);

/* Selection table helpers */
void sap_select_init(struct sap_select *, int, int);
int	sap_select_compare(const struct sap_select *, const struct sap_select *);
struct sap_select *sap_select_lookup(int, int);
long sap_select_lookup_type(int, int, long);
long sap_select_lookup_subnet(int, int, long);
long sap_select_lookup_subtran(int, int, long);
int	sap_select_lookup_class(int, int, int);
uint32_t sap_select_lookup_selector(struct sap_select *, int);
int	sap_select_sid_to_af(int);
int	sap_select_af_to_sid(int);

#endif /* _NET_IF_SAP_H_ */
