/* The OSAL object table: allocation of IDs and iteration. */
#include "osal/src/os/shared/src/osapi-idmap.c"
#include "unit.h"

static osal_id_t mutex(const char *name)
{
    osal_id_t id;
    CHECK_INT(OS_MutSemCreate(&id, name, 0), OS_SUCCESS);
    return id;
}

TEST(OS_ObjectIdInit__forgets_every_object)
{
    osal_up();
    mutex("@{A|B}@");
    CHECK_INT(OS_ObjectIdInit(), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), 0);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_CONSOLE), 0);
    mutex("@{A|B}@");
}

TEST(OS_ForEachObjectOfType__visits_only_that_type)
{
    osal_id_t id;
    osal_up();
    for (int i = 0; i < @{2|4}@; i++)
        mutex((char[]) { 'm', '0' + i, 0 });
    CHECK_INT(OS_BinSemCreate(&id, "b", 0, 0), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), @{2|4}@);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_BINSEM), 1);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_QUEUE), 0);
}

static void delete_it(osal_id_t id, void *arg) { *(int32 *)arg |= OS_MutSemDelete(id); }

TEST(OS_ForEachObjectOfType__callback_may_delete_the_object)
{
    int32 status = 0;
    osal_up();
    mutex("@{x|p}@"), mutex("@{y|q}@");
    OS_ForEachObjectOfType(OS_OBJECT_TYPE_OS_MUTEX, OS_OBJECT_CREATOR_ANY, delete_it, &status);
    CHECK_INT(status, OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), 0);
}

static void create_in_task(void)
{
    osal_id_t id;
    OS_MutSemCreate(&id, "of the task", 0);
    while (1)
        OS_TaskDelay(20);
}

TEST(OS_ForEachObjectOfType__filters_by_creator)
{
    osal_id_t task;
    int       mine = 0, all = 0;
    osal_up();
    mutex("@{one|uno}@");
    CHECK_INT(OS_TaskCreate(&task, "T", create_in_task, OSAL_TASK_STACK_ALLOCATE, 16384, OSAL_PRIORITY_C(@{60|70}@), 0), OS_SUCCESS);
    for (int i = 0; i < 200 && all < 2; i++, usleep(10000))
        all = objects(OS_OBJECT_TYPE_OS_MUTEX);
    CHECK_INT(all, 2);
    OS_ForEachObjectOfType(OS_OBJECT_TYPE_OS_MUTEX, task, unit_count_object, &mine);
    CHECK_INT(mine, 1);
}

TEST(OS_ForEachObject__visits_every_type)
{
    osal_id_t id;
    int       before = 0, after = 0;
    osal_up();
    OS_ForEachObject(OS_OBJECT_CREATOR_ANY, unit_count_object, &before);
    mutex("@{m|n}@");
    CHECK_INT(OS_CountSemCreate(&id, "c", 1, 0), OS_SUCCESS);
    CHECK_INT(OS_QueueCreate(&id, "q", 2, 8, 0), OS_SUCCESS);
    @{|CHECK_INT(OS_BinSemCreate(&id, "b", 1, 0), OS_SUCCESS);}@
    OS_ForEachObject(OS_OBJECT_CREATOR_ANY, unit_count_object, &after);
    CHECK_INT(after - before, @{3|4}@);
}

TEST(OS_ObjectIdAllocateNew__gives_an_id_of_the_type)
{
    OS_object_token_t token;
    osal_id_t         id;
    osal_objtype_t    type = @{OS_OBJECT_TYPE_OS_MUTEX|OS_OBJECT_TYPE_OS_COUNTSEM}@;
    osal_up();
    CHECK_INT(OS_ObjectIdAllocateNew(type, "@{fresh|new}@", &token), OS_SUCCESS);
    CHECK_INT(token.obj_type, type);
    CHECK_INT(OS_IdentifyObject(token.obj_id), type);
    CHECK_INT(OS_ObjectIdFinalizeNew(OS_SUCCESS, &token, &id), OS_SUCCESS);
    CHECK_INT(objects(type), 1);
}

TEST(OS_ObjectIdAllocateNew__refuses_a_name_in_use)
{
    OS_object_token_t token;
    osal_up();
    mutex("@{taken|used}@");
    CHECK_INT(OS_ObjectIdAllocateNew(OS_OBJECT_TYPE_OS_MUTEX, "@{taken|used}@", &token), OS_ERR_NAME_TAKEN);
    mutex("@{other|more}@"); /* the refusal released the table */
}

TEST(OS_ObjectIdAllocateNew__runs_out_of_ids)
{
    OS_object_token_t token;
    osal_id_t         id;
    char              name[16];
    osal_up();
    for (int i = 0; i < OS_MAX_COUNT_SEMAPHORES; i++)
    {
        snprintf(name, sizeof name, "@{c|k}@%d", i);
        CHECK_INT(OS_CountSemCreate(&id, name, 0, 0), OS_SUCCESS);
    }
    CHECK_INT(OS_ObjectIdAllocateNew(OS_OBJECT_TYPE_OS_COUNTSEM, "more", &token), OS_ERR_NO_FREE_IDS);
    CHECK_INT(OS_CountSemDelete(id), OS_SUCCESS);
    CHECK_INT(OS_CountSemCreate(&id, "more", 0, 0), OS_SUCCESS);
}

TEST(OS_ObjectIdAllocateNew__needs_a_running_osal)
{
    OS_object_token_t token;
    CHECK_INT(OS_ObjectIdAllocateNew(@{OS_OBJECT_TYPE_OS_MUTEX|OS_OBJECT_TYPE_OS_QUEUE}@, "x", &token), OS_ERROR);
    osal_up();
    OS_SharedGlobalVars.GlobalState = OS_SHUTDOWN_MAGIC_NUMBER;
    CHECK_INT(OS_ObjectIdAllocateNew(@{OS_OBJECT_TYPE_OS_MUTEX|OS_OBJECT_TYPE_OS_QUEUE}@, "x", &token), OS_ERR_INCORRECT_OBJ_STATE);
}

