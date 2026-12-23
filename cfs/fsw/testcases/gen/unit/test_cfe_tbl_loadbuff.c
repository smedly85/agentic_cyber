/* Buffer ids: serial numbers whose place, modulo 260, says which buffer: 0 to 3 are shared, then
   two for each of the 128 tables. */
#include "cfe/modules/tbl/fsw/src/cfe_tbl_loadbuff.c"
#include "tbl.h"

#define ID(n) CFE_ResourceId_FromInteger(CFE_TBL_LOADBUFFID_BASE + (n))

TEST(CFE_TBL_CheckLoadBuffSlotUsed__is_true_for_used_or_invalid)
{
    CHECK(!CFE_TBL_CheckLoadBuffSlotUsed(ID(@{1|3}@)));
    CFE_TBL_LoadBuffSetUsed(&CFE_TBL_Global.LoadBuffs[@{1|3}@], ID(@{1|3}@), CFE_TBL_REGID_UNDEFINED);
    CHECK(CFE_TBL_CheckLoadBuffSlotUsed(ID(@{1|3}@)));
    CHECK(CFE_TBL_CheckLoadBuffSlotUsed(ID(260 + @{1|3}@)));
    CHECK(!CFE_TBL_CheckLoadBuffSlotUsed(ID(@{2|0}@)));
    CFE_TBL_LoadBuffSetUsed(&CFE_TBL_Global.Registry[@{2|127}@].Buffers[0], ID(4 + 2 * @{2|127}@), CFE_TBL_REGID_UNDEFINED);
    CHECK(CFE_TBL_CheckLoadBuffSlotUsed(ID(4 + 2 * @{2|127}@)));
    CHECK(CFE_TBL_CheckLoadBuffSlotUsed(CFE_RESOURCEID_UNDEFINED));
}

TEST(CFE_TBL_LoadBuffClearData__clears_only_its_own_memory)
{
    char               data[40];
    CFE_TBL_LoadBuff_t b;
    memset(data, 7, sizeof data);
    CFE_TBL_LoadBuffSetAllocatedBlock(&b, data, @{32|24}@);
    b.ContentSize = 20, b.Crc = @{5|6}@;
    CFE_TBL_LoadBuffClearData(&b);
    CHECK_INT(data[0], 0);
    CHECK_INT(data[@{31|23}@], 0);
    CHECK_INT(data[@{32|24}@], 7);
    CHECK_INT(b.ContentSize, 0);
    CHECK_INT(b.Crc, 0);
    CHECK_INT(b.AllocationSize, @{32|24}@);
    CFE_TBL_LoadBuffSetExternalBlock(&b, data + @{32|24}@, 8); /* the application's memory */
    CFE_TBL_LoadBuffClearData(&b);
    CHECK_INT(data[@{32|24}@], 7);
    CHECK_INT(b.ContentSize, 0);
}

TEST(CFE_TBL_LoadBuffIncrementSerial__stays_in_its_group)
{
    CFE_TBL_LoadBuffFindNextState_t s = { .BaseCategory = 0, .RemainingCount = @{3|4}@ };
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_LoadBuffIncrementSerial(ID(@{0|1}@), &s)), CFE_TBL_LOADBUFFID_BASE + @{1|2}@);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_LoadBuffIncrementSerial(ID(3), &s)), CFE_TBL_LOADBUFFID_BASE + 260); /* past the shared ones */
    s.BaseCategory = @{1|11}@; /* the buffers of table 0; of table 10 */
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_LoadBuffIncrementSerial(ID(@{4|24}@), &s)), CFE_TBL_LOADBUFFID_BASE + @{5|25}@);
    @{|CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_LoadBuffIncrementSerial(ID(25), &s)), CFE_TBL_LOADBUFFID_BASE + 284);}@
    CHECK_INT(s.RemainingCount, 0);
    CHECK(!CFE_ResourceId_IsDefined(CFE_TBL_LoadBuffIncrementSerial(ID(4), &s)));
}

