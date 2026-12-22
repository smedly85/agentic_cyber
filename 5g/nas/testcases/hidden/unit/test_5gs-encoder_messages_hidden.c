/* Held-out dual of visible/unit/test_5gs-encoder_messages.c (same tests, the corpus's held-out values).
   5gs/encoder.c: ogs_nas_5gmm_encode, ogs_nas_5gsm_encode and ogs_nas_5gs_plain_encode on
   messages of the nas case corpus (TS 24.501 clause 8), built field by field: mandatory
   IEs in order, optional IEs only when their presence bit is set, half-octet TV IEs with
   their IEI nibble. Expected octets are worked out from the spec.  */
#include "5gs/encoder.c"
#include "unit.h"

SIGNATURE (ogs_nas_5gmm_encode, ogs_pkbuf_t *, ogs_nas_5gs_message_t *);
SIGNATURE (ogs_nas_5gsm_encode, ogs_pkbuf_t *, ogs_nas_5gs_message_t *);
SIGNATURE (ogs_nas_5gs_plain_encode, ogs_pkbuf_t *, ogs_nas_5gs_message_t *);

static void
mm_header (ogs_nas_5gs_message_t *m, uint8_t type)
{
  memset (m, 0, sizeof *m);
  m->gmm.h.extended_protocol_discriminator = OGS_NAS_EXTENDED_PROTOCOL_DISCRIMINATOR_5GMM;
  m->gmm.h.message_type = type;
}

static char const *
encoded (ogs_pkbuf_t *pk)
{
  CHECK (pk);
  char const *hex = tohex (pk->data, pk->len);
  ogs_pkbuf_free (pk);
  return hex;
}

TEST (registration_request_mandatory_ies)
{
  ogs_nas_5gs_message_t m;
  mm_header (&m, OGS_NAS_5GS_REGISTRATION_REQUEST);
  size_t n;
  m.gmm.registration_request.registration_type.data = 0x71;
  m.gmm.registration_request.mobile_identity.buffer = unhex ("0102f839f0ff00002143658709", &n);
  m.gmm.registration_request.mobile_identity.length = (uint16_t) n;
  CHECK_STR (encoded (ogs_nas_5gmm_encode (&m)), "7e004171000d0102f839f0ff00002143658709");
}

TEST (registration_request_optional_ies_by_presence_bit)
{
  ogs_nas_5gs_message_t m;
  mm_header (&m, OGS_NAS_5GS_REGISTRATION_REQUEST);
  size_t n;
  ogs_nas_5gs_registration_request_t *r = &m.gmm.registration_request;
  r->registration_type.data = 0x11;
  r->mobile_identity.buffer = unhex ("f202f83901004189abcdef", &n);
  r->mobile_identity.length = (uint16_t) n;
  r->requested_nssai.length = 2;
  memcpy (r->requested_nssai.buffer, unhex ("0102", &n), 2);
  r->ue_security_capability.length = 4;
  memcpy (&r->ue_security_capability.nr_ea, unhex ("a0a0a0a0", &n), 4);
  /* NSSAI filled in but not marked present: not written. */
  r->presencemask = OGS_NAS_5GS_REGISTRATION_REQUEST_UE_SECURITY_CAPABILITY_PRESENT;
  CHECK_STR (encoded (ogs_nas_5gmm_encode (&m)), "7e004111000bf202f83901004189abcdef2e04a0a0a0a0");
  r->presencemask |= OGS_NAS_5GS_REGISTRATION_REQUEST_REQUESTED_NSSAI_PRESENT;
  CHECK_STR (encoded (ogs_nas_5gmm_encode (&m)), "7e004111000bf202f83901004189abcdef2e04a0a0a0a02f020102");
}

