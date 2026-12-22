/* Held-out dual of visible/unit/test_eps-ies_corpus.c (same tests, the corpus's held-out values).
   eps/ies.c: the IE decoders and encoders of every EPS IE the nas case corpus uses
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
  /* NAS key set identifier (TSC 0, value 0) in bits 8-5; EPS attach type 2 (combined). */
  ogs_nas_eps_attach_type_t x;
  CHECK_INT (DECODE (ogs_nas_eps_decode_eps_attach_type, &x, "02"), 1);
  CHECK_INT (x.nas_key_set_identifier, 0);
  CHECK_INT (x.value, 2);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_eps_attach_type, &x), "02");
}

TEST (eps_mobile_identity_guti_fields_in_host_order)
{
  /* GUTI: f6, PLMN 208/93, MME group 0002, MME code 02, M-TMSI 4a5b6c7d. */
  ogs_nas_eps_mobile_identity_t x;
  CHECK_INT (DECODE (ogs_nas_eps_decode_eps_mobile_identity, &x, "0bf602f8390002024a5b6c7d"), 12);
  CHECK_INT (x.length, 11);
  CHECK_INT (x.guti.type, OGS_NAS_EPS_MOBILE_IDENTITY_GUTI);
  CHECK_INT (x.guti.mme_gid, 0x0002);
  CHECK_INT (x.guti.mme_code, 0x02);
  CHECK_U64 (x.guti.m_tmsi, 0x4a5b6c7d);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_eps_mobile_identity, &x), "0bf602f8390002024a5b6c7d");
}

TEST (eps_mobile_identity_guti_encode_sets_the_spare_nibble)
{
  ogs_nas_eps_mobile_identity_t x;
  DECODE (ogs_nas_eps_decode_eps_mobile_identity, &x, "0b0602f8390002024a5b6c7d");   /* spare 0 received */
  CHECK_STR (ENCODED (ogs_nas_eps_encode_eps_mobile_identity, &x), "0bf602f8390002024a5b6c7d");
}

TEST (eps_mobile_identity_imsi_and_bounds)
{
  ogs_nas_eps_mobile_identity_t x;
  CHECK_INT (DECODE (ogs_nas_eps_decode_eps_mobile_identity, &x, "082980390000000010"), 9);
  CHECK_INT (x.imsi.type, OGS_NAS_EPS_MOBILE_IDENTITY_IMSI);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_eps_mobile_identity, &x), "082980390000000010");
  CHECK_INT (DECODE (ogs_nas_eps_decode_eps_mobile_identity, &x, "0b2980"), -1);       /* shorter than its length */
  CHECK_INT (DECODE (ogs_nas_eps_decode_eps_mobile_identity, &x,
                     "14f602f8390002024a5b6c7df602f8390002024a5b"), -1);              /* longer than the IE allows */
}

TEST (ue_network_capability_and_esm_container)
{
  ogs_nas_ue_network_capability_t c;
  CHECK_INT (DECODE (ogs_nas_eps_decode_ue_network_capability, &c, "04f0f0c0c0"), 5);
  CHECK_INT (c.length, 4);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_ue_network_capability, &c), "04f0f0c0c0");
  ogs_nas_esm_message_container_t e;
  CHECK_INT (DECODE (ogs_nas_eps_decode_esm_message_container, &e, "00040202d031"), 6);
  CHECK_HEX (e.buffer, e.length, "0202d031");
  CHECK_STR (ENCODED (ogs_nas_eps_encode_esm_message_container, &e), "00040202d031");
}

TEST (one_octet_ies)
{
  ogs_nas_emm_cause_t mm;
  CHECK_INT (DECODE (ogs_nas_eps_decode_emm_cause, &mm, "0e"), 1);
  CHECK_INT (mm, 14);
  ogs_nas_esm_cause_t sm;
  CHECK_INT (DECODE (ogs_nas_eps_decode_esm_cause, &sm, "1a"), 1);
  CHECK_INT (sm, 26);
  ogs_nas_detach_type_t d;
  CHECK_INT (DECODE (ogs_nas_eps_decode_detach_type, &d, "0a"), 1);     /* switch off, detach type 2 */
  CHECK_INT (d.switch_off, 1);
  CHECK_INT (d.value, 2);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_detach_type, &d), "0a");
  ogs_nas_identity_type_2_t t;
  CHECK_INT (DECODE (ogs_nas_eps_decode_identity_type_2, &t, "02"), 1);
  CHECK_INT (t.type, OGS_NAS_IDENTITY_TYPE_2_IMEI);
}

TEST (drx_parameter_and_tmsi_status)
{
  ogs_nas_drx_parameter_t d;
  CHECK_INT (DECODE (ogs_nas_eps_decode_drx_parameter, &d, "0905"), 2);
  CHECK_INT (d.split_pg_cycle_code, 9);
  CHECK_INT (d.non_DRX_timer, 5);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_drx_parameter, &d), "0905");
  ogs_nas_tmsi_status_t s;
  CHECK_INT (DECODE (ogs_nas_eps_decode_tmsi_status, &s, "90"), 1);
  CHECK_INT (s.type, 9);
  CHECK_INT (s.tmsi_flag, 0);
}

TEST (mobile_identity_lv)
{
  ogs_nas_mobile_identity_t x;
  CHECK_INT (DECODE (ogs_nas_eps_decode_mobile_identity, &x, "082980390000000010"), 9);
  CHECK_INT (x.length, 8);
  CHECK_STR (ENCODED (ogs_nas_eps_encode_mobile_identity, &x), "082980390000000010");
}

TEST (access_point_name_labels_to_text_and_back)
{
  ogs_nas_access_point_name_t x;
  CHECK_INT (DECODE (ogs_nas_eps_decode_access_point_name, &x, "0403696d73"), 5);
  CHECK_STR (x.apn, "ims");
  CHECK_STR (ENCODED (ogs_nas_eps_encode_access_point_name, &x), "0403696d73");
}

TEST (pdn_request_type_and_esm_information_transfer_flag)
{
  ogs_nas_request_type_t r;
  CHECK_INT (DECODE (ogs_nas_eps_decode_request_type, &r, "31"), 1);   /* PDN type 3 (IPv4v6), request 1 (initial) */
  CHECK_INT (r.type, 3);
  CHECK_INT (r.value, 1);
  ogs_nas_esm_information_transfer_flag_t f;
  CHECK_INT (DECODE (ogs_nas_eps_decode_esm_information_transfer_flag, &f, "d0"), 1);
  CHECK_INT (f.type, 0xd);
  CHECK_INT (f.security_protected_required, 0);
}