TEST(OS_ObjectIdFinalizeNew__a_failure_frees_the_slot)
{
    OS_object_token_t token;
    osal_id_t         id = OS_ObjectIdFromInteger(1);
    osal_up();
    CHECK_INT(OS_ObjectIdAllocateNew(OS_OBJECT_TYPE_OS_MUTEX, "x", &token), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdFinalizeNew(@{OS_SEM_FAILURE|OS_ERROR}@, &token, &id), @{OS_SEM_FAILURE|OS_ERROR}@);
    CHECK(!OS_ObjectIdDefined(id));
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), 0);
}

TEST(OS_ObjectIdFinalizeNew__the_id_output_is_optional)
{
    OS_object_token_t token;
    osal_up();
    CHECK_INT(OS_ObjectIdAllocateNew(OS_OBJECT_TYPE_OS_@{MUTEX|BINSEM}@, "x", &token), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdFinalizeNew(OS_SUCCESS, &token, NULL), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_@{MUTEX|BINSEM}@), 1);
}

TEST(OS_ObjectIdGlobalFromToken__finds_the_record_of_the_object)
{
    OS_object_token_t token;
    osal_up();
    mutex("@{first|a}@");
    osal_id_t id = mutex("@{second|b}@");
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_GLOBAL, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    OS_common_record_t *record = OS_ObjectIdGlobalFromToken(&token);
    CHECK(OS_ObjectIdEqual(record->active_id, id));
    CHECK_STR(record->name_entry, "@{second|b}@");
    OS_ObjectIdRelease(&token);
}

TEST(OS_ObjectIdAllocateNew__the_name_is_optional)
{
    OS_object_token_t token;
    osal_id_t         a, b;
    osal_objtype_t    type = OS_OBJECT_TYPE_OS_@{MUTEX|BINSEM}@;
    osal_up();
    CHECK_INT(OS_ObjectIdAllocateNew(type, NULL, &token), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdFinalizeNew(OS_SUCCESS, &token, &a), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdAllocateNew(type, NULL, &token), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdFinalizeNew(OS_SUCCESS, &token, &b), OS_SUCCESS);
    CHECK(!OS_ObjectIdEqual(a, b));
    CHECK_INT(objects(type), 2);
}

/* ---- limits and bases ---- */

static const struct { osal_objtype_t type; uint32 max; } types[] = {
    { OS_OBJECT_TYPE_OS_TASK, OS_MAX_TASKS }, { OS_OBJECT_TYPE_OS_QUEUE, OS_MAX_QUEUES },
    { OS_OBJECT_TYPE_OS_COUNTSEM, OS_MAX_COUNT_SEMAPHORES }, { OS_OBJECT_TYPE_OS_BINSEM, OS_MAX_BIN_SEMAPHORES },
    { OS_OBJECT_TYPE_OS_MUTEX, OS_MAX_MUTEXES }, { OS_OBJECT_TYPE_OS_RWLOCK, OS_MAX_RWLOCKS },
    { OS_OBJECT_TYPE_OS_STREAM, OS_MAX_NUM_OPEN_FILES }, { OS_OBJECT_TYPE_OS_DIR, OS_MAX_NUM_OPEN_DIRS },
    { OS_OBJECT_TYPE_OS_TIMEBASE, OS_MAX_TIMEBASES }, { OS_OBJECT_TYPE_OS_TIMECB, OS_MAX_TIMERS },
    { OS_OBJECT_TYPE_OS_MODULE, OS_MAX_MODULES }, { OS_OBJECT_TYPE_OS_FILESYS, OS_MAX_FILE_SYSTEMS },
    { OS_OBJECT_TYPE_OS_CONSOLE, OS_MAX_CONSOLES }, { OS_OBJECT_TYPE_OS_CONDVAR, OS_MAX_CONDVARS },
};
enum { TYPES = sizeof types / sizeof *types };

TEST(OS_GetMaxForObjectType__is_the_configured_limit)
{
    for (int i = 0; i < TYPES; i++)
        CHECK_INT(OS_GetMaxForObjectType(types[i].type), types[i].max);
    CHECK_INT(OS_GetMaxForObjectType(OS_OBJECT_TYPE_UNDEFINED), 0);
    CHECK_INT(OS_GetMaxForObjectType(OS_OBJECT_TYPE_USER + @{0|3}@), 0);
}

TEST(OS_GetBaseForObjectType__gives_each_type_its_own_records)
{
    char used[OS_MAX_TOTAL_RECORDS] = { 0 };
    for (int i = 0; i < TYPES; i++)
        for (uint32 k = 0; k < types[i].max; k++)
        {
            uint32 at = OS_GetBaseForObjectType(types[i].type) + k;
            CHECK(at < OS_MAX_TOTAL_RECORDS && !used[at]);
            used[at] = 1;
        }
    CHECK_INT(OS_GetBaseForObjectType(OS_OBJECT_TYPE_UNDEFINED), 0);
    CHECK_INT(OS_GetBaseForObjectType(OS_OBJECT_TYPE_USER + @{0|2}@), 0);
}

/* ---- transactions ---- */

TEST(OS_ObjectIdTransactionInit__prepares_the_token)
{
    OS_object_token_t token;
    osal_up();
    memset(&token, 0x77, sizeof token);
    CHECK_INT(OS_ObjectIdTransactionInit(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_@{QUEUE|DIR}@, &token), OS_SUCCESS);
    CHECK_INT(token.obj_type, OS_OBJECT_TYPE_OS_@{QUEUE|DIR}@);
    CHECK_INT(token.lock_mode, OS_LOCK_MODE_NONE);
    CHECK_INT(token.obj_idx, OSAL_INDEX_C(-1));
    CHECK(!OS_ObjectIdDefined(token.obj_id));
}

