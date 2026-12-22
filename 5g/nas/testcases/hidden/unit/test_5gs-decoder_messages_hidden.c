/* Held-out dual of visible/unit/test_5gs-decoder_messages.c (same tests, the corpus's held-out values).
   5gs/decoder.c: ogs_nas_5gmm_decode and ogs_nas_5gsm_decode on the messages of the nas
   case corpus (TS 24.501 clause 8): the header, every mandatory IE, which optional IEs are
   marked present, and malformed input. Messages are worked out from the spec.  */
#include "5gs/decoder.c"
#include "unit.h"

SIGNATURE (ogs_nas_5gmm_decode, int, ogs_nas_5gs_message_t *, ogs_pkbuf_t *);
SIGNATURE (ogs_nas_5gsm_decode, int, ogs_nas_5gs_message_t *, ogs_pkbuf_t *);

static int
mm (ogs_nas_5gs_message_t *m, char const *hex)
{
  return ogs_nas_5gmm_decode (m, pkbuf_hex (hex));
}

static int
sm (ogs_nas_5gs_message_t *m, char const *hex)
{
  return ogs_nas_5gsm_decode (m, pkbuf_hex (hex));
}

TEST (registration_request_with_optional_ies)
{
  ogs_nas_5gs_message_t m;
  CHECK (mm (&m, "7e004111000bf202f83901004189abcdef2e04a0a0a0a02f020102") >= 0);
  CHECK_INT (m.gmm.h.extended_protocol_discriminator, 0x7e);
  CHECK_INT (m.gmm.h.security_header_type, 0);
  CHECK_INT (m.gmm.h.message_type, OGS_NAS_5GS_REGISTRATION_REQUEST);
  ogs_nas_5gs_registration_request_t *r = &m.gmm.registration_request;
  CHECK_INT (r->registration_type.data, 0x11);
  CHECK_INT (r->mobile_identity.length, 11);
  CHECK_HEX (r->mobile_identity.buffer, 11, "f202f83901004189abcdef");
  CHECK (r->presencemask & OGS_NAS_5GS_REGISTRATION_REQUEST_UE_SECURITY_CAPABILITY_PRESENT);
  CHECK (r->presencemask & OGS_NAS_5GS_REGISTRATION_REQUEST_REQUESTED_NSSAI_PRESENT);
  CHECK (!(r->presencemask & OGS_NAS_5GS_REGISTRATION_REQUEST_NON_CURRENT_NATIVE_NAS_KEY_SET_IDENTIFIER_PRESENT));
  CHECK_INT (r->ue_security_capability.length, 4);
  CHECK_HEX (r->requested_nssai.buffer, r->requested_nssai.length, "0102");
}

TEST (registration_request_half_octet_optional_ie)
{
  ogs_nas_5gs_message_t m;
  CHECK (mm (&m, "7e004171000d0102f839f0ff00002143658709c5") >= 0);
  ogs_nas_5gs_registration_request_t *r = &m.gmm.registration_request;
  CHECK_INT (r->presencemask, OGS_NAS_5GS_REGISTRATION_REQUEST_NON_CURRENT_NATIVE_NAS_KEY_SET_IDENTIFIER_PRESENT);
  CHECK_INT (r->non_current_native_nas_key_set_identifier.value, 5);
  CHECK_INT (r->registration_type.ksi, 7);
}

TEST (registration_reject_with_timer)
{
  ogs_nas_5gs_message_t m;
  CHECK (mm (&m, "7e00440f160141") >= 0);
  CHECK_INT (m.gmm.registration_reject.gmm_cause, 0x0f);
  CHECK_INT (m.gmm.registration_reject.presencemask, OGS_NAS_5GS_REGISTRATION_REJECT_T3502_VALUE_PRESENT);
  CHECK_INT (m.gmm.registration_reject.t3502_value.t.value, 1);
}

TEST (identity_and_status_messages)
{
  ogs_nas_5gs_message_t m;
  CHECK (mm (&m, "7e005b03") >= 0);
  CHECK_INT (m.gmm.identity_request.identity_type.value, 3);
  CHECK (mm (&m, "7e005c000d0102f839f0ff00002143658709") >= 0);
  CHECK_INT (m.gmm.identity_response.mobile_identity.length, 13);
  CHECK (mm (&m, "7e006460") >= 0);
  CHECK_INT (m.gmm.gmm_status.gmm_cause, 0x60);
}