TEST(CFE_TBL_LoadBuffSerialDecompose__shared_ones_first_then_two_for_each_table)
{
    uint32 category = 99, at = 99;
    CFE_TBL_LoadBuffSerialDecompose(@{3|260 + 2}@, &category, &at);
    CHECK_INT(category, 0);
    CHECK_INT(at, @{3|2}@);
    CFE_TBL_LoadBuffSerialDecompose(@{4|260 + 5}@, &category, &at);
    CHECK_INT(category, 1);
    CHECK_INT(at, @{0|1}@);
    CFE_TBL_LoadBuffSerialDecompose(@{259|4 + 2 * 50}@, &category, &at);
    CHECK_INT(category, @{128|51}@);
    CHECK_INT(at, @{1|0}@);
    CFE_TBL_LoadBuffSerialDecompose(@{1|9}@, NULL, NULL);
}
TEST(CFE_TBL_LoadBuffSerialCompose__moves_on_to_the_next_round)
{
    uint32 serial = @{0|260}@;
    CFE_TBL_LoadBuffSerialCompose(&serial, 0, @{2|1}@);
    CHECK_INT(serial, @{2|261}@);
    serial = @{5|300}@;
    CFE_TBL_LoadBuffSerialCompose(&serial, 0, @{0|3}@);
    CHECK_INT(serial, @{260|523}@);
    serial = @{1|259}@;
    CFE_TBL_LoadBuffSerialCompose(&serial, @{3|128}@, 1); /* table 2, or 127 */
    CHECK_INT(serial, @{260 + 4 + 4 + 1|260 + 4 + 254 + 1}@);
}
TEST(CFE_TBL_LoadBuffIncrementSerial_Impl__starts_over_at_the_largest_serial)
{
    CHECK_INT(CFE_TBL_LoadBuffIncrementSerial_Impl(@{0|2}@, 0), @{1|3}@);
    CHECK_INT(CFE_TBL_LoadBuffIncrementSerial_Impl(3, 0), 260);
    CHECK_INT(CFE_TBL_LoadBuffIncrementSerial_Impl(@{5|7}@, @{1|2}@), @{264|266}@);
    uint32 last = CFE_RESOURCEID_MAX / 260 * 260 + 3; /* the last round of shared buffers */
    CHECK(CFE_TBL_LoadBuffIncrementSerial_Impl(last, 0) < 4);
}
TEST(CFE_TBL_LocateLoadBufferByID__finds_shared_and_table_buffers)
{
    CFE_TBL_RegRecGetConfig(&CFE_TBL_Global.Registry[@{2|127}@]);
    CFE_TBL_Global.Registry[@{2|127}@].Config.DoubleBuffered = true;
    CHECK(CFE_TBL_LocateLoadBufferByID(CFE_TBL_LOADBUFFID_C(ID(@{3|262}@))) == &CFE_TBL_Global.LoadBuffs[@{3|2}@]);
    CHECK(CFE_TBL_LocateLoadBufferByID(CFE_TBL_LOADBUFFID_C(ID(4 + 2 * @{2|127}@))) == &CFE_TBL_Global.Registry[@{2|127}@].Buffers[0]);
    CHECK(CFE_TBL_LocateLoadBufferByID(CFE_TBL_LOADBUFFID_C(ID(5 + 2 * @{2|127}@))) == &CFE_TBL_Global.Registry[@{2|127}@].Buffers[1]);
    CHECK(CFE_TBL_LocateLoadBufferByID(CFE_TBL_LOADBUFFID_C(ID(5 + 2 * @{7|60}@))) == &CFE_TBL_Global.Registry[@{7|60}@].Buffers[0]); /* it has only one */
    CHECK(CFE_TBL_LocateLoadBufferByID(CFE_TBL_LOADBUFFID_UNDEFINED) == NULL);
}