TEST(OS_ObjectIdTransactionInit__checks_the_state_and_the_type)
{
    OS_object_token_t token;
    CHECK_INT(OS_ObjectIdTransactionInit(OS_LOCK_MODE_@{NONE|GLOBAL}@, OS_OBJECT_TYPE_OS_MUTEX, &token), OS_ERROR);
    osal_up();
    CHECK_INT(OS_ObjectIdTransactionInit(OS_LOCK_MODE_GLOBAL, @{OS_OBJECT_TYPE_UNDEFINED|OS_OBJECT_TYPE_USER}@, &token), OS_ERR_INVALID_ID);
    OS_SharedGlobalVars.GlobalState = OS_SHUTDOWN_MAGIC_NUMBER; /* only deleting still works */
    CHECK_INT(OS_ObjectIdTransactionInit(OS_LOCK_MODE_@{GLOBAL|REFCOUNT}@, OS_OBJECT_TYPE_OS_MUTEX, &token), OS_ERR_INCORRECT_OBJ_STATE);
    CHECK_INT(OS_ObjectIdTransactionInit(OS_LOCK_MODE_EXCLUSIVE, OS_OBJECT_TYPE_OS_MUTEX, &token), OS_SUCCESS);
    OS_ObjectIdTransactionCancel(&token);
}

/* Whether another thread can lock the table of TYPE within a moment. */
static osal_objtype_t probed;
static volatile int   entered;
static void *probe(void *arg)
{
    OS_object_token_t token = { .lock_mode = OS_LOCK_MODE_GLOBAL, .obj_type = probed };
    OS_Lock_Global(&token);
    entered = 1;
    OS_Unlock_Global(&token);
    return arg;
}
static bool table_is_free(osal_objtype_t type)
{
    pthread_t t;
    probed = type, entered = 0;
    pthread_create(&t, NULL, probe, NULL);
    for (int i = 0; i < 60 && !entered; i++)
        usleep(1000);
    pthread_detach(t);
    return entered;
}

TEST(OS_ObjectIdTransactionCancel__releases_the_table)
{
    OS_object_token_t token;
    osal_up();
    CHECK_INT(OS_ObjectIdTransactionInit(OS_LOCK_MODE_GLOBAL, OS_OBJECT_TYPE_OS_@{MUTEX|QUEUE}@, &token), OS_SUCCESS);
    CHECK(!table_is_free(OS_OBJECT_TYPE_OS_@{MUTEX|QUEUE}@));
    CHECK(table_is_free(OS_OBJECT_TYPE_OS_@{QUEUE|MUTEX}@));
    OS_ObjectIdTransactionCancel(&token);
    CHECK_INT(token.lock_mode, OS_LOCK_MODE_NONE);
    CHECK(table_is_free(OS_OBJECT_TYPE_OS_@{MUTEX|QUEUE}@));
    OS_ObjectIdTransactionCancel(&token); /* harmless now */
    CHECK(table_is_free(OS_OBJECT_TYPE_OS_@{MUTEX|QUEUE}@));
}

static OS_common_record_t *record_of(osal_objtype_t type, osal_id_t id)
{
    osal_index_t at;
    CHECK_INT(OS_ObjectIdToArrayIndex(type, id, &at), OS_SUCCESS);
    return &OS_common_table[OS_GetBaseForObjectType(type) + at];
}

TEST(OS_ObjectIdTransactionFinish__drops_the_reference_and_sets_the_id)
{
    OS_object_token_t token;
    osal_up();
    osal_id_t           id = mutex("@{a|b}@"), other = OS_ObjectIdFromInteger(@{0x50099|0x50077}@);
    OS_common_record_t *record = record_of(OS_OBJECT_TYPE_OS_MUTEX, id);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_REFCOUNT, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    CHECK_INT(record->refcount, 1);
    OS_ObjectIdTransactionFinish(&token, NULL);
    CHECK_INT(record->refcount, 0);
    CHECK(OS_ObjectIdEqual(record->active_id, id));
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_EXCLUSIVE, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(record->active_id, OS_OBJECT_ID_RESERVED));
    OS_ObjectIdTransactionFinish(&token, NULL); /* without a new ID, the old one comes back */
    CHECK(OS_ObjectIdEqual(record->active_id, id));
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_EXCLUSIVE, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    OS_ObjectIdTransactionFinish(&token, &other);
    CHECK(OS_ObjectIdEqual(record->active_id, other));
    CHECK_INT(token.lock_mode, OS_LOCK_MODE_NONE);
    OS_ObjectIdTransactionFinish(&token, &id); /* finished already */
    CHECK(OS_ObjectIdEqual(record->active_id, other));
}

TEST(OS_ObjectIdRelease__lets_the_object_be_deleted)
{
    OS_object_token_t token;
    osal_up();
    osal_id_t id = mutex("@{held|kept}@");
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_REFCOUNT, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    CHECK_INT(OS_MutSemDelete(id), OS_ERR_OBJECT_IN_USE);
    OS_ObjectIdRelease(&token);
    CHECK_INT(OS_MutSemDelete(id), OS_SUCCESS);
}

TEST(OS_ObjectIdFinalizeDelete__frees_the_slot_only_on_success)
{
    OS_object_token_t token;
    osal_up();
    osal_id_t id = mutex("@{gone|done}@");
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_EXCLUSIVE, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdFinalizeDelete(@{OS_ERROR|OS_SEM_FAILURE}@, &token), @{OS_ERROR|OS_SEM_FAILURE}@);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), 1);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_EXCLUSIVE, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdFinalizeDelete(OS_SUCCESS, &token), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MUTEX), 0);
}

static int       deletions;
static osal_id_t deleted_id;
static int32 count_deletions(OS_Event_t event, osal_id_t id, void *data)
{
    (void)data;
    if (event == OS_EVENT_RESOURCE_DELETED)
        deletions++, deleted_id = id;
    return OS_SUCCESS;
}

