#include "apps/sch_lab/fsw/src/sch_lab_app.c"
#include "core.h"
#include "os-shared-idmap.h"
#include "os-shared-time.h"

static SCH_LAB_ScheduleTable_t table = {
    .TickRate = @{4|50}@,
    .Config   = {
        [0]        = { .PacketRate = 2, .FcnCode = @{3|9}@, .PayloadLength = 4, .MessageBuffer = { @{0x1234, 0x5678|0xBEEF, 7}@, 99 } },
        [@{1|31}@] = { .PacketRate = @{3|5}@, .FcnCode = 1 },
        [@{5|6}@]  = { .FcnCode = 2, .PayloadLength = 8 }, /* no rate: not used */
    },
};
static uint32 still(osal_id_t id) { (void)id; usleep(1000); return 1; } /* a clock so slow that no timer runs out */
static void files(void)
{
    table.Config[0].MessageID          = CFE_SB_ValueToMsgId(@{0x1801|0x18A5}@);
    table.Config[@{1|31}@].MessageID   = CFE_SB_ValueToMsgId(@{0x1802|0x18A6}@);
    table.Config[@{5|6}@].MessageID    = CFE_SB_ValueToMsgId(0x1803);
    core_up();
    master_clock(still);
    table_file(SCH_LAB_PLATFORM_TBL_DEFAULT_FILE, "SCH_LAB.Schedule", &table, sizeof table);
}

TEST(SCH_LAB_LocalTimerCallback__gives_one_tick)
{
    OS_count_sem_prop_t p;
    osal_up();
    CHECK_INT(OS_CountSemCreate(&SCH_LAB_Global.TimingSem, "T", @{0|4}@, 0), OS_SUCCESS);
    SCH_LAB_LocalTimerCallback(OS_OBJECT_ID_UNDEFINED, NULL);
    SCH_LAB_LocalTimerCallback(OS_OBJECT_ID_UNDEFINED, NULL);
    CHECK_INT(OS_CountSemGetInfo(SCH_LAB_Global.TimingSem, &p), OS_SUCCESS);
    CHECK_INT(p.value, @{2|6}@);
}

TEST(SCH_LAB_AppInit__prepares_the_commands_of_the_table)
{
    CFE_SB_MsgId_t    id;
    CFE_MSG_Size_t    size;
    CFE_MSG_FcnCode_t code;
    OS_timer_prop_t   timer;
    osal_index_t      index;
    CFE_SB_Buffer_t  *got;
    files();
    as_app("SCH_LAB");
    CHECK_INT(SCH_LAB_AppInit(), CFE_SUCCESS);
    SCH_LAB_StateEntry_t *e = &SCH_LAB_Global.State[0];
    CFE_MSG_GetMsgId(CFE_MSG_PTR(e->CommandHeader), &id);
    CFE_MSG_GetSize(CFE_MSG_PTR(e->CommandHeader), &size);
    CFE_MSG_GetFcnCode(CFE_MSG_PTR(e->CommandHeader), &code);
    CHECK_INT(CFE_SB_MsgIdToValue(id), @{0x1801|0x18A5}@);
    CHECK_INT(size, sizeof(CFE_MSG_CommandHeader_t) + 4);
    CHECK_INT(code, @{3|9}@);
    CHECK_INT(e->PacketRate, 2);
    CHECK_INT(e->MessageBuffer[0], @{0x1234|0xBEEF}@);
    CHECK_INT(e->MessageBuffer[1], @{0x5678|7}@);
    CHECK_INT(SCH_LAB_Global.State[@{1|31}@].PacketRate, @{3|5}@);
    CHECK_INT(SCH_LAB_Global.State[@{5|6}@].PacketRate, 0);
    CHECK_INT(SCH_LAB_Global.State[@{5|6}@].PayloadLength, 0);
    CHECK_INT(OS_TimerGetInfo(SCH_LAB_Global.TimerId, &timer), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdToArrayIndex(OS_OBJECT_TYPE_OS_TIMECB, SCH_LAB_Global.TimerId, &index), OS_SUCCESS);
    CHECK(OS_timecb_table[index].wait_time > 900000 && OS_timecb_table[index].wait_time <= 1000000); /* the first after a second */
    CHECK_INT(timer.interval_time, @{250000|20000}@);
    AWAIT(strstr(captured(), "SCH Lab Initialized."));
    CHECK_LACKS(syslog_text(), "tick rate");
    send_command(CFE_TIME_ONEHZ_CMD_MID, 0, 8);
    CHECK_INT(CFE_SB_ReceiveBuffer(&got, SCH_LAB_Global.CmdPipe, CFE_SB_POLL), CFE_SUCCESS);
}

static void rate(uint32 ticks, uint32 microseconds, const char *text)
{
    OS_timer_prop_t timer;
    table.TickRate = ticks;
    files();
    as_app("SCH_LAB");
    CHECK_INT(SCH_LAB_AppInit(), CFE_SUCCESS);
    CHECK_INT(OS_TimerGetInfo(SCH_LAB_Global.TimerId, &timer), OS_SUCCESS);
    CHECK_INT(timer.interval_time, microseconds);
    CHECK_HAS(syslog_text(), text);
}
TEST(SCH_LAB_AppInit__remarks_on_odd_tick_rates)
{
    CHECK_EXITS(rate(0, 1000000, "Using default tick rate of 1 second"), 0);
    CHECK_EXITS(rate(@{3|7}@, @{333333|142857}@, "WARNING: tick rate of @{3|7}@ is not an integer number of microseconds"), 0);
}

