/* EPS NAS (TS 24.301) through lib/nas/eps. Licence: AGPL-3.0-or-later. */
#include "ogs-nas-eps.h"
#include "nas.h"

#include "tables-eps.inc"

/* src/mme/nas-security.c: NAS_SECURITY_BEARER */
#define EPS_SECURITY_BEARER 0

static int decode_eps(int sm, void *msg, ogs_pkbuf_t *pkbuf)
{
    return sm ? ogs_nas_esm_decode(msg, pkbuf) : ogs_nas_emm_decode(msg, pkbuf);
}

static ogs_pkbuf_t *encode_eps(int sm, void *msg)
{
    return sm ? ogs_nas_esm_encode(msg) : ogs_nas_emm_encode(msg);
}

static void set_header_eps(int sm, void *msg, int type, uint8_t field1, uint8_t field2)
{
    ogs_nas_eps_message_t *m = msg;
    if (sm) {
        m->esm.h.protocol_discriminator = OGS_NAS_PROTOCOL_DISCRIMINATOR_ESM;
        m->esm.h.eps_bearer_identity = field1 & 0x0f;
        m->esm.h.procedure_transaction_identity = field2;
        m->esm.h.message_type = (uint8_t)type;
    } else {
        m->emm.h.protocol_discriminator = OGS_NAS_PROTOCOL_DISCRIMINATOR_EMM;
        m->emm.h.security_header_type = OGS_NAS_SECURITY_HEADER_PLAIN_NAS_MESSAGE;
        m->emm.h.message_type = (uint8_t)type;
    }
}

const family_t family_eps = {
    "emm", "esm",
    {"eps-bearer-identity", "procedure-transaction-identity"}, 1,
    1, EPS_SECURITY_BEARER,
    messages_eps, sizeof(messages_eps) / sizeof(messages_eps[0]),
    sizeof(ogs_nas_eps_message_t),
    decode_eps, encode_eps, set_header_eps,
};