TEST(OS_ObjectIdFinalizeDelete__announces_only_a_real_deletion)
{
    OS_object_token_t token;
    osal_up();
    osal_id_t id = mutex("@{e|f}@");
    OS_RegisterEventHandler(count_deletions);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_EXCLUSIVE, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    OS_ObjectIdFinalizeDelete(OS_ERROR, &token);
    CHECK_INT(deletions, 0);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_EXCLUSIVE, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    OS_ObjectIdFinalizeDelete(OS_SUCCESS, &token);
    CHECK_INT(deletions, 1);
    CHECK(OS_ObjectIdEqual(deleted_id, id));
}

/* ---- from an ID or a name to the record ---- */

TEST(OS_ObjectIdToArrayIndex__is_within_the_limit_of_the_type)
{
    osal_index_t at = 99;
    osal_id_t    id;
    OS_ObjectIdCompose_Impl(OS_OBJECT_TYPE_OS_MUTEX, @{OS_MAX_MUTEXES + 3|2 * OS_MAX_MUTEXES + 7}@, &id);
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_OS_MUTEX, id, &at), OS_SUCCESS);
    CHECK_INT(at, @{3|7}@);
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_UNDEFINED, id, &at), OS_SUCCESS); /* any type */
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_OS_@{QUEUE|TASK}@, id, &at), OS_ERR_INVALID_ID);
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_UNDEFINED, OS_ObjectIdFromInteger(@{5|0}@), &at), OS_ERR_INVALID_ID);
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_OS_MUTEX, id, NULL), OS_INVALID_POINTER);
}

TEST(OS_ObjectIdGetById__finds_live_objects_only)
{
    OS_object_token_t token;
    osal_up();
    osal_id_t id = mutex("@{live|real}@"), stale;
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(token.obj_id, id));
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_@{NONE|GLOBAL}@, OS_OBJECT_TYPE_OS_BINSEM, id, &token), OS_ERR_INVALID_ID);
    /* the same slot, but an ID issued later */
    OS_ObjectIdCompose_Impl(OS_OBJECT_TYPE_OS_MUTEX, OS_ObjectIdToSerialNumber_Impl(id) + OS_MAX_MUTEXES, &stale);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_@{GLOBAL|NONE}@, OS_OBJECT_TYPE_OS_MUTEX, stale, &token), OS_ERR_INVALID_ID);
    CHECK(table_is_free(OS_OBJECT_TYPE_OS_MUTEX));
    CHECK_INT(OS_MutSemDelete(id), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_ERR_INVALID_ID);
}

TEST(OS_ObjectIdGetById__the_lock_mode_says_what_stays_locked)
{
    OS_object_token_t token;
    osal_up();
    osal_id_t id = mutex("@{x|y}@");
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_GLOBAL, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    CHECK(!table_is_free(OS_OBJECT_TYPE_OS_MUTEX));
    OS_ObjectIdRelease(&token);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_@{REFCOUNT|EXCLUSIVE}@, OS_OBJECT_TYPE_OS_MUTEX, id, &token), OS_SUCCESS);
    CHECK(table_is_free(OS_OBJECT_TYPE_OS_MUTEX));
    OS_ObjectIdRelease(&token);
}

TEST(OS_ObjectIdGetByName__finds_the_name_within_the_type)
{
    OS_object_token_t token;
    osal_up();
    mutex("@{first|p}@");
    osal_id_t id = mutex("@{second|q}@");
    CHECK_INT(OS_ObjectIdGetByName(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_MUTEX, "@{second|q}@", &token), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(token.obj_id, id));
    CHECK_INT(OS_ObjectIdGetByName(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_MUTEX, "@{sec|Q}@", &token), OS_ERR_NAME_NOT_FOUND);
    CHECK_INT(OS_ObjectIdGetByName(OS_LOCK_MODE_GLOBAL, OS_OBJECT_TYPE_OS_QUEUE, "@{second|q}@", &token), OS_ERR_NAME_NOT_FOUND);
    CHECK(table_is_free(OS_OBJECT_TYPE_OS_QUEUE));
}

static bool match_index(void *ref, const OS_object_token_t *token, const OS_common_record_t *obj)
{
    (void)obj;
    return token->obj_idx >= *(uint32 *)ref;
}

TEST(OS_ObjectIdGetBySearch__gives_the_first_object_that_matches)
{
    OS_object_token_t token;
    uint32            from = 0;
    osal_up();
    osal_id_t a = mutex("a"), b = mutex("b"), c = mutex("c");
    CHECK_INT(OS_ObjectIdGetBySearch(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_MUTEX, match_index, &from, &token), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(token.obj_id, a));
    from = token.obj_idx + @{1|2}@;
    CHECK_INT(OS_ObjectIdGetBySearch(OS_LOCK_MODE_@{REFCOUNT|GLOBAL}@, OS_OBJECT_TYPE_OS_MUTEX, match_index, &from, &token), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(token.obj_id, @{b|c}@));
    CHECK_INT(record_of(OS_OBJECT_TYPE_OS_MUTEX, @{b|c}@)->refcount, 1);
    OS_ObjectIdRelease(&token);
    from = OS_MAX_MUTEXES - @{1|2}@;
    CHECK_INT(OS_ObjectIdGetBySearch(OS_LOCK_MODE_GLOBAL, OS_OBJECT_TYPE_OS_MUTEX, match_index, &from, &token), OS_ERR_NAME_NOT_FOUND);
    CHECK(table_is_free(OS_OBJECT_TYPE_OS_MUTEX));
    (void)b, (void)c;
}

