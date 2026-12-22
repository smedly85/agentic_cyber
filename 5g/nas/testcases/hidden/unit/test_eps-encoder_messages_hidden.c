/* Held-out dual of visible/unit/test_eps-encoder_messages.c (same tests, the corpus's held-out values).
   eps/encoder.c: ogs_nas_emm_encode, ogs_nas_esm_encode and ogs_nas_eps_plain_encode on EPS
   messages of the nas case corpus (TS 24.301 clause 8), built field by field, and the
   DETACH REQUEST direction (encoded as the network's). Octets are worked out from the spec.  */
#include "eps/encoder.c"
#include "unit.h"

SIGNATURE (ogs_nas_emm_encode, ogs_pkbuf_t *, ogs_nas_eps_message_t *);
SIGNATURE (ogs_nas_esm_encode, ogs_pkbuf_t *, ogs_nas_eps_message_t *);
SIGNATURE (ogs_nas_eps_plain_encode, ogs_pkbuf_t *, ogs_nas_eps_message_t *);

static void
mm_header (ogs_nas_eps_message_t *m, uint8_t type)
{
  memset (m, 0, sizeof *m);
  m->emm.h.protocol_discriminator = OGS_NAS_PROTOCOL_DISCRIMINATOR_EMM;
  m->emm.h.message_type = type;
}

static char const *
encoded (ogs_pkbuf_t *pk)
{
  CHECK (pk);
  char const *hex = tohex (pk->data, pk->len);
  ogs_pkbuf_free (pk);
  return hex;
}

TEST (attach_reject_with_timer)
{
  ogs_nas_eps_message_t m;
  mm_header (&m, OGS_NAS_EPS_ATTACH_REJECT);
  m.emm.attach_reject.emm_cause = 0x0e;
  m.emm.attach_reject.presencemask = OGS_NAS_EPS_ATTACH_REJECT_T3402_VALUE_PRESENT;
  m.emm.attach_reject.t3402_value.length = 1;
  m.emm.attach_reject.t3402_value.t.unit = OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_DECI_HH;
  m.emm.attach_reject.t3402_value.t.value = 1;
  CHECK_STR (encoded (ogs_nas_emm_encode (&m)), "07440e160141");
}

TEST (identity_response_imsi)
{
  ogs_nas_eps_message_t m;
  mm_header (&m, OGS_NAS_EPS_IDENTITY_RESPONSE);
  size_t n;
  m.emm.identity_response.mobile_identity.length = 8;
  memcpy (&m.emm.identity_response.mobile_identity.imsi, unhex ("2980390000000010", &n), 8);
  CHECK_STR (encoded (ogs_nas_emm_encode (&m)), "0756082980390000000010");
}

TEST (detach_request_encodes_as_to_ue)
{
  /* Type 69 is encoded from the network-originated structure: detach type, then EMM cause (TV 53). */
  ogs_nas_eps_message_t m;
  mm_header (&m, OGS_NAS_EPS_DETACH_REQUEST);
  m.emm.detach_request_to_ue.detach_type.value = 3;
  m.emm.detach_request_to_ue.presencemask = OGS_NAS_EPS_DETACH_REQUEST_EMM_CAUSE_PRESENT;
  m.emm.detach_request_to_ue.emm_cause = 0x08;
  CHECK_STR (encoded (ogs_nas_emm_encode (&m)), "0745035308");
}

TEST (pdn_connectivity_request_optional_ies)
{
  ogs_nas_eps_message_t m;
  memset (&m, 0, sizeof m);
  m.esm.h.protocol_discriminator = OGS_NAS_PROTOCOL_DISCRIMINATOR_ESM;
  m.esm.h.eps_bearer_identity = 5;
  m.esm.h.procedure_transaction_identity = 7;
  m.esm.h.message_type = OGS_NAS_EPS_PDN_CONNECTIVITY_REQUEST;
  ogs_nas_eps_pdn_connectivity_request_t *p = &m.esm.pdn_connectivity_request;
  p->request_type.type = 3;
  p->request_type.value = 1;
  p->presencemask = OGS_NAS_EPS_PDN_CONNECTIVITY_REQUEST_ESM_INFORMATION_TRANSFER_FLAG_PRESENT
                    | OGS_NAS_EPS_PDN_CONNECTIVITY_REQUEST_ACCESS_POINT_NAME_PRESENT;
  p->esm_information_transfer_flag.security_protected_required = 1;
  p->access_point_name.length = 3;
  strcpy (p->access_point_name.apn, "ims");
  CHECK_STR (encoded (ogs_nas_esm_encode (&m)), "5207d031d1280403696d73");
}

TEST (plain_encode_dispatches_on_the_discriminator)
{
  ogs_nas_eps_message_t m;
  mm_header (&m, OGS_NAS_EPS_EMM_STATUS);
  m.emm.emm_status.emm_cause = 0x61;
  CHECK_STR (encoded (ogs_nas_eps_plain_encode (&m)), "076061");
  memset (&m, 0, sizeof m);
  m.esm.h.protocol_discriminator = OGS_NAS_PROTOCOL_DISCRIMINATOR_ESM;
  m.esm.h.eps_bearer_identity = 6;
  m.esm.h.procedure_transaction_identity = 2;
  m.esm.h.message_type = OGS_NAS_EPS_PDN_CONNECTIVITY_REJECT;
  m.esm.pdn_connectivity_reject.esm_cause = 0x1a;
  CHECK_STR (encoded (ogs_nas_eps_plain_encode (&m)), "6202d11a");
}

TEST (unknown_message_type_is_refused)
{
  ogs_nas_eps_message_t m;
  mm_header (&m, 0xee);
  CHECK (ogs_nas_emm_encode (&m) == NULL);
}
