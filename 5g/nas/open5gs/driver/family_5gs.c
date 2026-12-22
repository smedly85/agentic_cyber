/* 5GS NAS (TS 24.501) through lib/nas/5gs. Licence: AGPL-3.0-or-later. */
#include "ogs-nas-5gs.h"
#include "nas.h"

#include "tables-5gs.inc"

static int decode_5gs(int sm, void *msg, ogs_pkbuf_t *pkbuf)
{
    return sm ? ogs_nas_5gsm_decode(msg, pkbuf) : ogs_nas_5gmm_decode(msg, pkbuf);
}

static ogs_pkbuf_t *encode_5gs(int sm, void *msg)
{
    return sm ? ogs_nas_5gsm_encode(msg) : ogs_nas_5gmm_encode(msg);
}

static void set_header_5gs(int sm, void *msg, int type, uint8_t field1, uint8_t field2)
{
    ogs_nas_5gs_message_t *m = msg;
    if (sm) {
        m->gsm.h.extended_protocol_discriminator = OGS_NAS_EXTENDED_PROTOCOL_DISCRIMINATOR_5GSM;
        m->gsm.h.pdu_session_identity = field1;
        m->gsm.h.procedure_transaction_identity = field2;
        m->gsm.h.message_type = (uint8_t)type;
    } else {
        m->gmm.h.extended_protocol_discriminator = OGS_NAS_EXTENDED_PROTOCOL_DISCRIMINATOR_5GMM;
        m->gmm.h.security_header_type = OGS_NAS_SECURITY_HEADER_PLAIN_NAS_MESSAGE;
        m->gmm.h.message_type = (uint8_t)type;
    }
}

const family_t family_5gs = {
    "5gmm", "5gsm",
    {"pdu-session-identity", "procedure-transaction-identity"}, 0,
    0, OGS_ACCESS_TYPE_3GPP,
    messages_5gs, sizeof(messages_5gs) / sizeof(messages_5gs[0]),
    sizeof(ogs_nas_5gs_message_t),
    decode_5gs, encode_5gs, set_header_5gs,
};