TEST(OS_ObjectIdFindNextMatch__goes_on_after_the_last_match)
{
    OS_object_token_t token;
    uint32            from = 0;
    osal_up();
    osal_id_t a = mutex("a"), b = mutex("b");
    CHECK_INT(OS_MutSemDelete(@{a|b}@), OS_SUCCESS);
    osal_id_t c = mutex("c");
    CHECK_INT(OS_ObjectIdTransactionInit(OS_LOCK_MODE_GLOBAL, OS_OBJECT_TYPE_OS_MUTEX, &token), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdFindNextMatch(match_index, &from, &token), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(token.obj_id, @{b|a}@));
    CHECK_INT(OS_ObjectIdFindNextMatch(match_index, &from, &token), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(token.obj_id, c));
    CHECK_INT(OS_ObjectIdFindNextMatch(match_index, &from, &token), OS_ERR_NAME_NOT_FOUND);
    CHECK(!OS_ObjectIdDefined(token.obj_id));
    OS_ObjectIdTransactionCancel(&token);
}

TEST(OS_ObjectNameMatch__compares_the_whole_name)
{
    OS_common_record_t record = { .name_entry = "@{alpha|gyro}@" };
    CHECK(OS_ObjectNameMatch("@{alpha|gyro}@", NULL, &record));
    CHECK(!OS_ObjectNameMatch("@{alph|gyr}@", NULL, &record));
    CHECK(!OS_ObjectNameMatch("@{alphas|gyros}@", NULL, &record));
    record.name_entry = NULL;
    CHECK(!OS_ObjectNameMatch("@{alpha|gyro}@", NULL, &record));
}

TEST(OS_ObjectFilterActive__is_true_for_used_records)
{
    OS_common_record_t record = { .active_id = OS_ObjectIdFromInteger(@{0x50001|0x10007}@) };
    CHECK(OS_ObjectFilterActive(NULL, NULL, &record));
    record.active_id = OS_OBJECT_ID_RESERVED;
    CHECK(OS_ObjectFilterActive(NULL, NULL, &record));
    record.active_id = OS_OBJECT_ID_UNDEFINED;
    CHECK(!OS_ObjectFilterActive(NULL, NULL, &record));
}

TEST(OS_ForEachFilterCreator__matches_the_creator_or_anybody)
{
    osal_id_t           me = OS_ObjectIdFromInteger(@{0x10002|0x10005}@), you = OS_ObjectIdFromInteger(@{0x10003|0x10006}@);
    OS_common_record_t  record = { .active_id = OS_ObjectIdFromInteger(0x50001), .creator = me };
    OS_creator_filter_t filter = { .creator_id = me };
    CHECK(OS_ForEachFilterCreator(&filter, NULL, &record));
    filter.creator_id = you;
    CHECK(!OS_ForEachFilterCreator(&filter, NULL, &record));
    filter.creator_id = OS_OBJECT_CREATOR_ANY;
    CHECK(OS_ForEachFilterCreator(&filter, NULL, &record));
    record.active_id = OS_OBJECT_ID_@{RESERVED|UNDEFINED}@; /* being created or deleted, or free */
    CHECK(!OS_ForEachFilterCreator(&filter, NULL, &record));
}

static osal_id_t called_with;
static void     *called_arg;
static void note_call(osal_id_t id, void *arg) { called_with = id, called_arg = arg; }

TEST(OS_ForEachDoCallback__passes_the_id_and_the_users_argument)
{
    int                 mine;
    OS_creator_filter_t filter = { .user_callback = note_call, .user_arg = &mine };
    CHECK_INT(OS_ForEachDoCallback(OS_ObjectIdFromInteger(@{0x20001|0x30004}@), &filter), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdToInteger(called_with), @{0x20001|0x30004}@);
    CHECK(called_arg == &mine);
}

/* ---- converting a token ---- */

/* A token for the object ID in MODE, before it is converted; the table is locked if MODE locks. */
static OS_object_token_t token_for(OS_lock_mode_t mode, osal_id_t id)
{
    OS_object_token_t token;
    CHECK_INT(OS_ObjectIdTransactionInit(mode, OS_OBJECT_TYPE_OS_MUTEX, &token), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_OS_MUTEX, id, &token.obj_idx), OS_SUCCESS);
    token.obj_id = id;
    return token;
}

TEST(OS_ObjectIdConvertToken__counts_and_reserves_as_the_mode_says)
{
    osal_up();
    osal_id_t           id     = mutex("@{t|u}@");
    OS_common_record_t *record = record_of(OS_OBJECT_TYPE_OS_MUTEX, id);
    OS_object_token_t   none = token_for(OS_LOCK_MODE_NONE, id);
    CHECK_INT(OS_ObjectIdConvertToken(&none), OS_SUCCESS);
    CHECK_INT(record->refcount, 0);
    for (int i = 1; i <= @{2|3}@; i++)
    {
        OS_object_token_t shared = token_for(OS_LOCK_MODE_REFCOUNT, id);
        CHECK_INT(OS_ObjectIdConvertToken(&shared), OS_SUCCESS);
        CHECK_INT(record->refcount, i);
        CHECK(OS_ObjectIdEqual(record->active_id, id));
    }
    record->refcount = 0;
    OS_object_token_t alone = token_for(OS_LOCK_MODE_EXCLUSIVE, id);
    CHECK_INT(OS_ObjectIdConvertToken(&alone), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(record->active_id, OS_OBJECT_ID_RESERVED));
    none = token_for(OS_LOCK_MODE_NONE, id);
    CHECK_INT(OS_ObjectIdConvertToken(&none), OS_ERR_INVALID_ID); /* reserved for somebody else */
    OS_object_token_t reserved = token_for(OS_LOCK_MODE_RESERVED, id);
    CHECK_INT(OS_ObjectIdConvertToken(&reserved), OS_SUCCESS);
    CHECK(!table_is_free(OS_OBJECT_TYPE_OS_MUTEX));
}

