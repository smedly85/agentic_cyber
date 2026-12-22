/* 5gs/ies.c: the IE decoders and encoders of every IE the nas case corpus uses
   (TS 24.501 clause 9.11). An IE decoder gets the IE without its IEI (V, LV, LV-E, or the
   octet holding a half-octet TV IE) and returns the octets it consumed; the encoder writes
   the same octets back. Octets are worked out from the spec.  */
#include "5gs/ies.c"
#include "unit.h"

SIGNATURE (ogs_nas_5gs_decode_5gs_mobile_identity, int, ogs_nas_5gs_mobile_identity_t *, ogs_pkbuf_t *);
SIGNATURE (ogs_nas_5gs_encode_5gs_mobile_identity, int, ogs_pkbuf_t *, ogs_nas_5gs_mobile_identity_t *);
SIGNATURE (ogs_nas_5gs_decode_dnn, int, ogs_nas_dnn_t *, ogs_pkbuf_t *);
SIGNATURE (ogs_nas_5gs_encode_dnn, int, ogs_pkbuf_t *, ogs_nas_dnn_t *);

/* Decode HEX with FN into *X; returns FN's result. The buffer is kept: decoded IEs may point into it. */
#define DECODE(fn, x, hex) (memset ((x), 0, sizeof *(x)), fn ((x), pkbuf_hex (hex)))
/* The octets FN writes for *X, as hex. */
#define ENCODED(fn, x) ({ uint8_t *s_; ogs_pkbuf_t *o_ = pkbuf_out (&s_);                \
                          int n_ = fn (o_, (x)); CHECK (n_ >= 0);                         \
                          CHECK_INT ((uint8_t *) o_->data - s_, n_); tohex (s_, n_); })

TEST (registration_type_with_ngksi)
{
  /* One octet: ngKSI (TSC 0, value 7) in bits 8-5, FOR 1 and type 1 (initial) in bits 4-1. */
  ogs_nas_5gs_registration_type_t x;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_5gs_registration_type, &x, "79"), 1);
  CHECK_INT (x.value, OGS_NAS_5GS_REGISTRATION_TYPE_INITIAL);
  CHECK_INT (x.follow_on_request, 1);
  CHECK_INT (x.ksi, 7);
  CHECK_INT (x.tsc, 0);
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_5gs_registration_type, &x), "79");
}

TEST (mobile_identity_lv_e)
{
  ogs_nas_5gs_mobile_identity_t x;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_5gs_mobile_identity, &x, "000d0100f110000000001032547698"), 15);
  CHECK_INT (x.length, 13);
  CHECK_HEX (x.buffer, x.length, "0100f110000000001032547698");
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_5gs_mobile_identity, &x), "000d0100f110000000001032547698");
}

TEST (mobile_identity_shorter_than_its_length)
{
  ogs_nas_5gs_mobile_identity_t x;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_5gs_mobile_identity, &x, "000d0100f1"), -1);
  CHECK_INT (DECODE (ogs_nas_5gs_decode_5gs_mobile_identity, &x, "00"), -1);
}

TEST (key_set_identifier_half_octet)
{
  /* The octet holds the IEI (c) in bits 8-5 and TSC 0, value 3 in bits 4-1. */
  ogs_nas_key_set_identifier_t x;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_key_set_identifier, &x, "c3"), 1);
  CHECK_INT (x.type, 0xc);
  CHECK_INT (x.tsc, 0);
  CHECK_INT (x.value, 3);
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_key_set_identifier, &x), "c3");
}

TEST (ue_security_capability_tlv)
{
  ogs_nas_ue_security_capability_t x;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_ue_security_capability, &x, "04f0f0f0f0"), 5);
  CHECK_INT (x.length, 4);
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_ue_security_capability, &x), "04f0f0f0f0");
}

TEST (ue_security_capability_longer_than_the_ie_allows)
{
  /* 24 octets of contents: more than the IE's maximum (and the struct). */
  ogs_nas_ue_security_capability_t x;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_ue_security_capability, &x,
                     "18f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0"), -1);
}

TEST (nssai_tlv)
{
  ogs_nas_nssai_t x;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_nssai, &x, "020101"), 3);
  CHECK_HEX (x.buffer, x.length, "0101");
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_nssai, &x), "020101");
}

