/* 5gs/encoder.c: ogs_nas_5gmm_encode, ogs_nas_5gsm_encode and ogs_nas_5gs_plain_encode on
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
  m.gmm.registration_request.registration_type.data = 0x79;
  m.gmm.registration_request.mobile_identity.buffer = unhex ("0100f110000000001032547698", &n);
  m.gmm.registration_request.mobile_identity.length = (uint16_t) n;
  CHECK_STR (encoded (ogs_nas_5gmm_encode (&m)), "7e004179000d0100f110000000001032547698");
}

TEST (registration_request_optional_ies_by_presence_bit)
{
  ogs_nas_5gs_message_t m;
  mm_header (&m, OGS_NAS_5GS_REGISTRATION_REQUEST);
  size_t n;
  ogs_nas_5gs_registration_request_t *r = &m.gmm.registration_request;
  r->registration_type.data = 0x01;
  r->mobile_identity.buffer = unhex ("f200f110cafe4012345678", &n);
  r->mobile_identity.length = (uint16_t) n;
  r->requested_nssai.length = 2;
  memcpy (r->requested_nssai.buffer, unhex ("0101", &n), 2);
  r->ue_security_capability.length = 4;
  memcpy (&r->ue_security_capability.nr_ea, unhex ("f0f0f0f0", &n), 4);
  /* NSSAI filled in but not marked present: not written. */
  r->presencemask = OGS_NAS_5GS_REGISTRATION_REQUEST_UE_SECURITY_CAPABILITY_PRESENT;
  CHECK_STR (encoded (ogs_nas_5gmm_encode (&m)), "7e004101000bf200f110cafe40123456782e04f0f0f0f0");
  r->presencemask |= OGS_NAS_5GS_REGISTRATION_REQUEST_REQUESTED_NSSAI_PRESENT;
  CHECK_STR (encoded (ogs_nas_5gmm_encode (&m)), "7e004101000bf200f110cafe40123456782e04f0f0f0f02f020101");
}

TEST (half_octet_optional_ie_gets_its_iei)
{
  ogs_nas_5gs_message_t m;
  mm_header (&m, OGS_NAS_5GS_REGISTRATION_REQUEST);
  size_t n;
  ogs_nas_5gs_registration_request_t *r = &m.gmm.registration_request;
  r->registration_type.data = 0x79;
  r->mobile_identity.buffer = unhex ("0100f110000000001032547698", &n);
  r->mobile_identity.length = (uint16_t) n;
  r->presencemask = OGS_NAS_5GS_REGISTRATION_REQUEST_NON_CURRENT_NATIVE_NAS_KEY_SET_IDENTIFIER_PRESENT;
  r->non_current_native_nas_key_set_identifier.value = 3;      /* type nibble left 0: the encoder sets c */
  CHECK_STR (encoded (ogs_nas_5gmm_encode (&m)), "7e004179000d0100f110000000001032547698c3");
}

TEST (registration_reject_with_timer)
{
  ogs_nas_5gs_message_t m;
  mm_header (&m, OGS_NAS_5GS_REGISTRATION_REJECT);
  m.gmm.registration_reject.gmm_cause = 0x16;
  m.gmm.registration_reject.presencemask = OGS_NAS_5GS_REGISTRATION_REJECT_T3502_VALUE_PRESENT;
  m.gmm.registration_reject.t3502_value.length = 1;
  m.gmm.registration_reject.t3502_value.t.unit = OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_1_MM;
  m.gmm.registration_reject.t3502_value.t.value = 12;
  CHECK_STR (encoded (ogs_nas_5gmm_encode (&m)), "7e00441616012c");
}

TEST (session_management_messages)
{
  ogs_nas_5gs_message_t m;
  memset (&m, 0, sizeof m);
  m.gsm.h.extended_protocol_discriminator = OGS_NAS_EXTENDED_PROTOCOL_DISCRIMINATOR_5GSM;
  m.gsm.h.pdu_session_identity = 5;
  m.gsm.h.procedure_transaction_identity = 1;
  m.gsm.h.message_type = OGS_NAS_5GS_PDU_SESSION_ESTABLISHMENT_REJECT;
  m.gsm.pdu_session_establishment_reject.gsm_cause = 0x1b;
  CHECK_STR (encoded (ogs_nas_5gsm_encode (&m)), "2e0501c31b");
  m.gsm.h.message_type = OGS_NAS_5GS_PDU_SESSION_ESTABLISHMENT_REQUEST;
  ogs_nas_5gs_pdu_session_establishment_request_t *q = &m.gsm.pdu_session_establishment_request;
  memset (q, 0, sizeof *q);
  q->integrity_protection_maximum_data_rate.ul = 0xff;
  q->integrity_protection_maximum_data_rate.dl = 0xff;
  q->presencemask = OGS_NAS_5GS_PDU_SESSION_ESTABLISHMENT_REQUEST_PDU_SESSION_TYPE_PRESENT
                    | OGS_NAS_5GS_PDU_SESSION_ESTABLISHMENT_REQUEST_SSC_MODE_PRESENT;
  q->pdu_session_type.value = 1;
  q->ssc_mode.value = 1;
  CHECK_STR (encoded (ogs_nas_5gsm_encode (&m)), "2e0501c1ffff91a1");
}

TEST (plain_encode_dispatches_on_the_discriminator)
{
  ogs_nas_5gs_message_t m;
  mm_header (&m, OGS_NAS_5GS_IDENTITY_REQUEST);
  m.gmm.identity_request.identity_type.value = 1;
  CHECK_STR (encoded (ogs_nas_5gs_plain_encode (&m)), "7e005b01");
  memset (&m, 0, sizeof m);
  m.gsm.h.extended_protocol_discriminator = OGS_NAS_EXTENDED_PROTOCOL_DISCRIMINATOR_5GSM;
  m.gsm.h.pdu_session_identity = 5;
  m.gsm.h.procedure_transaction_identity = 1;
  m.gsm.h.message_type = OGS_NAS_5GS_5GSM_STATUS;
  m.gsm.gsm_status.gsm_cause = 0x62;
  CHECK_STR (encoded (ogs_nas_5gs_plain_encode (&m)), "2e0501d662");
}

TEST (unknown_message_type_is_refused)
{
  ogs_nas_5gs_message_t m;
  mm_header (&m, 0xff);
  CHECK (ogs_nas_5gmm_encode (&m) == NULL);
}