TEST(OS_ObjectIdConvertToken__gives_up_on_an_object_that_stays_in_use)
{
    osal_up();
    osal_id_t           id     = mutex("@{busy|used}@");
    OS_common_record_t *record = record_of(OS_OBJECT_TYPE_OS_MUTEX, id);
    record->refcount = @{1|2}@;
    OS_object_token_t token = token_for(OS_LOCK_MODE_EXCLUSIVE, id);
    CHECK_INT(OS_ObjectIdConvertToken(&token), OS_ERR_OBJECT_IN_USE);
    CHECK(OS_ObjectIdEqual(record->active_id, id)); /* usable again */
    CHECK_INT(record->refcount, @{1|2}@);
}

static OS_object_token_t held;
static void *release_later(void *arg)
{
    usleep(@{60000|90000}@);
    OS_ObjectIdRelease(&held);
    return arg;
}

TEST(OS_ObjectIdConvertToken__waits_for_an_object_to_be_released)
{
    pthread_t t;
    osal_up();
    osal_id_t id = mutex("@{soon|then}@");
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_REFCOUNT, OS_OBJECT_TYPE_OS_MUTEX, id, &held), OS_SUCCESS);
    pthread_create(&t, NULL, release_later, NULL);
    OS_object_token_t token = token_for(OS_LOCK_MODE_EXCLUSIVE, id);
    CHECK_INT(OS_ObjectIdConvertToken(&token), OS_SUCCESS);
    pthread_join(t, NULL);
}

TEST(OS_ObjectIdConvertToken__refuses_an_undefined_or_wrong_id)
{
    osal_up();
    osal_id_t         id = mutex("@{r|s}@"), wrong;
    OS_object_token_t token = token_for(OS_LOCK_MODE_NONE, id);
    token.obj_id = OS_OBJECT_ID_@{UNDEFINED|RESERVED}@;
    CHECK_INT(OS_ObjectIdConvertToken(&token), OS_ERR_INCORRECT_OBJ_STATE);
    OS_ObjectIdCompose_Impl(OS_OBJECT_TYPE_OS_MUTEX, OS_ObjectIdToSerialNumber_Impl(id) + @{1|2}@ * OS_MAX_MUTEXES, &wrong);
    token = token_for(OS_LOCK_MODE_GLOBAL, wrong);
    CHECK_INT(OS_ObjectIdConvertToken(&token), OS_ERR_INVALID_ID);
}

/* ---- new IDs ---- */

TEST(OS_ObjectIdFindNextFree__moves_on_and_skips_used_slots)
{
    OS_object_token_t token;
    osal_index_t      before, after;
    osal_up();
    osal_id_t a = mutex("a"), b = mutex("b");
    CHECK_INT(OS_MutSemDelete(@{a|b}@), OS_SUCCESS); /* a freed slot is not reused at once */
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_OS_MUTEX, b, &before), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdTransactionInit(OS_LOCK_MODE_GLOBAL, OS_OBJECT_TYPE_OS_MUTEX, &token), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdFindNextFree(&token), OS_SUCCESS);
    CHECK_INT(token.obj_idx, before + 1);
    CHECK_INT(OS_IdentifyObject(token.obj_id), OS_OBJECT_TYPE_OS_MUTEX);
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_OS_MUTEX, token.obj_id, &after), OS_SUCCESS);
    CHECK_INT(after, token.obj_idx);
    OS_common_record_t *record = OS_ObjectIdGlobalFromToken(&token);
    CHECK(OS_ObjectIdEqual(record->active_id, token.obj_id));
    CHECK(record->name_entry == NULL);
    CHECK_INT(record->refcount, 0);
    OS_ObjectIdTransactionCancel(&token);
    (void)a;
}

TEST(OS_ObjectIdFindNextFree__says_when_there_is_none)
{
    OS_object_token_t token = { .obj_type = @{OS_OBJECT_TYPE_UNDEFINED|OS_OBJECT_TYPE_USER}@ };
    osal_up();
    CHECK_INT(OS_ObjectIdFindNextFree(&token), OS_ERR_NOT_IMPLEMENTED);
    token.obj_type = OS_OBJECT_TYPE_OS_@{DIR|TIMEBASE}@;
    for (int i = 0; i < OS_MAX_@{NUM_OPEN_DIRS|TIMEBASES}@; i++)
        CHECK_INT(OS_ObjectIdFindNextFree(&token), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdFindNextFree(&token), OS_ERR_NO_FREE_IDS);
    CHECK(!OS_ObjectIdDefined(token.obj_id));
}

TEST(OS_ObjectIdFindNextFree__wraps_the_serial_number)
{
    OS_object_token_t token = { .obj_type = OS_OBJECT_TYPE_OS_@{MUTEX|QUEUE}@ };
    osal_up();
    OS_ObjectIdCompose_Impl(token.obj_type, OS_OBJECT_INDEX_MASK - 1, &OS_objtype_state[token.obj_type].last_id_issued);
    for (int i = 0; i < 3; i++)
    {
        CHECK_INT(OS_ObjectIdFindNextFree(&token), OS_SUCCESS);
        CHECK_INT(OS_IdentifyObject(token.obj_id), token.obj_type);
        CHECK_INT(OS_ObjectIdToSerialNumber_Impl(token.obj_id) % OS_GetMaxForObjectType(token.obj_type), token.obj_idx);
    }
    CHECK(OS_ObjectIdToSerialNumber_Impl(token.obj_id) < 2 * OS_GetMaxForObjectType(token.obj_type));
}

/* ---- iterating ---- */

TEST(OS_ObjectIdIteratorInit__starts_before_the_first_record)
{
    OS_object_iter_t iter;
    int              arg;
    osal_up();
    CHECK_INT(OS_ObjectIdIteratorInit(OS_ObjectNameMatch, &arg, OS_OBJECT_TYPE_OS_@{MUTEX|MODULE}@, &iter), OS_SUCCESS);
    CHECK_INT(iter.limit, OS_MAX_@{MUTEXES|MODULES}@);
    CHECK(iter.match == OS_ObjectNameMatch && iter.arg == &arg);
    CHECK_INT(iter.token.obj_idx, OSAL_INDEX_C(-1));
    CHECK(!table_is_free(OS_OBJECT_TYPE_OS_@{MUTEX|MODULE}@));
    OS_ObjectIdIteratorDestroy(&iter);
    CHECK_INT(OS_ObjectIdIteratorInit(NULL, NULL, @{OS_OBJECT_TYPE_UNDEFINED|OS_OBJECT_TYPE_USER}@, &iter), OS_ERR_INVALID_ID);
}

