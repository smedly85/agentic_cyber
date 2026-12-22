/*
 * Shared between the nas driver core (nas.c) and its two message families
 * (family_5gs.c: TS 24.501 via lib/nas/5gs; family_eps.c: TS 24.301 via
 * lib/nas/eps). Each family file includes only its own Open5GS header.
 * Licence: AGPL-3.0-or-later, as the Open5GS code it links.
 */
#ifndef NAS_DRIVER_H
#define NAS_DRIVER_H

#include "ogs-core.h"

#include <stddef.h>
#include <stdint.h>

enum { F_V, F_LV, F_LVE, F_TV, F_TLV, F_TLVE };

typedef int (*ie_encode_f)(ogs_pkbuf_t *, void *);
typedef int (*ie_decode_f)(void *, ogs_pkbuf_t *);

typedef struct {
    const char *name;
    int iei;            /* -1: mandatory */
    int half;           /* optional TV of length 1: IEI and value share one octet */
    int format;
    int fixed;          /* the table's fixed length (IEI and length octets included), 0 if a range */
    uint64_t presence;
    size_t offset;      /* of the IE's struct in the family's message struct */
    ie_encode_f enc;
    ie_decode_f dec;
} ie_t;

typedef struct {
    const char *name;
    int sm;             /* session management (5GSM, ESM) rather than mobility management */
    int type;
    const ie_t *ies;
    size_t n;
    size_t presence_offset;
    int can_decode;
    int can_encode;
} msg_t;

typedef struct {
    const char *mm, *sm;        /* text names: 5gmm/5gsm, emm/esm */
    const char *sm_fields[2];   /* the session-management header fields, in order */
    int sm_first_nibble;        /* the first SM header field is half an octet (EPS bearer identity) */
    int eps;
    uint8_t bearer;             /* NAS security BEARER: 1 (3GPP access) for 5GS, 0 for EPS */
    const msg_t *messages;
    size_t n_messages;
    size_t message_size;
    /* lib/nas: decode a plain message into msg; 0 or negative. */
    int (*decode)(int sm, void *msg, ogs_pkbuf_t *pkbuf);
    /* lib/nas: encode msg after set_header; NULL on failure. */
    ogs_pkbuf_t *(*encode)(int sm, void *msg);
    void (*set_header)(int sm, void *msg, int type, uint8_t field1, uint8_t field2);
} family_t;

extern const family_t family_5gs;
extern const family_t family_eps;

#endif