#define BUFFER(n) CFE_TBL_LOADBUFFID_C(ID(n))
#define REG(n) CFE_TBL_REGID_C(CFE_ResourceId_FromInteger(CFE_TBL_REGID_BASE + (n)))
TEST(CFE_TBL_FindNextSharedBufferId__skips_those_in_use)
{
    CFE_TBL_Global.LastLoadBuffId = ID(@{1|2}@);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_FindNextSharedBufferId()), CFE_TBL_LOADBUFFID_BASE + @{2|3}@);
    CFE_TBL_LoadBuffSetUsed(&CFE_TBL_Global.LoadBuffs[@{2|3}@], ID(@{2|3}@), CFE_TBL_REGID_UNDEFINED);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_FindNextSharedBufferId()), CFE_TBL_LOADBUFFID_BASE + @{3|260}@);
    for (int i = 0; i < 4; i++)
        CFE_TBL_LoadBuffSetUsed(&CFE_TBL_Global.LoadBuffs[i], ID(i), CFE_TBL_REGID_UNDEFINED);
    CHECK(!CFE_ResourceId_IsDefined(CFE_TBL_FindNextSharedBufferId()));
}
TEST(CFE_TBL_GetNextLocalBufferId__alternates_between_the_two)
{
    CFE_TBL_RegistryRec_t *r = &CFE_TBL_Global.Registry[@{0|10}@]; /* its buffers are 4 and 5, or 24 and 25 */
    CFE_ResourceId_t       next;
    uint32                 last = 99, group, at;
    CHECK(!CFE_ResourceId_IsDefined(CFE_TBL_GetNextLocalBufferId(r)));
    r->RegId = REG(@{0|10}@);
    for (int i = 0; i < 5; i++)
    {
        next = CFE_TBL_GetNextLocalBufferId(r);
        CHECK(!CFE_ResourceId_Equal(next, CFE_RESOURCEID_UNWRAP(r->Status.ActiveBufferId)));
        CHECK_INT(CFE_TBL_LoadBuffId_ToIndex(CFE_TBL_LOADBUFFID_C(next), &group, &at), CFE_SUCCESS);
        CHECK(group == @{1|11}@ && at < 2 && at != last);
        r->Status.ActiveBufferId = CFE_TBL_LOADBUFFID_C(next);
        last                     = at;
    }
}
TEST(CFE_TBL_LoadBuffId_ToIndex__tells_group_and_place)
{
    uint32 group = 99, at = 99;
    CHECK_INT(CFE_TBL_LoadBuffId_ToIndex(BUFFER(@{2|263}@), &group, &at), CFE_SUCCESS);
    CHECK(group == 0 && at == @{2|3}@);
    CHECK_INT(CFE_TBL_LoadBuffId_ToIndex(BUFFER(@{25|260 + 4}@), &group, &at), CFE_SUCCESS);
    CHECK(group == @{11|1}@ && at == @{1|0}@);
    CHECK_INT(CFE_TBL_LoadBuffId_ToIndex(CFE_TBL_LOADBUFFID_C(CFE_ResourceId_FromInteger(@{0|CFE_TBL_REGID_BASE}@)), &group, &at), CFE_TBL_ERR_INVALID_HANDLE);
}
TEST(CFE_TBL_LoadBuffIdToTlmIndex__is_negative_unless_shared)
{
    CHECK_INT(CFE_TBL_LoadBuffIdToTlmIndex(BUFFER(@{2|263}@)), @{2|3}@);
    CHECK_INT(CFE_TBL_LoadBuffIdToTlmIndex(BUFFER(@{0|260}@)), 0);
    CHECK_INT(CFE_TBL_LoadBuffIdToTlmIndex(CFE_TBL_LOADBUFFID_UNDEFINED), -1);
    int one = CFE_TBL_LoadBuffIdToTlmIndex(BUFFER(@{4|24}@)), two = CFE_TBL_LoadBuffIdToTlmIndex(BUFFER(@{5|25}@));
    CHECK(one < -1 && two < -1 && one != two);
}
TEST(CFE_TBL_LoadBuffIsPrivate__is_true_for_the_buffers_of_the_table)
{
    CHECK(CFE_TBL_LoadBuffIsPrivate(BUFFER(@{4|25}@), REG(@{0|10}@)));
    CHECK(CFE_TBL_LoadBuffIsPrivate(BUFFER(@{265|284}@), REG(@{0|10}@)));
    CHECK(!CFE_TBL_LoadBuffIsPrivate(BUFFER(@{6|23}@), REG(@{0|10}@)));
    CHECK(!CFE_TBL_LoadBuffIsPrivate(BUFFER(@{0|3}@), REG(@{0|10}@)));
    CHECK(!CFE_TBL_LoadBuffIsPrivate(CFE_TBL_LOADBUFFID_UNDEFINED, REG(0)));
    CHECK(!CFE_TBL_LoadBuffIsPrivate(BUFFER(4), CFE_TBL_REGID_UNDEFINED));
}
TEST(CFE_TBL_LoadBuffGetRegRecFromId__finds_the_table_of_a_buffer)
{
    CFE_TBL_RegistryRec_t *r = &CFE_TBL_Global.Registry[@{0|10}@];
    CFE_TBL_LoadBuffSetUsed(&CFE_TBL_Global.LoadBuffs[2], ID(2), REG(@{0|10}@));
    CHECK(CFE_TBL_LoadBuffGetRegRecFromId(BUFFER(2)) == NULL); /* there is no such table */
    r->RegId = REG(@{0|10}@);
    CHECK(CFE_TBL_LoadBuffGetRegRecFromId(BUFFER(2)) == r);
    CHECK(CFE_TBL_LoadBuffGetRegRecFromId(BUFFER(@{3|262}@)) == NULL);
}
TEST(CFE_TBL_LoadBuffCopyData__copies_what_fits)
{
    char               data[40] = "";
    CFE_TBL_LoadBuff_t b;
    CFE_TBL_LoadBuffSetAllocatedBlock(&b, data, @{32|24}@);
    b.Crc = 5;
    CFE_TBL_LoadBuffCopyData(&b, filled(7), @{32|20}@);
    CHECK_INT(data[@{31|19}@], 7);
    CHECK_INT(data[@{32|20}@], 0);
    CHECK_INT(b.ContentSize, @{32|20}@);
    CHECK_INT(b.Crc, 0);
    CFE_TBL_LoadBuffCopyData(&b, filled(8), @{33|40}@); /* too much */
    CHECK_INT(data[0], 7);
    CHECK_INT(b.ContentSize, @{32|20}@);
    CFE_TBL_LoadBuffSetExternalBlock(&b, data, 32); /* the application's memory */
    CFE_TBL_LoadBuffCopyData(&b, filled(8), 8);
    CHECK_INT(data[0], 7);
}
TEST(CFE_TBL_LoadBuffRecomputeCRC__is_the_crc_16_of_the_content)
{
    char               text[] = "123456789 and more";
    CFE_TBL_LoadBuff_t b      = { .BufferPtr = text, .ContentSize = @{9|0}@, .Crc = 5 };
    CFE_TBL_LoadBuffRecomputeCRC(&b);
    CHECK_INT(b.Crc, @{0xBB3D|0}@); /* the check value of CRC-16/ARC */
}
TEST(CFE_TBL_PrepareNewLoadBuff__starts_from_the_present_content)
{
    static const int options[] = { CFE_TBL_OPT_DEFAULT, CFE_TBL_OPT_DBL_BUFFER };
    tables_up();
    for (int i = 0; i < 2; i++)
    {
        CFE_TBL_Handle_t h = table(i ? "D" : "S", @{40|100}@, options[i]);
        load(h, @{5|6}@);
        CFE_TBL_LoadBuff_t *b = CFE_TBL_PrepareNewLoadBuff(record(h));
        CHECK(b != NULL && b != CFE_TBL_GetActiveBuffer(record(h)));
        CHECK_INT(b >= CFE_TBL_Global.LoadBuffs && b < CFE_TBL_Global.LoadBuffs + 4, i == 0);
        CHECK(value_in(b) == @{5|6}@ && b->ContentSize == @{40|100}@);
        CHECK(!b->IsValid && !b->ActivateReq);
    }
    use_up_buffers();
    CHECK(CFE_TBL_PrepareNewLoadBuff(CFE_TBL_LocateRegRecByName("UNIT.S")) == NULL);
}