TEST(OS_ObjectIdIteratorGetNext__visits_matches_or_every_record)
{
    OS_object_iter_t iter;
    int              n = 0;
    osal_up();
    osal_id_t a = mutex("a"), b = mutex("b");
    CHECK_INT(OS_ObjectIdIteratorInit(OS_ObjectFilterActive, NULL, OS_OBJECT_TYPE_OS_MUTEX, &iter), OS_SUCCESS);
    CHECK(OS_ObjectIdIteratorGetNext(&iter) && OS_ObjectIdEqual(iter.token.obj_id, a));
    CHECK(OS_ObjectIdIteratorGetNext(&iter) && OS_ObjectIdEqual(iter.token.obj_id, b));
    CHECK(!OS_ObjectIdIteratorGetNext(&iter) && !OS_ObjectIdDefined(iter.token.obj_id));
    OS_ObjectIdIteratorDestroy(&iter);
    CHECK_INT(OS_ObjectIdIteratorInit(NULL, NULL, OS_OBJECT_TYPE_OS_@{DIR|TIMECB}@, &iter), OS_SUCCESS);
    while (OS_ObjectIdIteratorGetNext(&iter))
        n++;
    CHECK_INT(n, OS_MAX_@{NUM_OPEN_DIRS|TIMERS}@);
    OS_ObjectIdIteratorDestroy(&iter);
}

TEST(OS_ObjectIdIteratorDestroy__releases_the_table)
{
    OS_object_iter_t iter;
    osal_up();
    CHECK_INT(OS_ObjectIdIteratorInit(NULL, NULL, OS_OBJECT_TYPE_OS_@{QUEUE|BINSEM}@, &iter), OS_SUCCESS);
    CHECK(!table_is_free(OS_OBJECT_TYPE_OS_@{QUEUE|BINSEM}@));
    OS_ObjectIdIteratorDestroy(&iter);
    CHECK(table_is_free(OS_OBJECT_TYPE_OS_@{QUEUE|BINSEM}@));
}

static int32 while_unlocked(osal_id_t id, void *arg)
{
    called_with = id, called_arg = arg;
    return table_is_free(OS_OBJECT_TYPE_OS_MUTEX) ? @{17|OS_ERROR}@ : -100;
}

TEST(OS_ObjectIdIteratorProcessEntry__calls_back_with_the_table_unlocked)
{
    OS_object_iter_t iter;
    int              arg;
    osal_up();
    osal_id_t id = mutex("@{k|l}@");
    CHECK_INT(OS_ObjectIdIteratorInit(OS_ObjectFilterActive, &arg, OS_OBJECT_TYPE_OS_MUTEX, &iter), OS_SUCCESS);
    CHECK(OS_ObjectIdIteratorGetNext(&iter));
    CHECK_INT(OS_ObjectIdIteratorProcessEntry(&iter, while_unlocked), @{17|OS_ERROR}@);
    CHECK(OS_ObjectIdEqual(called_with, id) && called_arg == &arg);
    CHECK(!table_is_free(OS_OBJECT_TYPE_OS_MUTEX));
    OS_ObjectIdIteratorDestroy(&iter);
}

/* ---- the table lock ---- */

TEST(OS_Lock_Global__excludes_others_until_unlocked)
{
    OS_object_token_t token = { .lock_mode = OS_LOCK_MODE_GLOBAL, .obj_type = OS_OBJECT_TYPE_OS_@{COUNTSEM|FILESYS}@ };
    osal_up();
    OS_Lock_Global(&token);
    CHECK(token.lock_key.key_value != 0);
    CHECK(!table_is_free(token.obj_type));
    OS_Unlock_Global(&token);
    CHECK_INT(token.lock_key.key_value, 0);
    CHECK(table_is_free(token.obj_type));
}

TEST(OS_Lock_Global__does_nothing_without_a_lock_mode_or_a_type)
{
    OS_object_token_t token = { .lock_mode = OS_LOCK_MODE_NONE, .obj_type = OS_OBJECT_TYPE_OS_MUTEX };
    osal_up();
    OS_Lock_Global(&token);
    CHECK(table_is_free(OS_OBJECT_TYPE_OS_MUTEX));
    token.lock_mode = OS_LOCK_MODE_GLOBAL, token.obj_type = OS_OBJECT_TYPE_USER + @{0|4}@;
    OS_Lock_Global(&token); /* reported, not fatal */
    OS_Unlock_Global(&token);
}

TEST(OS_Unlock_Global__needs_a_lock_mode)
{
    OS_object_token_t token = { .lock_mode = OS_LOCK_MODE_GLOBAL, .obj_type = OS_OBJECT_TYPE_OS_@{MUTEX|TASK}@ }, none = token;
    osal_up();
    none.lock_mode = OS_LOCK_MODE_NONE;
    OS_Lock_Global(&token);
    OS_Unlock_Global(&none);
    CHECK(!table_is_free(token.obj_type));
    OS_Unlock_Global(&token);
    CHECK(table_is_free(token.obj_type));
}

