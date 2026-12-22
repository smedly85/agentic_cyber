/* eps/ies.c: the IE decoders and encoders of every EPS IE the nas case corpus uses
   (TS 24.301 clause 9.9). As for 5GS: the decoder gets the IE without its IEI and returns
   the octets consumed; the encoder writes them back. Octets are worked out from the spec.  */
#include "eps/ies.c"
#include "unit.h"

SIGNATURE (ogs_nas_eps_decode_eps_mobile_identity, int, ogs_nas_eps_mobile_identity_t *, ogs_pkbuf_t *);
SIGNATURE (ogs_nas_eps_encode_eps_mobile_identity, int, ogs_pkbuf_t *, ogs_nas_eps_mobile_identity_t *);

#define DECODE(fn, x, hex) (memset ((x), 0, sizeof *(x)), fn ((x), pkbuf_hex (hex)))
#define ENCODED(fn, x) ({ uint8_t *s_; ogs_pkbuf_t *o_ = pkbuf_out (&s_);                \
                          int n_ = fn (o_, (x)); CHECK (n_ >= 0);                         \
                          CHECK_INT ((uint8_t *) o_->data - s_, n_); tohex (s_, n_); })

TEST (eps_attach_type_with_ksi)
{
  /* NAS key set identifier (TSC 0, value 7) in bits 8-5; EPS attach type 1 (EPS attach). */
  ogs_nas_eps_attach_type_t x;
  CHECK_INT (DECODE (ogs_nas_eps_decode_eps_attach_type, &x, "71"), 1);
  CHECK_INT (x.nas_key_set_identifier, 7);
  CHECK_INT (x.value, 1);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_eps_attach_type, &x), "71");
}

TEST (eps_mobile_identity_guti_fields_in_host_order)
{
  /* GUTI: f6, PLMN 001/01, MME group 8001, MME code 01, M-TMSI c0de1234. */
  ogs_nas_eps_mobile_identity_t x;
  CHECK_INT (DECODE (ogs_nas_eps_decode_eps_mobile_identity, &x, "0bf600f110800101c0de1234"), 12);
  CHECK_INT (x.length, 11);
  CHECK_INT (x.guti.type, OGS_NAS_EPS_MOBILE_IDENTITY_GUTI);
  CHECK_INT (x.guti.mme_gid, 0x8001);
  CHECK_INT (x.guti.mme_code, 0x01);
  CHECK_U64 (x.guti.m_tmsi, 0xc0de1234);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_eps_mobile_identity, &x), "0bf600f110800101c0de1234");
}

TEST (eps_mobile_identity_guti_encode_sets_the_spare_nibble)
{
  ogs_nas_eps_mobile_identity_t x;
  DECODE (ogs_nas_eps_decode_eps_mobile_identity, &x, "0b0600f110800101c0de1234");   /* spare 0 received */
  CHECK_STR (ENCODED (ogs_nas_eps_encode_eps_mobile_identity, &x), "0bf600f110800101c0de1234");
}

TEST (eps_mobile_identity_imsi_and_bounds)
{
  ogs_nas_eps_mobile_identity_t x;
  CHECK_INT (DECODE (ogs_nas_eps_decode_eps_mobile_identity, &x, "080910101032547698"), 9);
  CHECK_INT (x.imsi.type, OGS_NAS_EPS_MOBILE_IDENTITY_IMSI);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_eps_mobile_identity, &x), "080910101032547698");
  CHECK_INT (DECODE (ogs_nas_eps_decode_eps_mobile_identity, &x, "0b0910"), -1);       /* shorter than its length */
  CHECK_INT (DECODE (ogs_nas_eps_decode_eps_mobile_identity, &x,
                     "14f600f110800101c0de1234f600f110800101c0de"), -1);              /* longer than the IE allows */
}

TEST (ue_network_capability_and_esm_container)
{
  ogs_nas_ue_network_capability_t c;
  CHECK_INT (DECODE (ogs_nas_eps_decode_ue_network_capability, &c, "02e0e0"), 3);
  CHECK_INT (c.length, 2);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_ue_network_capability, &c), "02e0e0");
  ogs_nas_esm_message_container_t e;
  CHECK_INT (DECODE (ogs_nas_eps_decode_esm_message_container, &e, "00040201d011"), 6);
  CHECK_HEX (e.buffer, e.length, "0201d011");
  CHECK_STR (ENCODED (ogs_nas_eps_encode_esm_message_container, &e), "00040201d011");
}

TEST (one_octet_ies)
{
  ogs_nas_emm_cause_t mm;
  CHECK_INT (DECODE (ogs_nas_eps_decode_emm_cause, &mm, "0b"), 1);
  CHECK_INT (mm, 11);
  ogs_nas_esm_cause_t sm;
  CHECK_INT (DECODE (ogs_nas_eps_decode_esm_cause, &sm, "1b"), 1);
  CHECK_INT (sm, 27);
  ogs_nas_detach_type_t d;
  CHECK_INT (DECODE (ogs_nas_eps_decode_detach_type, &d, "08"), 1);     /* switch off, EPS detach 0 */
  CHECK_INT (d.switch_off, 1);
  CHECK_INT (d.value, 0);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_detach_type, &d), "08");
  ogs_nas_identity_type_2_t t;
  CHECK_INT (DECODE (ogs_nas_eps_decode_identity_type_2, &t, "01"), 1);
  CHECK_INT (t.type, OGS_NAS_IDENTITY_TYPE_2_IMSI);
}

TEST (drx_parameter_and_tmsi_status)
{
  ogs_nas_drx_parameter_t d;
  CHECK_INT (DECODE (ogs_nas_eps_decode_drx_parameter, &d, "000a"), 2);
  CHECK_INT (d.split_pg_cycle_code, 0);
  CHECK_INT (d.non_DRX_timer, 2);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_drx_parameter, &d), "000a");
  ogs_nas_tmsi_status_t s;
  CHECK_INT (DECODE (ogs_nas_eps_decode_tmsi_status, &s, "91"), 1);
  CHECK_INT (s.type, 9);
  CHECK_INT (s.tmsi_flag, 1);
}

TEST (mobile_identity_lv)
{
  ogs_nas_mobile_identity_t x;
  CHECK_INT (DECODE (ogs_nas_eps_decode_mobile_identity, &x, "080910101032547698"), 9);
  CHECK_INT (x.length, 8);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_mobile_identity, &x), "080910101032547698");
}

TEST (access_point_name_labels_to_text_and_back)
{
  ogs_nas_access_point_name_t x;
  CHECK_INT (DECODE (ogs_nas_eps_decode_access_point_name, &x, "0908696e7465726e6574"), 10);
  CHECK_STR (x.apn, "internet");
  CHECK_STR (ENCODED (ogs_nas_eps_encode_access_point_name, &x), "0908696e7465726e6574");
}

TEST (pdn_request_type_and_esm_information_transfer_flag)
{
  ogs_nas_request_type_t r;
  CHECK_INT (DECODE (ogs_nas_eps_decode_request_type, &r, "11"), 1);   /* PDN type 1 (IPv4), request 1 (initial) */
  CHECK_INT (r.type, 1);
  CHECK_INT (r.value, 1);
  ogs_nas_esm_information_transfer_flag_t f;
  CHECK_INT (DECODE (ogs_nas_eps_decode_esm_information_transfer_flag, &f, "d1"), 1);
  CHECK_INT (f.type, 0xd);
  CHECK_INT (f.security_protected_required, 1);
}