static void cannot(int what, int32 expected, const char *text)
{
    osal_id_t        id;
    CFE_TBL_Handle_t handle;
    files();
    as_app(what == 3 ? "@{SOMEONE|OTHER}@" : "SCH_LAB");
    if (what == 0)
        CHECK_INT(OS_CountSemCreate(&id, "SCH_LAB", 0, 0), OS_SUCCESS);
    if (what == 1)
        master_clock(NULL);
    if (what == 2)
        CHECK_INT(OS_TimeBaseGetIdByName(&id, "cFS-Master") == OS_SUCCESS ? OS_TimerAdd(&id, "SCH_LAB", id, SCH_LAB_LocalTimerCallback, NULL) : -1, OS_SUCCESS);
    if (what == 4)
        CHECK_INT(unlink("cf/sch_lab_table.tbl"), 0);
    if (what == 5)
        CHECK_INT(CFE_TBL_Register(&handle, "Schedule", @{8|80}@, CFE_TBL_OPT_DEFAULT, NULL), CFE_SUCCESS); /* of another size */
    CHECK_INT(SCH_LAB_AppInit(), expected);
    CHECK_HAS(syslog_text(), text);
}
TEST(SCH_LAB_AppInit__reports_what_it_could_not_do)
{
    CHECK_EXITS(cannot(0, CFE_STATUS_EXTERNAL_RESOURCE_FAIL, "OS_CountSemCreate failed"), 0);
    CHECK_EXITS(cannot(1, CFE_STATUS_EXTERNAL_RESOURCE_FAIL, "OS_TimeBaseGetIdByName failed"), 0);
    CHECK_EXITS(cannot(2, CFE_STATUS_EXTERNAL_RESOURCE_FAIL, "OS_TimerAdd failed"), 0);
    CHECK_EXITS(cannot(3, CFE_TBL_ERR_FILE_FOR_WRONG_TABLE, "Error Loading Table ScheduleTable"), 0);
    CHECK_EXITS(cannot(4, CFE_TBL_ERR_ACCESS, "Error Loading Table ScheduleTable"), 0);
    CHECK_EXITS(cannot(5, CFE_TBL_ERR_DUPLICATE_DIFF_SIZE, "Error Registering ScheduleTable"), 0);
}

static void warns(int pipe_taken, const char *text)
{
    CFE_SB_PipeId_t other;
    files();
    as_app("SCH_LAB");
    if (pipe_taken)
        CHECK_INT(CFE_SB_CreatePipe(&other, 1, "SCH_LAB_CMD_PIPE"), CFE_SUCCESS);
    else
        use_up_routes(0);
    CHECK_INT(SCH_LAB_AppInit(), CFE_SUCCESS); /* goes on */
    AWAIT(strstr(captured(), text));
}
TEST(SCH_LAB_AppInit__goes_on_without_its_pipe)
{
    CHECK_EXITS(warns(1, "SCH Error creating pipe!"), 0);
    CHECK_EXITS(warns(0, "SCH Error subscribing to 1hz!"), 0);
}

static void tick(void)
{
    OS_count_sem_prop_t p;
    CHECK_INT(OS_CountSemGive(SCH_LAB_Global.TimingSem), OS_SUCCESS);
    AWAIT(OS_CountSemGetInfo(SCH_LAB_Global.TimingSem, &p) == OS_SUCCESS && p.value == 0);
    usleep(30000);
}
TEST(SCH_LAB_AppMain__sends_each_command_at_its_rate)
{
    int first = 0, second = 0;
    files();
    as_app("UNIT");
    CHECK_INT(CFE_EVS_Register(NULL, 0, CFE_EVS_EventFilter_BINARY), CFE_SUCCESS);
    CFE_ES_AppRecord_t *app = start_app(SCH_LAB_AppMain, "SCH_LAB", CFE_ES_AppType_EXTERNAL);
    AWAIT(app->AppState == CFE_ES_AppState_RUNNING);
    hear(@{0x1801|0x18A5}@), hear(@{0x1802|0x18A6}@);
    tick(), tick(), tick();
    CHECK(CFE_SB_ReceiveBuffer(&(CFE_SB_Buffer_t *) { NULL }, unit_pipe, CFE_SB_POLL) == CFE_SB_NO_MESSAGE); /* waits for the first second */
    send_command(CFE_TIME_ONEHZ_CMD_MID, 0, 8);
    for (int i = 1; i <= @{12|10}@; i++)
    {
        CFE_SB_Buffer_t *got;
        CFE_SB_MsgId_t   id;
        tick();
        while (CFE_SB_ReceiveBuffer(&got, unit_pipe, CFE_SB_POLL) == CFE_SUCCESS)
        {
            CFE_MSG_GetMsgId(&got->Msg, &id);
            CFE_SB_MsgIdToValue(id) == @{0x1801|0x18A5}@ ? first++ : second++;
        }
        CHECK_INT(first, i / 2);
        CHECK_INT(second, i / @{3|5}@);
    }
    app->ControlReq.AppControlRequest = CFE_ES_RunStatus_SYS_DELETE;
    tick();
    AWAIT(app->AppState == CFE_ES_AppState_STOPPED);
}
TEST(SCH_LAB_AppMain__stops_when_it_cannot_start)
{
    osal_id_t id;
    files();
    CHECK_INT(@{OS_CountSemCreate(&id, "SCH_LAB", 0, 0)|(id = OS_OBJECT_ID_UNDEFINED, unlink("cf/sch_lab_table.tbl"))}@, 0);
    CFE_ES_AppRecord_t *app = start_app(SCH_LAB_AppMain, "SCH_LAB", CFE_ES_AppType_EXTERNAL);
    AWAIT(app->AppState == CFE_ES_AppState_STOPPED);
    CHECK_INT(app->ControlReq.AppControlRequest, CFE_ES_RunStatus_APP_ERROR);
    CHECK_HAS(syslog_text(), "SCH_LAB: Error Initializing RC = 0x");
}
