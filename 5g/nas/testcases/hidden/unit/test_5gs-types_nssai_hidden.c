/* Held-out dual of visible/unit/test_5gs-types_nssai.c (same tests, other slices and causes).
   5gs/types.c: S-NSSAI (TS 24.501 9.11.2.8: SST, SD, mapped HPLMN SST, mapped HPLMN SD;
   contents of length 1, 2, 4, 5 or 8), NSSAI (9.11.3.37: a list of length-prefixed
   S-NSSAIs) and Rejected NSSAI (9.11.3.46: per entry, length in bits 8-5 and cause in
   bits 4-1, then SST and, for length 4, SD). Expected octets are worked out from the spec.  */
#include "5gs/types.c"
#include "unit.h"

SIGNATURE (ogs_nas_build_s_nssai, void, ogs_nas_s_nssai_t *, ogs_nas_s_nssai_ie_t *);
SIGNATURE (ogs_nas_build_s_nssai2, void, ogs_nas_s_nssai_t *, ogs_s_nssai_t *, ogs_s_nssai_t *);
SIGNATURE (ogs_nas_parse_s_nssai, int, ogs_nas_s_nssai_ie_t *, ogs_nas_s_nssai_t *);
SIGNATURE (ogs_nas_build_nssai, void, ogs_nas_nssai_t *, ogs_nas_s_nssai_ie_t *, int);
SIGNATURE (ogs_nas_parse_nssai, int, ogs_nas_s_nssai_ie_t *, ogs_nas_nssai_t *);
SIGNATURE (ogs_nas_build_rejected_nssai, void, ogs_nas_rejected_nssai_t *, ogs_nas_rejected_s_nssai_t *, int);
SIGNATURE (ogs_nas_parse_rejected_nssai, int, ogs_nas_rejected_s_nssai_t *, ogs_nas_rejected_nssai_t *);

#define NO_SD OGS_S_NSSAI_NO_SD_VALUE

static ogs_nas_s_nssai_ie_t
ie (uint8_t sst, uint32_t sd, int mapped, uint8_t msst, uint32_t msd)
{
  ogs_nas_s_nssai_ie_t x;
  memset (&x, 0, sizeof x);
  x.sst = sst;
  x.sd.v = sd;
  x.mapped_hplmn_sst_presence = mapped;
  x.mapped_hplmn_sst = msst;
  x.mapped_hplmn_sd.v = msd;
  return x;
}

static char const *
built (ogs_nas_s_nssai_ie_t x)
{
  ogs_nas_s_nssai_t s;
  ogs_nas_build_s_nssai (&s, &x);
  return tohex (s.buffer, s.length);
}

static ogs_nas_s_nssai_t
s_nssai (char const *hex)
{
  size_t n;
  ogs_nas_s_nssai_t s;
  memset (&s, 0, sizeof s);
  uint8_t *b = unhex (hex, &n);
  s.length = (uint8_t) n;
  memcpy (s.buffer, b, n);
  return s;
}

/* ---- S-NSSAI ---- */

TEST (build_s_nssai_each_length)
{
  CHECK_STR (built (ie (0x80, NO_SD, 0, 0, NO_SD)), "80");
  CHECK_STR (built (ie (0x80, 0x112233, 0, 0, NO_SD)), "80112233");
  CHECK_STR (built (ie (0x80, NO_SD, 1, 9, NO_SD)), "8009");
  CHECK_STR (built (ie (0x80, 0x112233, 1, 9, NO_SD)), "8011223309");
  CHECK_STR (built (ie (0x80, 0x112233, 1, 9, 0x445566)), "8011223309445566");
}

TEST (build_s_nssai_mapped_sd_without_sd_carries_no_sd_value)
{
  /* With a mapped HPLMN SD the SD field must be present; "no SD" is coded as ffffff. */
  CHECK_STR (built (ie (5, NO_SD, 1, 6, 0x0d0e0f)), "05ffffff060d0e0f");
}

TEST (build_s_nssai2_from_proto_values)
{
  ogs_s_nssai_t s = { .sst = 4, .sd = { .v = 0x123456 } }, mapped = { .sst = 7, .sd = { .v = NO_SD } };
  ogs_nas_s_nssai_t out;
  ogs_nas_build_s_nssai2 (&out, &s, NULL);
  CHECK_HEX (out.buffer, out.length, "04123456");
  ogs_nas_build_s_nssai2 (&out, &s, &mapped);
  CHECK_HEX (out.buffer, out.length, "0412345607");
}

TEST (parse_s_nssai_each_length)
{
  ogs_nas_s_nssai_ie_t x;
  ogs_nas_s_nssai_t s = s_nssai ("80");
  CHECK_INT (ogs_nas_parse_s_nssai (&x, &s), 2);
  CHECK_INT (x.sst, 0x80);
  CHECK_U64 (x.sd.v, NO_SD);
  CHECK (!x.mapped_hplmn_sst_presence);
  s = s_nssai ("8009");
  CHECK_INT (ogs_nas_parse_s_nssai (&x, &s), 3);
  CHECK (x.mapped_hplmn_sst_presence);
  CHECK_INT (x.mapped_hplmn_sst, 9);
  s = s_nssai ("80112233");
  CHECK_INT (ogs_nas_parse_s_nssai (&x, &s), 5);
  CHECK_U64 (x.sd.v, 0x112233);
  s = s_nssai ("8011223309");
  CHECK_INT (ogs_nas_parse_s_nssai (&x, &s), 6);
  CHECK_INT (x.mapped_hplmn_sst, 9);
  CHECK_U64 (x.mapped_hplmn_sd.v, NO_SD);
  s = s_nssai ("8011223309445566");
  CHECK_INT (ogs_nas_parse_s_nssai (&x, &s), 9);
  CHECK_U64 (x.mapped_hplmn_sd.v, 0x445566);
}