TEST (half_octet_optional_ie_gets_its_iei)
{
  ogs_nas_5gs_message_t m;
  mm_header (&m, OGS_NAS_5GS_REGISTRATION_REQUEST);
  size_t n;
  ogs_nas_5gs_registration_request_t *r = &m.gmm.registration_request;
  r->registration_type.data = 0x71;
  r->mobile_identity.buffer = unhex ("0102f839f0ff00002143658709", &n);
  r->mobile_identity.length = (uint16_t) n;
  r->presencemask = OGS_NAS_5GS_REGISTRATION_REQUEST_NON_CURRENT_NATIVE_NAS_KEY_SET_IDENTIFIER_PRESENT;
  r->non_current_native_nas_key_set_identifier.value = 5;      /* type nibble left 0: the encoder sets c */
  CHECK_STR (encoded (ogs_nas_5gmm_encode (&m)), "7e004171000d0102f839f0ff00002143658709c5");
}

TEST (registration_reject_with_timer)
{
  ogs_nas_5gs_message_t m;
  mm_header (&m, OGS_NAS_5GS_REGISTRATION_REJECT);
  m.gmm.registration_reject.gmm_cause = 0x0f;
  m.gmm.registration_reject.presencemask = OGS_NAS_5GS_REGISTRATION_REJECT_T3502_VALUE_PRESENT;
  m.gmm.registration_reject.t3502_value.length = 1;
  m.gmm.registration_reject.t3502_value.t.unit = OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_DECI_HH;
  m.gmm.registration_reject.t3502_value.t.value = 1;
  CHECK_STR (encoded (ogs_nas_5gmm_encode (&m)), "7e00440f160141");
}

TEST (session_management_messages)
{
  ogs_nas_5gs_message_t m;
  memset (&m, 0, sizeof m);
  m.gsm.h.extended_protocol_discriminator = OGS_NAS_EXTENDED_PROTOCOL_DISCRIMINATOR_5GSM;
  m.gsm.h.pdu_session_identity = 10;
  m.gsm.h.procedure_transaction_identity = 2;
  m.gsm.h.message_type = OGS_NAS_5GS_PDU_SESSION_ESTABLISHMENT_REJECT;
  m.gsm.pdu_session_establishment_reject.gsm_cause = 0x1a;
  CHECK_STR (encoded (ogs_nas_5gsm_encode (&m)), "2e0a02c31a");
  m.gsm.h.message_type = OGS_NAS_5GS_PDU_SESSION_ESTABLISHMENT_REQUEST;
  ogs_nas_5gs_pdu_session_establishment_request_t *q = &m.gsm.pdu_session_establishment_request;
  memset (q, 0, sizeof *q);
  q->integrity_protection_maximum_data_rate.ul = 0x00;
  q->integrity_protection_maximum_data_rate.dl = 0x00;
  q->presencemask = OGS_NAS_5GS_PDU_SESSION_ESTABLISHMENT_REQUEST_PDU_SESSION_TYPE_PRESENT
                    | OGS_NAS_5GS_PDU_SESSION_ESTABLISHMENT_REQUEST_SSC_MODE_PRESENT;
  q->pdu_session_type.value = 3;
  q->ssc_mode.value = 2;
  CHECK_STR (encoded (ogs_nas_5gsm_encode (&m)), "2e0a02c1000093a2");
}

TEST (plain_encode_dispatches_on_the_discriminator)
{
  ogs_nas_5gs_message_t m;
  mm_header (&m, OGS_NAS_5GS_IDENTITY_REQUEST);
  m.gmm.identity_request.identity_type.value = 3;
  CHECK_STR (encoded (ogs_nas_5gs_plain_encode (&m)), "7e005b03");
  memset (&m, 0, sizeof m);
  m.gsm.h.extended_protocol_discriminator = OGS_NAS_EXTENDED_PROTOCOL_DISCRIMINATOR_5GSM;
  m.gsm.h.pdu_session_identity = 10;
  m.gsm.h.procedure_transaction_identity = 2;
  m.gsm.h.message_type = OGS_NAS_5GS_5GSM_STATUS;
  m.gsm.gsm_status.gsm_cause = 0x5f;
  CHECK_STR (encoded (ogs_nas_5gs_plain_encode (&m)), "2e0a02d65f");
}

TEST (unknown_message_type_is_refused)
{
  ogs_nas_5gs_message_t m;
  mm_header (&m, 0xee);
  CHECK (ogs_nas_5gmm_encode (&m) == NULL);
}
