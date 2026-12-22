/* Held-out dual of visible/unit/test_eps-decoder_messages.c (same tests, the corpus's held-out values).
   eps/decoder.c: ogs_nas_emm_decode and ogs_nas_esm_decode on the EPS messages of the nas
   case corpus (TS 24.301 clause 8), the DETACH REQUEST direction, the SERVICE REQUEST header
   (security header type 12) and malformed input. Messages are worked out from the spec.  */
#include "eps/decoder.c"
#include "unit.h"

SIGNATURE (ogs_nas_emm_decode, int, ogs_nas_eps_message_t *, ogs_pkbuf_t *);
SIGNATURE (ogs_nas_esm_decode, int, ogs_nas_eps_message_t *, ogs_pkbuf_t *);

static int
mm (ogs_nas_eps_message_t *m, char const *hex)
{
  return ogs_nas_emm_decode (m, pkbuf_hex (hex));
}

static int
sm (ogs_nas_eps_message_t *m, char const *hex)
{
  return ogs_nas_esm_decode (m, pkbuf_hex (hex));
}

TEST (attach_request)
{
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "0741020bf602f8390002024a5b6c7d04f0f0c0c000040202d031") >= 0);
  CHECK_INT (m.emm.h.protocol_discriminator, OGS_NAS_PROTOCOL_DISCRIMINATOR_EMM);
  CHECK_INT (m.emm.h.message_type, OGS_NAS_EPS_ATTACH_REQUEST);
  ogs_nas_eps_attach_request_t *a = &m.emm.attach_request;
  CHECK_INT (a->eps_attach_type.value, 2);
  CHECK_INT (a->eps_mobile_identity.guti.m_tmsi, 0x4a5b6c7d);
  CHECK_INT (a->ue_network_capability.length, 4);
  CHECK_HEX (a->esm_message_container.buffer, a->esm_message_container.length, "0202d031");
  CHECK_INT (a->presencemask, 0);
}

TEST (attach_request_optional_ies)
{
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "07410208298039000000001004f0f0c0c000040202d0315c090590") >= 0);
  ogs_nas_eps_attach_request_t *a = &m.emm.attach_request;
  CHECK (a->presencemask & OGS_NAS_EPS_ATTACH_REQUEST_DRX_PARAMETER_PRESENT);
  CHECK (a->presencemask & OGS_NAS_EPS_ATTACH_REQUEST_TMSI_STATUS_PRESENT);
  CHECK_INT (a->drx_parameter.non_DRX_timer, 5);
  CHECK_INT (a->tmsi_status.tmsi_flag, 0);
}

TEST (reject_identity_and_status)
{
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "07440e160141") >= 0);
  CHECK_INT (m.emm.attach_reject.emm_cause, 0x0e);
  CHECK_INT (m.emm.attach_reject.presencemask, OGS_NAS_EPS_ATTACH_REJECT_T3402_VALUE_PRESENT);
  CHECK (mm (&m, "075502") >= 0);
  CHECK_INT (m.emm.identity_request.identity_type.type, OGS_NAS_IDENTITY_TYPE_2_IMEI);
  CHECK (mm (&m, "0756082980390000000010") >= 0);
  CHECK_INT (m.emm.identity_response.mobile_identity.length, 8);
  CHECK (mm (&m, "076061") >= 0);
  CHECK_INT (m.emm.emm_status.emm_cause, 0x61);
}

TEST (detach_request_decodes_as_from_ue)
{
  /* Message type 69 is DETACH REQUEST in both directions; lib/nas decodes it as the UE's. */
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "07450a0bf602f8390002024a5b6c7d") >= 0);
  CHECK_INT (m.emm.detach_request_from_ue.detach_type.switch_off, 1);
  CHECK_INT (m.emm.detach_request_from_ue.eps_mobile_identity.guti.mme_gid, 0x0002);
}

TEST (pdn_connectivity_request_and_reject)
{
  ogs_nas_eps_message_t m;
  CHECK (sm (&m, "5207d031d1280403696d73") >= 0);
  CHECK_INT (m.esm.h.eps_bearer_identity, 5);
  CHECK_INT (m.esm.h.procedure_transaction_identity, 7);
  CHECK_INT (m.esm.h.message_type, OGS_NAS_EPS_PDN_CONNECTIVITY_REQUEST);
  ogs_nas_eps_pdn_connectivity_request_t *p = &m.esm.pdn_connectivity_request;
  CHECK_INT (p->request_type.value, 1);
  CHECK (p->presencemask & OGS_NAS_EPS_PDN_CONNECTIVITY_REQUEST_ACCESS_POINT_NAME_PRESENT);
  CHECK_STR (p->access_point_name.apn, "ims");
  CHECK (sm (&m, "5207d11a") >= 0);
  CHECK_INT (m.esm.pdn_connectivity_reject.esm_cause, 0x1a);
}

TEST (service_request_header)
{
  /* Security header type 12: KSI 0 and sequence number 10, short MAC 5678. */
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "c70a5678") >= 0);
  CHECK_INT (m.emm.service_request.ksi_and_sequence_number.sequence_number, 10);
  CHECK_INT (m.emm.service_request.message_authentication_code, 0x5678);
}

TEST (truncated_input_is_an_error)
{
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "0741020bf602f839") < 0);
  CHECK (mm (&m, "27") < 0);
  CHECK (sm (&m, "5207") < 0);
}

TEST_XFAIL (truncated_service_request_is_an_error,
            "ogs_nas_emm_decode checks the SERVICE REQUEST decoder's result with ogs_assert, so a "
            "truncated message with security header type 12 aborts the process")
{
  ogs_nas_eps_message_t m;
  CHECK_RETURNS (mm (&m, "d70a"));
}

TEST_REF_PIN (truncated_service_request_as_reference, "truncated_service_request_is_an_error")
{
  ogs_nas_eps_message_t m;
  CHECK_ABORTS (mm (&m, "d70a"));
}