TEST (gprs_timer_2_tlv)
{
  /* 2c = unit 001 (1 minute), value 01100 (12). */
  ogs_nas_gprs_timer_2_t x;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_gprs_timer_2, &x, "012c"), 2);
  CHECK_INT (x.length, 1);
  CHECK_INT (x.t.unit, OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_1_MM);
  CHECK_INT (x.t.value, 12);
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_gprs_timer_2, &x), "012c");
}

TEST (causes_and_identities_one_octet)
{
  ogs_nas_5gmm_cause_t mm;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_5gmm_cause, &mm, "0b"), 1);
  CHECK_INT (mm, 11);
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_5gmm_cause, &mm), "0b");
  ogs_nas_5gsm_cause_t sm;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_5gsm_cause, &sm, "1b"), 1);
  CHECK_INT (sm, 27);
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_5gsm_cause, &sm), "1b");
  ogs_nas_pdu_session_identity_2_t psi;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_pdu_session_identity_2, &psi, "05"), 1);
  CHECK_INT (psi, 5);
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_pdu_session_identity_2, &psi), "05");
}

TEST (de_registration_type)
{
  /* Bits 4-1: switch off 0, re-registration 0, access type 01 (3GPP); bits 8-5 ngKSI 0. */
  ogs_nas_de_registration_type_t x;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_de_registration_type, &x, "01"), 1);
  CHECK_INT (x.access_type, 1);
  CHECK_INT (x.switch_off, 0);
  CHECK_INT (x.ksi, 0);
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_de_registration_type, &x), "01");
}

TEST (payload_container_lv_e_and_type)
{
  ogs_nas_payload_container_t pc;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_payload_container, &pc, "00082e0501c1ffff91a1"), 10);
  CHECK_INT (pc.length, 8);
  CHECK_HEX (pc.buffer, pc.length, "2e0501c1ffff91a1");
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_payload_container, &pc), "00082e0501c1ffff91a1");
  ogs_nas_payload_container_type_t t;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_payload_container_type, &t, "01"), 1);
  CHECK_INT (t.value, OGS_NAS_PAYLOAD_CONTAINER_N1_SM_INFORMATION);
}

TEST (dnn_labels_to_text_and_back)
{
  ogs_nas_dnn_t x;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_dnn, &x, "0908696e7465726e6574"), 10);
  CHECK_STR (x.value, "internet");
  CHECK_INT (x.length, 8);
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_dnn, &x), "0908696e7465726e6574");
  /* ims.mnc093.mcc208: three labels. */
  CHECK_INT (DECODE (ogs_nas_5gs_decode_dnn, &x, "1203696d73066d6e63303933066d6363323038"), 19);
  CHECK_STR (x.value, "ims.mnc093.mcc208");
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_dnn, &x), "1203696d73066d6e63303933066d6363323038");
}

TEST (session_ies)
{
  ogs_nas_integrity_protection_maximum_data_rate_t r;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_integrity_protection_maximum_data_rate, &r, "ff00"), 2);
  CHECK_INT (r.ul, 0xff);
  CHECK_INT (r.dl, 0x00);
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_integrity_protection_maximum_data_rate, &r), "ff00");
  ogs_nas_pdu_session_type_t pt;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_pdu_session_type, &pt, "91"), 1);
  CHECK_INT (pt.type, 9);
  CHECK_INT (pt.value, 1);
  ogs_nas_ssc_mode_t ssc;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_ssc_mode, &ssc, "a1"), 1);
  CHECK_INT (ssc.value, 1);
  ogs_nas_request_type_t rt;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_request_type, &rt, "81"), 1);
  CHECK_INT (rt.type, 8);
  CHECK_INT (rt.value, 1);
  CHECK_STR (ENCODED (ogs_nas_5gs_encode_request_type, &rt), "81");
}

TEST (decoders_reject_an_empty_buffer)
{
  ogs_nas_nssai_t n;
  ogs_nas_dnn_t d;
  ogs_nas_payload_container_t p;
  CHECK_INT (DECODE (ogs_nas_5gs_decode_nssai, &n, ""), -1);
  CHECK_INT (DECODE (ogs_nas_5gs_decode_dnn, &d, ""), -1);
  CHECK_INT (DECODE (ogs_nas_5gs_decode_payload_container, &p, ""), -1);
}
