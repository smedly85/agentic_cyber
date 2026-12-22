/* 5gs/conv.c: ogs_nas_5gs_suci_from_mobile_identity (TS 23.003 2.2B SUCI string
   suci-<SUPI type>-<MCC>-<MNC>-<routing indicator>-<scheme>-<key id>-<scheme output>),
   ogs_nas_5gs_imsi_to_bcd, and the 5G-GUTI conversions. Mobile identities are TS 24.501
   9.11.3.4 octets (the value part, from the first octet after the length).  */
#include "5gs/conv.c"
#include "unit.h"

SIGNATURE (ogs_nas_5gs_suci_from_mobile_identity, char *, ogs_nas_5gs_mobile_identity_t *);
SIGNATURE (ogs_nas_5gs_imsi_to_bcd, void, ogs_nas_5gs_mobile_identity_t *, char *);
SIGNATURE (ogs_nas_5gs_mobile_identity_guti_to_nas_guti, void, ogs_nas_5gs_mobile_identity_guti_t *, ogs_nas_5gs_guti_t *);
SIGNATURE (ogs_nas_5gs_nas_guti_to_mobility_identity_guti, void, ogs_nas_5gs_guti_t *, ogs_nas_5gs_mobile_identity_guti_t *);

static ogs_nas_5gs_mobile_identity_t
identity (char const *hex)
{
  size_t n;
  ogs_nas_5gs_mobile_identity_t id;
  id.buffer = unhex (hex, &n);
  id.length = (uint16_t) n;
  return id;
}

/* ---- SUCI ---- */

TEST (suci_null_scheme)
{
  /* IMSI SUPI, PLMN 001/01, routing indicator 0000, null scheme, MSIN 0123456789. */
  ogs_nas_5gs_mobile_identity_t id = identity ("0100f110000000001032547698");
  char *suci = ogs_nas_5gs_suci_from_mobile_identity (&id);
  CHECK_STR (suci, "suci-0-001-01-0000-0-0-0123456789");
  ogs_free (suci);
}

TEST (suci_three_digit_mnc_and_short_routing_indicator)
{
  /* PLMN 310/410 (MNC 3 digits), routing indicator "17" (f-filled), MSIN 987654321 (odd: f filler). */
  ogs_nas_5gs_mobile_identity_t id = identity ("0113001471ff000089674523f1");
  char *suci = ogs_nas_5gs_suci_from_mobile_identity (&id);
  CHECK_STR (suci, "suci-0-310-410-17-0-0-987654321");
  ogs_free (suci);
}

TEST (suci_profile_a_scheme_output_is_hex)
{
  /* Protection scheme 1 (profile A), home network key id 5: the output is printed as hex. */
  ogs_nas_5gs_mobile_identity_t id = identity ("0100f110000001050a0b0c0d");
  char *suci = ogs_nas_5gs_suci_from_mobile_identity (&id);
  CHECK_STR (suci, "suci-0-001-01-0000-1-5-0a0b0c0d");
  ogs_free (suci);
}

TEST (suci_other_supi_format_is_refused)
{
  ogs_nas_5gs_mobile_identity_t id = identity ("1100f110000000001032547698");   /* network-specific identifier */
  CHECK (ogs_nas_5gs_suci_from_mobile_identity (&id) == NULL);
}

TEST (suci_unknown_protection_scheme_is_refused)
{
  ogs_nas_5gs_mobile_identity_t id = identity ("0100f110000003001032547698");   /* scheme 3 */
  CHECK (ogs_nas_5gs_suci_from_mobile_identity (&id) == NULL);
}

/* ---- IMSI digits from a null-scheme SUCI ---- */

TEST (imsi_to_bcd_two_digit_mnc)
{
  ogs_nas_5gs_mobile_identity_t id = identity ("0100f110000000001032547698");
  char imsi[OGS_MAX_IMSI_BCD_LEN + 2];
  ogs_nas_5gs_imsi_to_bcd (&id, imsi);
  CHECK_STR (imsi, "001010123456789");
}

TEST (imsi_to_bcd_three_digit_mnc)
{
  ogs_nas_5gs_mobile_identity_t id = identity ("0113001471ff000089674523f1");
  char imsi[OGS_MAX_IMSI_BCD_LEN + 2];
  ogs_nas_5gs_imsi_to_bcd (&id, imsi);
  CHECK_STR (imsi, "310410987654321");
}

/* ---- 5G-GUTI ---- */

TEST (guti_to_nas_guti_and_back)
{
  /* 5G-GUTI: PLMN 001/01, AMF region ca, AMF set/pointer fe40, 5G-TMSI 12345678. */
  size_t n;
  uint8_t *raw = unhex ("f200f110cafe4012345678", &n);
  ogs_nas_5gs_guti_t guti;
  ogs_nas_5gs_mobile_identity_guti_to_nas_guti ((ogs_nas_5gs_mobile_identity_guti_t *) raw, &guti);
  CHECK_HEX (&guti.nas_plmn_id, 3, "00f110");
  CHECK_HEX (&guti.amf_id, 3, "cafe40");
  CHECK_U64 (guti.m_tmsi, 0x12345678);
  ogs_nas_5gs_mobile_identity_guti_t back;
  ogs_nas_5gs_nas_guti_to_mobility_identity_guti (&guti, &back);
  CHECK_HEX (&back, sizeof back, "f200f110cafe4012345678");
}

TEST (nas_guti_to_identity_sets_the_header)
{
  /* Octet 4 of the identity is 1111 0 010: spare bits, even, type 5G-GUTI. */
  ogs_nas_5gs_guti_t guti;
  memset (&guti, 0x5a, sizeof guti);
  guti.m_tmsi = 0x01020304;
  ogs_nas_5gs_mobile_identity_guti_t id;
  ogs_nas_5gs_nas_guti_to_mobility_identity_guti (&guti, &id);
  CHECK_HEX (&id, sizeof id, "f25a5a5a5a5a5a01020304");
}