TEST(CFE_TBL_TxnSetupActivationRequest__needs_a_valid_image)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT), d = table("D", 8, CFE_TBL_OPT_DUMP_ONLY);
    load(h, 1);
    CHECK(CFE_TBL_TxnSetupActivationRequest(on(d)) == NULL);
    CHECK_PENDING(CFE_TBL_ACTIVATE_DUMP_ONLY_ERR_EID, 0, 0);
    CHECK(CFE_TBL_TxnSetupActivationRequest(on(h)) == NULL);
    CHECK_PENDING(CFE_TBL_ACTIVATE_ERR_EID, 0, 0);
    CFE_TBL_LoadBuff_t *b = loading(h, 2);
    CHECK(CFE_TBL_TxnSetupActivationRequest(on(h)) == NULL);
    CHECK_PENDING(CFE_TBL_UNVALIDATED_ERR_EID, 0, 0);
    CHECK(!b->ActivateReq);
    b->IsValid = true;
    CHECK(CFE_TBL_TxnSetupActivationRequest(on(h)) == b);
    CHECK(b->ActivateReq && txn.NumPendingEvents == 0);
}
static const struct { int id; const char *text; } activation[] = {
    { CFE_TBL_ACTIVATE_DUMP_ONLY_ERR_EID, "Illegal attempt to activate dump-only table" },
    { CFE_TBL_ACTIVATE_ERR_EID, "Cannot activate table, No Inactive image available" },
    { CFE_TBL_UNVALIDATED_ERR_EID, "Cannot activate table, Inactive image not Validated" } };
