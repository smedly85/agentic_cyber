#include "cfe/modules/tbl/fsw/src/cfe_tbl_valresult.c"
#include "tbl.h"

TEST(CFE_TBL_CheckValidationResultSlotUsed__is_true_for_used_or_invalid)
{
    CFE_ResourceId_t id = CFE_ResourceId_FromInteger(CFE_TBL_VALRESULTID_BASE + @{1|9}@);
    CHECK(!CFE_TBL_CheckValidationResultSlotUsed(id));
    CFE_TBL_ValidationResultSetUsed(&CFE_TBL_Global.ValidationResults[@{1|9}@], id);
    CHECK(CFE_TBL_CheckValidationResultSlotUsed(id));
    CHECK(!CFE_TBL_CheckValidationResultSlotUsed(CFE_ResourceId_FromInteger(CFE_TBL_VALRESULTID_BASE + @{2|8}@)));
    CHECK(CFE_TBL_CheckValidationResultSlotUsed(CFE_RESOURCEID_UNDEFINED));
}

TEST(CFE_TBL_ValidationResultId_ToIndex__wraps_at_the_table_size)
{
    uint32 at = 99;
    CHECK_INT(CFE_TBL_ValidationResultId_ToIndex(CFE_TBL_VALRESULTID_C(CFE_ResourceId_FromInteger(CFE_TBL_VALRESULTID_BASE + @{4|9}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{4|9}@);
    CHECK_INT(CFE_TBL_ValidationResultId_ToIndex(CFE_TBL_VALRESULTID_C(CFE_ResourceId_FromInteger(CFE_TBL_VALRESULTID_BASE + 10 + @{9|4}@)), &at), CFE_SUCCESS);
    CHECK_INT(at, @{9|4}@);
    CHECK_INT(CFE_TBL_ValidationResultId_ToIndex(CFE_TBL_VALRESULTID_C(CFE_RESOURCEID_UNDEFINED), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID);
    CHECK_INT(CFE_TBL_ValidationResultId_ToIndex(CFE_TBL_VALRESULTID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + 1)), &at), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* another kind */
    CHECK_INT(CFE_TBL_ValidationResultId_ToIndex(CFE_TBL_VALRESULTID_C(CFE_ResourceId_FromInteger(CFE_TBL_VALRESULTID_BASE + 1)), NULL), CFE_ES_BAD_ARGUMENT);
}

TEST(CFE_TBL_LocateValidationResultByID__finds_the_slot)
{
    CHECK(CFE_TBL_LocateValidationResultByID(CFE_TBL_VALRESULTID_C(CFE_ResourceId_FromInteger(CFE_TBL_VALRESULTID_BASE + @{4|9}@))) == &CFE_TBL_Global.ValidationResults[@{4|9}@]);
    CHECK(CFE_TBL_LocateValidationResultByID(CFE_TBL_VALRESULTID_C(CFE_ResourceId_FromInteger(CFE_TBL_VALRESULTID_BASE + 10 + 1))) == &CFE_TBL_Global.ValidationResults[1]);
    CHECK(CFE_TBL_LocateValidationResultByID(CFE_TBL_VALRESULTID_C(CFE_RESOURCEID_UNDEFINED)) == NULL);
    CHECK(CFE_TBL_LocateValidationResultByID(CFE_TBL_VALRESULTID_C(CFE_ResourceId_FromInteger(CFE_ES_@{APPID|LIBID}@_BASE + 1))) == NULL);
}

#define RESULT(n) CFE_ResourceId_FromInteger(CFE_TBL_VALRESULTID_BASE + (n))
TEST(CFE_TBL_GetNextValResultBlock__skips_those_in_use)
{
    CFE_TBL_Global.LastValidationResultId = RESULT(@{4|8}@);
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_GetNextValResultBlock()), CFE_TBL_VALRESULTID_BASE + @{5|9}@);
    CFE_TBL_ValidationResultSetUsed(&CFE_TBL_Global.ValidationResults[@{5|9}@], RESULT(@{5|9}@));
    CHECK_INT(CFE_ResourceId_ToInteger(CFE_TBL_GetNextValResultBlock()), CFE_TBL_VALRESULTID_BASE + @{6|10}@);
    for (int i = 0; i < 10; i++)
        CFE_TBL_ValidationResultSetUsed(&CFE_TBL_Global.ValidationResults[i], RESULT(i));
    CHECK(!CFE_ResourceId_IsDefined(CFE_TBL_GetNextValResultBlock()));
}
static int32 fine(void *data) { (void)data; return 0; }
TEST(CFE_TBL_TxnSetupValidationRequest__asks_the_owner)
{
    tables_up();
    validation         = fine;
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    CFE_TBL_ValidationResult_t *v = CFE_TBL_TxnSetupValidationRequest(on(h), CFE_TBL_BufferSelect_ACTIVE);
    CHECK(v != NULL && CFE_TBL_ValidationResultIsMatch(v, record(h)->PendingValId));
    CHECK(v->State == CFE_TBL_VALIDATION_PENDING && v->Result == 0 && v->BufferSelect == CFE_TBL_BufferSelect_ACTIVE);
    CHECK_STR(v->TableName, "UNIT.T");
    CHECK(v->CrcOfTable != 0 && v->CrcOfTable == CFE_TBL_GetActiveBuffer(record(h))->Crc);
    CHECK_INT(CFE_TBL_Global.NumValRequests, 1);
    CHECK_INT(txn.NumPendingEvents, 0);
    CHECK(CFE_TBL_TxnSetupValidationRequest(on(h), @{CFE_TBL_BufferSelect_INACTIVE|7}@) == NULL); /* none; no such thing */
    CHECK_PENDING(CFE_TBL_ILLEGAL_BUFF_PARAM_ERR_EID, 0, @{CFE_TBL_BufferSelect_INACTIVE|7}@);
    for (int i = 1; i < 10; i++)
        CHECK(CFE_TBL_TxnSetupValidationRequest(on(h), CFE_TBL_BufferSelect_ACTIVE) != NULL);
    CHECK(CFE_TBL_TxnSetupValidationRequest(on(h), CFE_TBL_BufferSelect_ACTIVE) == NULL);
    CHECK_PENDING(CFE_TBL_TOO_MANY_VALIDATIONS_ERR_EID, 0, 0);
    CHECK_INT(CFE_TBL_Global.NumValRequests, 10);
}
TEST(CFE_TBL_TxnSetupValidationRequest__assumes_the_best_without_a_function)
{
    tables_up();
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    CFE_TBL_LoadBuff_t         *b = loading(h, 2);
    CFE_TBL_ValidationResult_t *v = CFE_TBL_TxnSetupValidationRequest(on(h), CFE_TBL_BufferSelect_INACTIVE);
    CHECK(v != NULL && v->State == CFE_TBL_VALIDATION_PERFORMED && b->IsValid);
    CHECK_PENDING(CFE_TBL_ASSUMED_VALID_INF_EID, 0, 0);
    CHECK(!CFE_TBL_VALRESULTID_IS_VALID(record(h)->PendingValId));
}
TEST(CFE_TBL_TxnCheckValidationRequest__finds_one_that_is_pending)
{
    tables_up();
    validation         = fine;
    CFE_TBL_Handle_t h = table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT);
    load(h, 1);
    CHECK(CFE_TBL_TxnCheckValidationRequest(on(h)) == NULL && txn.NumPendingEvents == 0);
    CFE_TBL_Global.LastValidationResultId = RESULT(@{3|4}@);
    CFE_TBL_ValidationResult_t *v = CFE_TBL_TxnSetupValidationRequest(on(h), CFE_TBL_BufferSelect_ACTIVE);
    CHECK(CFE_TBL_TxnCheckValidationRequest(on(h)) == v);
    CHECK_PENDING(CFE_TBL_VALIDATION_IN_PROGRESS_ERR_EID, 0, CFE_TBL_VALRESULTID_BASE + @{4|5}@);
    CFE_TBL_ValidationResultSetFree(v);
    CHECK(CFE_TBL_TxnCheckValidationRequest(on(h)) == NULL && txn.NumPendingEvents == 0);
}
static const struct { int id; const char *text; } texts[] = {
    { CFE_TBL_TOO_MANY_VALIDATIONS_ERR_EID, "Too many Table Validations have been requested" },
    { CFE_TBL_ILLEGAL_BUFF_PARAM_ERR_EID, "Request had illegal buffer parameter (0x000000@{1F|2A}@)" },
    { CFE_TBL_ASSUMED_VALID_INF_EID, "No Validation Function has been registered, assumed valid" },
    { CFE_TBL_VALIDATION_IN_PROGRESS_ERR_EID, "Validation already in progress, id=@{1f|2a}@" } };
