/* Held-out dual of visible/unit/test_eps-conv_imsi.c (same tests, other IMSIs).
   eps/conv.c: ogs_nas_eps_imsi_to_bcd and ogs_nas_imsi_to_buffer on a TS 24.008 10.5.1.4
   IMSI mobile identity (digit 1 in bits 8-5 of the first octet with odd/even and type,
   then two digits per octet, low nibble first; an even count ends with an f filler).  */
#include "eps/conv.c"
#include "unit.h"

SIGNATURE (ogs_nas_eps_imsi_to_bcd, void, const ogs_nas_mobile_identity_imsi_t *, uint8_t, char *);
SIGNATURE (ogs_nas_imsi_to_buffer, void, const ogs_nas_mobile_identity_imsi_t *, uint8_t, uint8_t *, uint8_t *);

static ogs_nas_mobile_identity_imsi_t const *
imsi (char const *hex, uint8_t *len)
{
  size_t n;
  uint8_t *b = unhex (hex, &n);
  *len = (uint8_t) n;
  return (ogs_nas_mobile_identity_imsi_t const *) b;
}

TEST (imsi_to_bcd_fifteen_digits)
{
  uint8_t len;
  char bcd[32];
  const ogs_nas_mobile_identity_imsi_t *id = imsi ("2980390000000010", &len);   /* sets len before it is read */
  ogs_nas_eps_imsi_to_bcd (id, len, bcd);   /* odd: 15 digits */
  CHECK_STR (bcd, "208930000000001");
}

TEST (imsi_to_bcd_fourteen_digits_drops_the_filler)
{
  uint8_t len;
  char bcd[32];
  const ogs_nas_mobile_identity_imsi_t *id = imsi ("41060021436587f9", &len);   /* sets len before it is read */
  ogs_nas_eps_imsi_to_bcd (id, len, bcd);   /* even: f filler */
  CHECK_STR (bcd, "46000123456789");
}

TEST_XFAIL (imsi_to_buffer_odd_count_ends_with_the_f_filler,
            "ogs_nas_imsi_to_buffer leaves the high nibble of the last octet 0 for an odd digit "
            "count, where TBCD (and Open5GS's own ogs_bcd_to_buffer) puts the f filler, so the "
            "buffer reads back as one digit too many")
{
  uint8_t len, buf[16], buf_len = 0;
  const ogs_nas_mobile_identity_imsi_t *id = imsi ("2980390000000010", &len);   /* sets len before it is read */
  ogs_nas_imsi_to_buffer (id, len, buf, &buf_len);
  CHECK_INT (buf_len, 8);
  CHECK_HEX (buf, buf_len, "02980300000000f1");
}

TEST_REF_PIN (imsi_to_buffer_odd_count_as_reference, "imsi_to_buffer_odd_count_ends_with_the_f_filler")
{
  uint8_t len, buf[16], buf_len = 0;
  const ogs_nas_mobile_identity_imsi_t *id = imsi ("2980390000000010", &len);   /* sets len before it is read */
  ogs_nas_imsi_to_buffer (id, len, buf, &buf_len);
  CHECK_INT (buf_len, 8);
  CHECK_HEX (buf, buf_len, "0298030000000001");
}

TEST (imsi_to_buffer_even_count_is_one_octet_shorter)
{
  uint8_t len, buf[16], buf_len = 0;
  const ogs_nas_mobile_identity_imsi_t *id = imsi ("41060021436587f9", &len);   /* sets len before it is read */
  ogs_nas_imsi_to_buffer (id, len, buf, &buf_len);
  CHECK_INT (buf_len, 7);
  CHECK_HEX (buf, buf_len, "64001032547698");   /* TBCD: digit pairs, the first in the low nibble */
}