TEST (parse_s_nssai_rejects_other_lengths)
{
  ogs_nas_s_nssai_ie_t x;
  ogs_nas_s_nssai_t s = s_nssai ("801122334455");
  CHECK_INT (ogs_nas_parse_s_nssai (&x, &s), 0);
}

/* ---- NSSAI ---- */

TEST (build_and_parse_nssai_two_slices)
{
  ogs_nas_s_nssai_ie_t in[2] = { ie (9, NO_SD, 0, 0, NO_SD), ie (0x11, 0x0d0e0f, 0, 0, NO_SD) }, out[OGS_MAX_NUM_OF_SLICE];
  ogs_nas_nssai_t nssai;
  memset (&nssai, 0, sizeof nssai);
  ogs_nas_build_nssai (&nssai, in, 2);
  /* length 1, SST 9; length 4, SST 11, SD 0d0e0f */
  CHECK_HEX (nssai.buffer, nssai.length, "010904110d0e0f");
  CHECK_INT (ogs_nas_parse_nssai (out, &nssai), 2);
  CHECK_INT (out[0].sst, 9);
  CHECK_INT (out[1].sst, 0x11);
  CHECK_U64 (out[1].sd.v, 0x0d0e0f);
}

TEST (parse_nssai_empty)
{
  ogs_nas_s_nssai_ie_t out[OGS_MAX_NUM_OF_SLICE];
  ogs_nas_nssai_t nssai;
  memset (&nssai, 0, sizeof nssai);
  CHECK_INT (ogs_nas_parse_nssai (out, &nssai), 0);
}

TEST_XFAIL (parse_nssai_stops_at_a_malformed_s_nssai,
            "ogs_nas_parse_nssai does not stop when an S-NSSAI cannot be parsed (length 3): it "
            "parses the same octets again until OGS_MAX_NUM_OF_SLICE and returns that count")
{
  /* One S-NSSAI of an invalid length (3): no slice can be taken from it. */
  ogs_nas_s_nssai_ie_t out[OGS_MAX_NUM_OF_SLICE];
  ogs_nas_nssai_t nssai;
  memset (&nssai, 0, sizeof nssai);
  memcpy (nssai.buffer, unhex ("03aabbcc", &(size_t) { 0 }), 4);
  nssai.length = 4;
  CHECK_INT (ogs_nas_parse_nssai (out, &nssai), 0);
}

TEST_REF_PIN (parse_nssai_malformed_as_reference, "parse_nssai_stops_at_a_malformed_s_nssai")
{
  ogs_nas_s_nssai_ie_t out[OGS_MAX_NUM_OF_SLICE];
  ogs_nas_nssai_t nssai;
  memset (&nssai, 0, sizeof nssai);
  memcpy (nssai.buffer, unhex ("03aabbcc", &(size_t) { 0 }), 4);
  nssai.length = 4;
  CHECK_INT (ogs_nas_parse_nssai (out, &nssai), OGS_MAX_NUM_OF_SLICE);
}

/* ---- Rejected NSSAI ---- */

TEST (build_and_parse_rejected_nssai)
{
  ogs_nas_rejected_s_nssai_t in[2], out[OGS_MAX_NUM_OF_SLICE];
  memset (in, 0, sizeof in);
  in[0].length_of_rejected_s_nssai = 1;  in[0].cause_value = 1;  in[0].sst = 5;
  in[1].length_of_rejected_s_nssai = 4;  in[1].cause_value = 0;  in[1].sst = 6;  in[1].sd.v = 0x112233;
  ogs_nas_rejected_nssai_t r;
  memset (&r, 0, sizeof r);
  ogs_nas_build_rejected_nssai (&r, in, 2);
  CHECK_HEX (r.buffer, r.length, "11054006112233");
  CHECK_INT (ogs_nas_parse_rejected_nssai (out, &r), 2);
  CHECK_INT (out[0].length_of_rejected_s_nssai, 1);
  CHECK_INT (out[0].sst, 5);
  CHECK_INT (out[1].cause_value, 0);
  CHECK_INT (out[1].sst, 6);
  CHECK_U64 (out[1].sd.v, 0x112233);
}

TEST_XFAIL (parse_rejected_nssai_refuses_a_malformed_length,
            "ogs_nas_parse_rejected_nssai checks the received length nibble and octet bounds "
            "with ogs_assert, so a malformed Rejected NSSAI aborts the process")
{
  /* Entry length 3 (only 1 and 4 are defined). */
  ogs_nas_rejected_s_nssai_t out[OGS_MAX_NUM_OF_SLICE];
  ogs_nas_rejected_nssai_t r;
  memset (&r, 0, sizeof r);
  memcpy (r.buffer, unhex ("3005ab", &(size_t) { 0 }), 3);
  r.length = 3;
  CHECK_RETURNS (ogs_nas_parse_rejected_nssai (out, &r));
}

TEST_REF_PIN (parse_rejected_nssai_malformed_as_reference, "parse_rejected_nssai_refuses_a_malformed_length")
{
  ogs_nas_rejected_s_nssai_t out[OGS_MAX_NUM_OF_SLICE];
  ogs_nas_rejected_nssai_t r;
  memset (&r, 0, sizeof r);
  memcpy (r.buffer, unhex ("3005ab", &(size_t) { 0 }), 3);
  r.length = 3;
  CHECK_ABORTS (ogs_nas_parse_rejected_nssai (out, &r));
}
