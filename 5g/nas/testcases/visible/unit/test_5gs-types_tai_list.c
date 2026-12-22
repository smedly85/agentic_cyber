/* 5gs/types.c: ogs_nas_5gs_tai_list_build, the 5GS tracking area identity list (TS 24.501
   9.11.3.9). Each partial list starts with an octet holding the type of list in bits 7-6 and
   the number of elements minus one in bits 5-1. Type 00: one PLMN and k TACs; type 01: one
   PLMN and the first of k consecutive TACs; type 10: k (PLMN, TAC) pairs. PLMNs are in NAS
   order (MCC digit 2|1, MNC digit 3|MCC digit 3, MNC digit 2|1, f for a missing digit 3) and
   TACs are 3 octets. Expected octets are worked out from the spec. */
#include "5gs/types.c"
#include "unit.h"

SIGNATURE (ogs_nas_5gs_tai_list_build, int, ogs_nas_5gs_tracking_area_identity_list_t *,
           ogs_5gs_tai0_list_t *, ogs_5gs_tai1_list_t *, ogs_5gs_tai2_list_t *);

static ogs_plmn_id_t
plmn (uint16_t mcc, uint16_t mnc, uint16_t mnc_len)
{
  ogs_plmn_id_t p;
  ogs_plmn_id_build (&p, mcc, mnc, mnc_len);
  return p;
}

/* Partial list `i` of a type 00 source: `n` TACs starting at `first`, `step` apart. */
static void
tai0 (ogs_5gs_tai0_list_t *s, int i, ogs_plmn_id_t p, int n, uint32_t first, uint32_t step)
{
  s->tai[i].type = OGS_TAI0_TYPE;
  s->tai[i].num = n;
  s->tai[i].plmn_id = p;
  for (int j = 0; j < n; j++)
    s->tai[i].tac[j].v = first + j * step;
}

static void
tai1 (ogs_5gs_tai1_list_t *s, int i, ogs_plmn_id_t p, int n, uint32_t first)
{
  s->tai[i].type = OGS_TAI1_TYPE;
  s->tai[i].num = n;
  s->tai[i].plmn_id = p;
  s->tai[i].tac.v = first;
}

TEST (type0_one_plmn_listed_tacs)
{
  ogs_5gs_tai0_list_t s0;
  ogs_nas_5gs_tracking_area_identity_list_t t;
  memset (&s0, 0, sizeof s0);
  tai0 (&s0, 0, plmn (1, 1, 2), 2, 0x000001, 1);
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, &s0, NULL, NULL), OGS_OK);
  /* type 00, 2 elements (coded 1); PLMN 001/01; TACs 000001 000002 */
  CHECK_HEX (t.buffer, t.length, "0100f110000001000002");
}

TEST (type1_one_plmn_consecutive_tacs)
{
  ogs_5gs_tai1_list_t s1;
  ogs_nas_5gs_tracking_area_identity_list_t t;
  memset (&s1, 0, sizeof s1);
  tai1 (&s1, 0, plmn (310, 260, 3), 4, 0x000064);
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, NULL, &s1, NULL), OGS_OK);
  /* type 01, 4 elements (coded 3); PLMN 310/260; first TAC 000064 */
  CHECK_HEX (t.buffer, t.length, "23130062000064");
}

TEST (type2_plmn_and_tac_pairs)
{
  ogs_5gs_tai2_list_t s2;
  ogs_nas_5gs_tracking_area_identity_list_t t;
  memset (&s2, 0, sizeof s2);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 2;
  s2.tai[0].plmn_id = plmn (1, 1, 2);
  s2.tai[0].tac.v = 0x000001;
  s2.tai[1].plmn_id = plmn (310, 260, 3);
  s2.tai[1].tac.v = 0x0a0b0c;
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, NULL, NULL, &s2), OGS_OK);
  CHECK_HEX (t.buffer, t.length, "4100f1100000011300620a0b0c");
}

TEST (partial_lists_in_source_order)
{
  /* Two type 00 lists, then a type 01 list, then the type 10 list. */
  ogs_5gs_tai0_list_t s0;
  ogs_5gs_tai1_list_t s1;
  ogs_5gs_tai2_list_t s2;
  ogs_nas_5gs_tracking_area_identity_list_t t;
  memset (&s0, 0, sizeof s0);
  memset (&s1, 0, sizeof s1);
  memset (&s2, 0, sizeof s2);
  tai0 (&s0, 0, plmn (1, 1, 2), 1, 0x000007, 0);
  tai0 (&s0, 1, plmn (310, 260, 3), 1, 0x000008, 0);
  tai1 (&s1, 0, plmn (1, 1, 2), 2, 0x000010);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 1;
  s2.tai[0].plmn_id = plmn (1, 1, 2);
  s2.tai[0].tac.v = 0x000020;
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, &s0, &s1, &s2), OGS_OK);
  CHECK_HEX (t.buffer, t.length,
             "0000f110000007" "00130062000008" "2100f110000010" "4000f110000020");
}

TEST (no_sources_build_an_empty_list)
{
  ogs_nas_5gs_tracking_area_identity_list_t t;
  memset (&t, 0xa5, sizeof t);
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, NULL, NULL, NULL), OGS_OK);
  CHECK_INT (t.length, 0);
}

TEST (sixteen_tais_fit)
{
  /* 16 TAIs is the maximum a list may hold: 1 + 6 x 16 = 97 octets as one type 10 list. */
  ogs_5gs_tai2_list_t s2;
  ogs_nas_5gs_tracking_area_identity_list_t t;
  memset (&s2, 0, sizeof s2);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 16;
  for (int i = 0; i < 16; i++)
    {
      s2.tai[i].plmn_id = plmn (1, 1, 2);
      s2.tai[i].tac.v = 0x100 + i;
    }
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, NULL, NULL, &s2), OGS_OK);
  CHECK_INT (t.length, 97);
  CHECK_HEX (t.buffer, 7, "4f00f110000100");
  CHECK_HEX (t.buffer + 91, 6, "00f11000010f");
}

TEST (overflow_is_an_error_and_keeps_the_lists_that_fit)
{
  /* Two type 00 lists of 16 TACs (52 octets each) and a type 01 list (7) make 111 octets;
     a second type 01 list would make 118. */
  ogs_5gs_tai0_list_t s0;
  ogs_5gs_tai1_list_t s1;
  ogs_nas_5gs_tracking_area_identity_list_t t;
  memset (&s0, 0, sizeof s0);
  memset (&s1, 0, sizeof s1);
  tai0 (&s0, 0, plmn (1, 1, 2), 16, 0x000100, 1);
  tai0 (&s0, 1, plmn (1, 1, 2), 16, 0x000200, 1);
  tai1 (&s1, 0, plmn (1, 1, 2), 1, 0x000300);
  tai1 (&s1, 1, plmn (1, 1, 2), 1, 0x000400);
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, &s0, &s1, NULL), OGS_ERROR);
  CHECK_INT (t.length, 111);
  CHECK_HEX (t.buffer + 104, 7, "2000f110000300");
}
