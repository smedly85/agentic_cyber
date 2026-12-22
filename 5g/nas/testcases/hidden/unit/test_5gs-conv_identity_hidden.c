/* Held-out dual of visible/unit/test_5gs-conv_identity.c (same tests, other PLMNs, identities and keys).
   5gs/conv.c: ogs_nas_5gs_suci_from_mobile_identity (TS 23.003 2.2B SUCI string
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
  /* IMSI SUPI, PLMN 208/93, routing indicator 0, null scheme, MSIN 1234567890. */
  ogs_nas_5gs_mobile_identity_t id = identity ("0102f839f0ff00002143658709");
  char *suci = ogs_nas_5gs_suci_from_mobile_identity (&id);
  CHECK_STR (suci, "suci-0-208-93-0-0-0-1234567890");
  ogs_free (suci);
}

TEST (suci_three_digit_mnc_and_short_routing_indicator)
{
  /* PLMN 311/480 (MNC 3 digits), routing indicator "251" (f-filled), MSIN 123456789 (odd: f filler). */
  ogs_nas_5gs_mobile_identity_t id = identity ("0113018452f1000021436587f9");
  char *suci = ogs_nas_5gs_suci_from_mobile_identity (&id);
  CHECK_STR (suci, "suci-0-311-480-251-0-0-123456789");
  ogs_free (suci);
}

TEST (suci_profile_a_scheme_output_is_hex)
{
  /* Protection scheme 1 (profile A), home network key id 9: the output is printed as hex. */
  ogs_nas_5gs_mobile_identity_t id = identity ("0102f839f0ff0109deadbeef01");
  char *suci = ogs_nas_5gs_suci_from_mobile_identity (&id);
  CHECK_STR (suci, "suci-0-208-93-0-1-9-deadbeef01");
  ogs_free (suci);
}

TEST (suci_other_supi_format_is_refused)
{
  ogs_nas_5gs_mobile_identity_t id = identity ("1102f839f0ff00002143658709");   /* network-specific identifier */
  CHECK (ogs_nas_5gs_suci_from_mobile_identity (&id) == NULL);
}

TEST (suci_unknown_protection_scheme_is_refused)
{
  ogs_nas_5gs_mobile_identity_t id = identity ("0102f839f0ff0f002143658709");   /* scheme 15 */
  CHECK (ogs_nas_5gs_suci_from_mobile_identity (&id) == NULL);
}

/* ---- IMSI digits from a null-scheme SUCI ---- */

TEST (imsi_to_bcd_two_digit_mnc)
{
  ogs_nas_5gs_mobile_identity_t id = identity ("0102f839f0ff00002143658709");
  char imsi[OGS_MAX_IMSI_BCD_LEN + 2];
  ogs_nas_5gs_imsi_to_bcd (&id, imsi);
  CHECK_STR (imsi, "208931234567890");
}

TEST (imsi_to_bcd_three_digit_mnc)
{
  ogs_nas_5gs_mobile_identity_t id = identity ("0113018452f1000021436587f9");
  char imsi[OGS_MAX_IMSI_BCD_LEN + 2];
  ogs_nas_5gs_imsi_to_bcd (&id, imsi);
  CHECK_STR (imsi, "311480123456789");
}

/* ---- 5G-GUTI ---- */

TEST (guti_to_nas_guti_and_back)
{
  /* 5G-GUTI: PLMN 208/93, AMF region 01, AMF set/pointer 0041, 5G-TMSI 89abcdef. */
  size_t n;
  uint8_t *raw = unhex ("f202f83901004189abcdef", &n);
  ogs_nas_5gs_guti_t guti;
  ogs_nas_5gs_mobile_identity_guti_to_nas_guti ((ogs_nas_5gs_mobile_identity_guti_t *) raw, &guti);
  CHECK_HEX (&guti.nas_plmn_id, 3, "02f839");
  CHECK_HEX (&guti.amf_id, 3, "010041");
  CHECK_U64 (guti.m_tmsi, 0x89abcdef);
  ogs_nas_5gs_mobile_identity_guti_t back;
  ogs_nas_5gs_nas_guti_to_mobility_identity_guti (&guti, &back);
  CHECK_HEX (&back, sizeof back, "f202f83901004189abcdef");
}

TEST (nas_guti_to_identity_sets_the_header)
{
  /* Octet 4 of the identity is 1111 0 010: spare bits, even, type 5G-GUTI. */
  ogs_nas_5gs_guti_t guti;
  memset (&guti, 0xa7, sizeof guti);
  guti.m_tmsi = 0x0badf00d;
  ogs_nas_5gs_mobile_identity_guti_t id;
  ogs_nas_5gs_nas_guti_to_mobility_identity_guti (&guti, &id);
  CHECK_HEX (&id, sizeof id, "f2a7a7a7a7a7a70badf00d");
}
