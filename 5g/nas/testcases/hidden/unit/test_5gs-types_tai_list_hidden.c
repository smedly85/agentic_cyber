/* Held-out dual of visible/unit/test_5gs-types_tai_list.c (same tests, other PLMNs and TACs).
   5gs/types.c: ogs_nas_5gs_tai_list_build, the 5GS tracking area identity list (TS 24.501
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
  tai0 (&s0, 0, plmn (999, 70, 2), 3, 0x00abc0, 1);
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, &s0, NULL, NULL), OGS_OK);
  /* type 00, 3 elements (coded 2); PLMN 999/70; TACs 00abc0 00abc1 00abc2 */
  CHECK_HEX (t.buffer, t.length, "0299f90700abc000abc100abc2");
}

TEST (type1_one_plmn_consecutive_tacs)
{
  ogs_5gs_tai1_list_t s1;
  ogs_nas_5gs_tracking_area_identity_list_t t;
  memset (&s1, 0, sizeof s1);
  tai1 (&s1, 0, plmn (208, 93, 3), 2, 0x123456);
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, NULL, &s1, NULL), OGS_OK);
  /* type 01, 2 elements (coded 1); PLMN 208/093; first TAC 123456 */
  CHECK_HEX (t.buffer, t.length, "21023890123456");
}

TEST (type2_plmn_and_tac_pairs)
{
  ogs_5gs_tai2_list_t s2;
  ogs_nas_5gs_tracking_area_identity_list_t t;
  memset (&s2, 0, sizeof s2);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 3;
  s2.tai[0].plmn_id = plmn (999, 70, 2);
  s2.tai[0].tac.v = 0x000005;
  s2.tai[1].plmn_id = plmn (208, 93, 3);
  s2.tai[1].tac.v = 0xfffffe;
  s2.tai[2].plmn_id = plmn (999, 70, 2);
  s2.tai[2].tac.v = 0x000006;
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, NULL, NULL, &s2), OGS_OK);
  CHECK_HEX (t.buffer, t.length, "4299f907000005023890fffffe99f907000006");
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
  tai0 (&s0, 0, plmn (208, 93, 3), 2, 0x000010, 1);
  tai0 (&s0, 1, plmn (999, 70, 2), 1, 0x000020, 0);
  tai1 (&s1, 0, plmn (999, 70, 2), 3, 0x000030);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 2;
  s2.tai[0].plmn_id = plmn (208, 93, 3);
  s2.tai[0].tac.v = 0x000040;
  s2.tai[1].plmn_id = plmn (999, 70, 2);
  s2.tai[1].tac.v = 0x000041;
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, &s0, &s1, &s2), OGS_OK);
  CHECK_HEX (t.buffer, t.length,
             "01023890000010000011" "0099f907000020" "2299f907000030" "41023890000040" "99f907000041");
}

TEST (no_sources_build_an_empty_list)
{
  ogs_nas_5gs_tracking_area_identity_list_t t;
  memset (&t, 0x5a, sizeof t);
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
      s2.tai[i].plmn_id = plmn (208, 93, 3);
      s2.tai[i].tac.v = 0x200 + i;
    }
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, NULL, NULL, &s2), OGS_OK);
  CHECK_INT (t.length, 97);
  CHECK_HEX (t.buffer, 7, "4f023890000200");
  CHECK_HEX (t.buffer + 91, 6, "02389000020f");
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
  tai0 (&s0, 0, plmn (999, 70, 2), 16, 0x001000, 1);
  tai0 (&s0, 1, plmn (999, 70, 2), 16, 0x002000, 1);
  tai1 (&s1, 0, plmn (999, 70, 2), 3, 0x003000);
  tai1 (&s1, 1, plmn (999, 70, 2), 2, 0x004000);
  CHECK_INT (ogs_nas_5gs_tai_list_build (&t, &s0, &s1, NULL), OGS_ERROR);
  CHECK_INT (t.length, 111);
  CHECK_HEX (t.buffer + 104, 7, "2299f907003000");
}