TEST(OS_WaitForStateChange__lets_others_in_and_locks_again)
{
    OS_object_token_t token = { .lock_mode = OS_LOCK_MODE_GLOBAL, .obj_type = OS_OBJECT_TYPE_OS_@{MUTEX|STREAM}@ };
    pthread_t         t;
    osal_up();
    OS_Lock_Global(&token);
    probed = token.obj_type;
    pthread_create(&t, NULL, probe, NULL);
    usleep(20000);
    CHECK_INT(entered, 0);
    OS_WaitForStateChange(&token, @{3|4}@);
    CHECK_INT(entered, 1);
    CHECK_INT(OS_objtype_state[token.obj_type].owner_key.key_value, token.lock_key.key_value);
    CHECK(!table_is_free(token.obj_type));
    OS_Unlock_Global(&token);
}

TEST(OS_GetResourceName__copies_the_name)
{
    char name[OS_MAX_API_NAME] = "?";
    osal_up();
    osal_id_t id = mutex("@{sensor|wheels}@");
    CHECK_INT(OS_GetResourceName(id, name, sizeof name), OS_SUCCESS);
    CHECK_STR(name, "@{sensor|wheels}@");
    CHECK_INT(OS_GetResourceName(id, name, 7), OS_SUCCESS); /* just fits */
    CHECK_INT(OS_GetResourceName(id, name, @{6|4}@), OS_ERR_NAME_TOO_LONG);
    CHECK_STR(name, "@{senso|whe}@");
    CHECK_INT(OS_GetResourceName(OS_ObjectIdFromInteger(@{0x50033|1}@), name, sizeof name), OS_ERR_INVALID_ID);
    CHECK_STR(name, "");
    CHECK_INT(OS_GetResourceName(id, NULL, 5), OS_INVALID_POINTER);
    CHECK_INT(OS_GetResourceName(id, name, 0), OS_ERR_INVALID_SIZE);
}

TEST(OS_GetResourceName__an_object_without_a_name_has_an_empty_one)
{
    OS_object_token_t token;
    osal_id_t         id;
    char              name[OS_MAX_API_NAME] = "?";
    osal_up();
    CHECK_INT(OS_ObjectIdAllocateNew(OS_OBJECT_TYPE_OS_@{MUTEX|QUEUE}@, NULL, &token), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdFinalizeNew(OS_SUCCESS, &token, &id), OS_SUCCESS);
    CHECK_INT(OS_GetResourceName(id, name, sizeof name), OS_SUCCESS);
    CHECK_STR(name, "");
}

TEST(OS_IdentifyObject__gives_the_type)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_@{QueueCreate(&id, "q", 2, 4, 0)|MutSemCreate(&id, "m", 0)}@, OS_SUCCESS);
    CHECK_INT(OS_IdentifyObject(id), OS_OBJECT_TYPE_OS_@{QUEUE|MUTEX}@);
    CHECK_INT(OS_@{BinSemCreate(&id, "b", 0, 0)|CountSemCreate(&id, "c", 0, 0)}@, OS_SUCCESS);
    CHECK_INT(OS_IdentifyObject(id), OS_OBJECT_TYPE_OS_@{BINSEM|COUNTSEM}@);
    CHECK_INT(OS_IdentifyObject(OS_OBJECT_ID_UNDEFINED), OS_OBJECT_TYPE_UNDEFINED);
}

TEST(OS_ObjectIdTransferToken__moves_the_lock_to_the_other_token)
{
    osal_id_t         id;
    OS_object_token_t from, to;
    osal_up();
    CHECK_INT(OS_MutSemCreate(&id, "@{m|x}@", 0), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_REFCOUNT, OS_OBJECT_TYPE_OS_MUTEX, id, &from), OS_SUCCESS);
    OS_ObjectIdTransferToken(&from, &to);
    CHECK(OS_ObjectIdEqual(to.obj_id, id));
    CHECK_INT(to.lock_mode, OS_LOCK_MODE_REFCOUNT);
    CHECK_INT(to.obj_type, OS_OBJECT_TYPE_OS_MUTEX);
    CHECK_INT(from.lock_mode, OS_LOCK_MODE_NONE);
    OS_ObjectIdRelease(&from); /* no longer holds anything */
    CHECK_INT(OS_ObjectIdGlobalFromToken(&to)->refcount, 1);
    OS_ObjectIdRelease(&to);
    CHECK_INT(OS_ObjectIdGlobalFromToken(&to)->refcount, 0);
}

TEST(OS_ObjectIdFindByName__gives_the_id_and_leaves_the_table_free)
{
    osal_id_t id, found = OS_ObjectIdFromInteger(9);
    char      name[OS_MAX_API_NAME + 1] = "";
    osal_up();
    mutex("@{before|a}@");
    id = mutex("@{wanted|b}@");
    CHECK_INT(OS_ObjectIdFindByName(OS_OBJECT_TYPE_OS_MUTEX, "@{wanted|b}@", &found), OS_SUCCESS);
    CHECK(OS_ObjectIdEqual(found, id));
    CHECK(table_is_free(OS_OBJECT_TYPE_OS_MUTEX));
    CHECK_INT(OS_MutSemDelete(id), OS_SUCCESS); /* and no reference to the object is kept */
    CHECK_INT(OS_ObjectIdFindByName(OS_OBJECT_TYPE_OS_MUTEX, "@{wanted|b}@", &found), OS_ERR_NAME_NOT_FOUND);
    CHECK_INT(OS_ObjectIdFindByName(OS_OBJECT_TYPE_OS_BINSEM, "@{before|a}@", &found), OS_ERR_NAME_NOT_FOUND); /* another type */
    CHECK_INT(OS_ObjectIdFindByName(OS_OBJECT_TYPE_OS_MUTEX, NULL, &found), OS_ERR_NAME_NOT_FOUND);
    memset(name, 'n', OS_MAX_API_NAME);
    CHECK_INT(OS_ObjectIdFindByName(OS_OBJECT_TYPE_OS_MUTEX, name, &found), OS_ERR_NAME_TOO_LONG);
    CHECK_INT(OS_ObjectIdFindByName(OS_OBJECT_TYPE_OS_MUTEX, name + 1, &found), OS_ERR_NAME_NOT_FOUND);
}