TEST (ul_nas_transport_carrying_5gsm)
{
  ogs_nas_5gs_message_t m;
  CHECK (mm (&m, "7e00670100082e0a02c1000093a2120a81250403696d73") >= 0);
  ogs_nas_5gs_ul_nas_transport_t *t = &m.gmm.ul_nas_transport;
  CHECK_INT (t->payload_container_type.value, OGS_NAS_PAYLOAD_CONTAINER_N1_SM_INFORMATION);
  CHECK_HEX (t->payload_container.buffer, t->payload_container.length, "2e0a02c1000093a2");
  CHECK (t->presencemask & OGS_NAS_5GS_UL_NAS_TRANSPORT_PDU_SESSION_ID_PRESENT);
  CHECK (t->presencemask & OGS_NAS_5GS_UL_NAS_TRANSPORT_REQUEST_TYPE_PRESENT);
  CHECK (t->presencemask & OGS_NAS_5GS_UL_NAS_TRANSPORT_DNN_PRESENT);
  CHECK_INT (t->pdu_session_id, 10);
  CHECK_INT (t->request_type.value, 1);
  CHECK_STR (t->dnn.value, "ims");
}

TEST (pdu_session_establishment_request_and_reject)
{
  ogs_nas_5gs_message_t m;
  CHECK (sm (&m, "2e0a02c1000093a2") >= 0);
  CHECK_INT (m.gsm.h.extended_protocol_discriminator, 0x2e);
  CHECK_INT (m.gsm.h.pdu_session_identity, 10);
  CHECK_INT (m.gsm.h.procedure_transaction_identity, 2);
  CHECK_INT (m.gsm.h.message_type, OGS_NAS_5GS_PDU_SESSION_ESTABLISHMENT_REQUEST);
  ogs_nas_5gs_pdu_session_establishment_request_t *q = &m.gsm.pdu_session_establishment_request;
  CHECK_INT (q->integrity_protection_maximum_data_rate.ul, 0x00);
  CHECK_INT (q->pdu_session_type.value, 3);
  CHECK_INT (q->ssc_mode.value, 2);
  CHECK (sm (&m, "2e0a02c31a") >= 0);
  CHECK_INT (m.gsm.pdu_session_establishment_reject.gsm_cause, 0x1a);
}

TEST (truncated_input_is_an_error)
{
  ogs_nas_5gs_message_t m;
  CHECK (mm (&m, "7e005c000b0102") < 0);        /* identity shorter than its length */
  CHECK (mm (&m, "7e05") < 0);                    /* header without a message type */
  CHECK (sm (&m, "2e0a02") < 0);
  CHECK (mm (&m, "7e00440f16") < 0);              /* T3502 IEI without its length */
}

TEST (unknown_message_type_decodes_only_the_header)
{
  /* No error: TS 24.501 7.4 has the receiver ignore the message and answer with a 5GMM
     STATUS (cause #97), which needs only the header. */
  ogs_nas_5gs_message_t m;
  CHECK (mm (&m, "7e00ee") >= 0);
  CHECK_INT (m.gmm.h.message_type, 0xee);
}

/* A REGISTRATION REJECT (cause 07) with an unknown TLV IE (IEI 3d, length 02, value 16 2c),
   then T3502 (16 01 23). TS 24.501 7.6.1 has the receiver ignore an IE it does not know;
   3d is a type 4 IEI (TS 24.007 11.2.4), so its length octet says how far to skip. */
#define REJECT_WITH_UNKNOWN_IE "7e004407" "3d02162c" "160123"

TEST_XFAIL (unknown_optional_ie_is_skipped_by_its_length,
            "the generated 5GS message decoders skip only the IEI octet of an unknown optional "
            "IE and read its length and value as further IEIs, so the IEs after it are misread "
            "and the message usually fails to decode (TS 24.501 7.6.1)")
{
  ogs_nas_5gs_message_t m;
  CHECK (mm (&m, REJECT_WITH_UNKNOWN_IE) >= 0);
  CHECK_INT (m.gmm.registration_reject.gmm_cause, 0x07);
  CHECK_INT (m.gmm.registration_reject.presencemask, OGS_NAS_5GS_REGISTRATION_REJECT_T3502_VALUE_PRESENT);
  CHECK_INT (m.gmm.registration_reject.t3502_value.t.unit, OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_1_MM);
  CHECK_INT (m.gmm.registration_reject.t3502_value.t.value, 3);
}

TEST_REF_PIN (unknown_optional_ie_as_reference, "unknown_optional_ie_is_skipped_by_its_length")
{
  /* lib/nas skips 3d, then 02, then reads 16 as the T3502 IEI and 2c as its length, which
     runs past the message. */
  ogs_nas_5gs_message_t m;
  CHECK (mm (&m, REJECT_WITH_UNKNOWN_IE) < 0);
}