TEST(CFE_TBL_SendValidationEventHelper__has_a_text_for_each)
{
    CFE_TBL_TxnEventContext_t c = { .Operation = "@{Do|Try}@", .CallerName = "@{ME|YOU}@", .TableName = "@{A.B|C.D}@" };
    char                      expected[122];
    tables_up();
    for (int i = 0; i < 4; i++)
    {
        CHECK(CFE_TBL_SendValidationEventHelper(&(CFE_TBL_TxnEvent_t) { .EventId = texts[i].id, .EventData2 = @{31|42}@ }, &c));
        snprintf(expected, sizeof expected, "@{Do,app=ME,tbl=A.B|Try,app=YOU,tbl=C.D}@:%s", texts[i].text);
        CHECK_STR(event(texts[i].id), expected);
        CHECK_INT(CFE_EVS_Global.EVS_LogPtr->LogEntry[i].Payload.PacketID.EventType, i == 2 ? CFE_EVS_EventType_INFORMATION : CFE_EVS_EventType_ERROR);
    }
    CHECK(!CFE_TBL_SendValidationEventHelper(&(CFE_TBL_TxnEvent_t) { .EventId = @{1|99}@ }, &c));
}
TEST(CFE_TBL_SendValidationEvents__is_about_validating)
{
    tables_up();
    CFE_TBL_TxnAddEvent(on(table("T", @{40|100}@, CFE_TBL_OPT_DEFAULT)), texts[@{0|2}@].id, 0, 0);
    CFE_TBL_SendValidationEvents(&txn);
    CHECK_HAS(event(texts[@{0|2}@].id), "Validate,app=UNIT,tbl=UNIT.T:@{Too many|No Validation}@");
    CHECK_INT(txn.NumPendingEvents, 0);
}
