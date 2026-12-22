/* common/security.c: ogs_nas_mac_calculate and ogs_nas_encrypt with 128-NIA2/EIA2 (AES-CMAC)
   and 128-NEA2/EEA2 (AES-CTR). Expected values are not from Open5GS: one is TS 33.401
   §C.2.2 128-EIA2 Test Set 2, the others were computed with OpenSSL 3 (`openssl mac CMAC`,
   `openssl enc -aes-128-ctr`) over the input layout of TS 33.401 Annex B (COUNT, BEARER,
   DIRECTION, zero padding).  */
#include "common/security.c"
#include "unit.h"

SIGNATURE (ogs_nas_mac_calculate, void, uint8_t, uint8_t *, uint32_t, uint8_t, uint8_t, ogs_pkbuf_t *, uint8_t *);
SIGNATURE (ogs_nas_encrypt, void, uint8_t, uint8_t *, uint32_t, uint8_t, uint8_t, ogs_pkbuf_t *);

static void
mac_of (char const *key, uint32_t count, uint8_t bearer, uint8_t dir, char const *msg, uint8_t mac[4])
{
  size_t n;
  uint8_t k[16];
  memcpy (k, unhex (key, &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex (msg);
  ogs_nas_mac_calculate (OGS_NAS_SECURITY_ALGORITHMS_128_NIA2, k, count, bearer, dir, pk, mac);
  ogs_pkbuf_free (pk);
}

static char const *
cipher_of (char const *key, uint32_t count, uint8_t bearer, uint8_t dir, char const *msg)
{
  size_t n;
  uint8_t k[16];
  memcpy (k, unhex (key, &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex (msg);
  ogs_nas_encrypt (OGS_NAS_SECURITY_ALGORITHMS_128_NEA2, k, count, bearer, dir, pk);
  char const *out = tohex (pk->data, pk->len);
  ogs_pkbuf_free (pk);
  return out;
}

/* ---- ogs_nas_mac_calculate ---- */

TEST (mac_nia2_spec_test_set)
{
  uint8_t mac[4];
  /* TS 33.401 §C.2.2, 128-EIA2 Test Set 2: COUNT 398a59b4, BEARER 1a, DIRECTION 1. */
  mac_of ("d3c5d592327fb11c4035c6680af8c6d1", 0x398a59b4, 0x1a, 1, "484583d5afe082ae", mac);
  CHECK_HEX (mac, 4, "b93787e6");
}

TEST (mac_nia2_full_count_uplink)
{
  uint8_t mac[4];
  mac_of ("2bd6459f82c5b300952c49104881ff48", 0x38a6f056, 0x18, 0, "7e005b01", mac);
  CHECK_HEX (mac, 4, "5607b17a");
}

TEST (mac_nia2_bearer_one_downlink)
{
  uint8_t mac[4];
  /* As a 5GS AMF protects a downlink message: BEARER 1 (3GPP access), sequence number first. */
  mac_of ("000102030405060708090a0b0c0d0e0f", 5, 1, 1, "057e00440b", mac);
  CHECK_HEX (mac, 4, "7119dca6");
}

TEST (mac_direction_and_bearer_change_the_result)
{
  uint8_t a[4], b[4], c[4];
  mac_of ("000102030405060708090a0b0c0d0e0f", 5, 1, 1, "057e00440b", a);
  mac_of ("000102030405060708090a0b0c0d0e0f", 5, 1, 0, "057e00440b", b);
  mac_of ("000102030405060708090a0b0c0d0e0f", 5, 0, 1, "057e00440b", c);
  CHECK (memcmp (a, b, 4) != 0);
  CHECK (memcmp (a, c, 4) != 0);
}

TEST (mac_leaves_the_buffer_as_it_was)
{
  size_t n;
  uint8_t k[16], mac[4];
  memcpy (k, unhex ("000102030405060708090a0b0c0d0e0f", &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex ("057e00440b");
  uint8_t *data = pk->data;
  ogs_nas_mac_calculate (OGS_NAS_SECURITY_ALGORITHMS_128_NIA2, k, 5, 1, 1, pk, mac);
  CHECK (pk->data == data);
  CHECK_INT (pk->len, 5);
  CHECK_HEX (pk->data, pk->len, "057e00440b");
  ogs_pkbuf_free (pk);
}

TEST (mac_eia0_returns_and_leaves_the_message)
{
  /* EIA0 computes nothing here: its all-zero MAC (TS 33.501, NIA0) is the caller's to
     write, and the AMF and MME do not call this function for algorithm 0. What lands in
     the MAC buffer is not specified, so only the return and the message are checked. */
  size_t n;
  uint8_t k[16], mac[4];
  memcpy (k, unhex ("000102030405060708090a0b0c0d0e0f", &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex ("7e005b01");
  CHECK_RETURNS (ogs_nas_mac_calculate (OGS_NAS_SECURITY_ALGORITHMS_EIA0, k, 0, 1, 0, pk, mac));
  ogs_nas_mac_calculate (OGS_NAS_SECURITY_ALGORITHMS_EIA0, k, 0, 1, 0, pk, mac);
  CHECK_INT (pk->len, 4);
  CHECK_HEX (pk->data, pk->len, "7e005b01");
  ogs_pkbuf_free (pk);
}

TEST (mac_rejects_a_bearer_above_five_bits)
{
  size_t n;
  uint8_t k[16], mac[4];
  memcpy (k, unhex ("000102030405060708090a0b0c0d0e0f", &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex ("7e005b01");
  CHECK_ABORTS (ogs_nas_mac_calculate (OGS_NAS_SECURITY_ALGORITHMS_128_NIA2, k, 0, 0x20, 0, pk, mac));
  ogs_pkbuf_free (pk);
}

/* ---- ogs_nas_encrypt ---- */

TEST (encrypt_nea2_full_count)
{
  CHECK_STR (cipher_of ("d3c5d592327fb11c4035c6680af8c6d1", 0x398a59b4, 0x15, 1,
                        "7e004179000d0100f110000000001032547698"),
             "0fe53f5d7103a91e9288b52bda5f2fa66a9b71");
}

TEST (encrypt_nea2_eps_bearer_zero_uplink)
{
  /* As an EPS UE ciphers an ESM message: BEARER 0, COUNT 0x011170. */
  CHECK_STR (cipher_of ("2bd6459f82c5b300952c49104881ff48", 0x011170, 0, 0, "0201d011"), "cd27d2c3");
}

TEST (encrypt_nea2_twice_restores_the_message)
{
  char const *once = cipher_of ("d3c5d592327fb11c4035c6680af8c6d1", 0x398a59b4, 0x15, 1,
                                "7e004179000d0100f110000000001032547698");
  CHECK_STR (cipher_of ("d3c5d592327fb11c4035c6680af8c6d1", 0x398a59b4, 0x15, 1, once),
             "7e004179000d0100f110000000001032547698");
}

TEST (encrypt_eea0_leaves_the_message)
{
  size_t n;
  uint8_t k[16];
  memcpy (k, unhex ("d3c5d592327fb11c4035c6680af8c6d1", &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex ("7e005b01");
  ogs_nas_encrypt (OGS_NAS_SECURITY_ALGORITHMS_EEA0, k, 1, 1, 0, pk);
  CHECK_HEX (pk->data, pk->len, "7e005b01");
  ogs_pkbuf_free (pk);
}

TEST (encrypt_rejects_an_unknown_algorithm)
{
  size_t n;
  uint8_t k[16];
  memcpy (k, unhex ("d3c5d592327fb11c4035c6680af8c6d1", &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex ("7e005b01");
  CHECK_ABORTS (ogs_nas_encrypt (9, k, 1, 1, 0, pk));
  ogs_pkbuf_free (pk);
}