TEST(CFE_TBL_SendActivationEventHelper__has_a_text_for_each)
{
    CFE_TBL_TxnEventContext_t c = { .Operation = "@{Do|Try}@", .CallerName = "@{ME|YOU}@", .TableName = "@{A.B|C.D}@" };
    char                      expected[122];
    tables_up();
    for (int i = 0; i < 3; i++)
    {
        CHECK(CFE_TBL_SendActivationEventHelper(&(CFE_TBL_TxnEvent_t) { .EventId = activation[i].id }, &c));
        snprintf(expected, sizeof expected, "@{Do,app=ME,tbl=A.B|Try,app=YOU,tbl=C.D}@:%s", activation[i].text);
        CHECK_STR(event(activation[i].id), expected);
    }
    CHECK(!CFE_TBL_SendActivationEventHelper(&(CFE_TBL_TxnEvent_t) { .EventId = @{1|99}@ }, &c));
    CHECK_INT(CFE_EVS_Global.EVS_LogPtr->Next, 3);
}
TEST(CFE_TBL_SendActivationEvents__is_about_activating)
{
    tables_up();
    CFE_TBL_TxnAddEvent(on(table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT)), activation[@{0|1}@].id, 0, 0);
    CFE_TBL_SendActivationEvents(&txn);
    CHECK_HAS(event(activation[@{0|1}@].id), "Activate,app=UNIT,tbl=UNIT.T:@{Illegal|Cannot}@");
    CHECK_INT(txn.NumPendingEvents, 0);
}
