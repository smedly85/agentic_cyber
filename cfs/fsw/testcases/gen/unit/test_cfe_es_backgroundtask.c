#include "cfe/modules/es/fsw/src/cfe_es_backgroundtask.c"
#include "core.h"

TEST(CFE_ES_BackgroundWakeup__gives_the_work_semaphore_once)
{
    osal_up();
    CHECK_INT(OS_BinSemCreate(&CFE_ES_Global.BackgroundTask.WorkSem, "BG", 0, 0), OS_SUCCESS);
    for (int i = 0; i < @{1|3}@; i++)
        CFE_ES_BackgroundWakeup();
    CHECK_INT(OS_BinSemTimedWait(CFE_ES_Global.BackgroundTask.WorkSem, 1000), OS_SUCCESS);
    CHECK_INT(OS_BinSemTimedWait(CFE_ES_Global.BackgroundTask.WorkSem, 10), OS_SEM_TIMEOUT);
}

TEST(CFE_ES_BackgroundWakeup__is_harmless_before_the_task_exists)
{
    es_up();
    CFE_ES_Global.BackgroundTask.WorkSem = @{OS_OBJECT_ID_UNDEFINED|OS_ObjectIdFromInteger(0x7777)}@;
    CFE_ES_BackgroundWakeup();
}

TEST(CFE_ES_ActiveJob__is_always_active)
{
    CHECK(CFE_ES_ActiveJob(0, NULL));
    CHECK(CFE_ES_ActiveJob(@{1000|5}@, NULL));
}

static void *background(void *arg)
{
    CFE_ES_BackgroundTask();
    return arg;
}
static double next_round(int running)
{
    pthread_t t;
    CFE_ES_Global.BackgroundAppScanState.BackgroundScanTimer = 100000;
    CHECK_INT(OS_BinSemCreate(&CFE_ES_Global.BackgroundTask.WorkSem, "BG", 0, 0), OS_SUCCESS);
    pthread_create(&t, NULL, background, NULL);
    AWAIT(CFE_ES_Global.BackgroundTask.NumJobsRunning == running);
    double start = unit_seconds();
    CFE_ES_Global.BackgroundTask.WorkSem = OS_OBJECT_ID_UNDEFINED; /* found after this round */
    pthread_join(t, NULL);
    CHECK_HAS(syslog_text(), "Failed to take background sem: -16");
    return unit_seconds() - start;
}
TEST(CFE_ES_BackgroundTask__runs_the_jobs_about_every_second)
{
    core_up();
    double wait = next_round(2);
    CHECK(wait > 0.9 && wait < 5);
}
TEST(CFE_ES_BackgroundTask__runs_more_often_while_there_is_work)
{
    core_up();
    CFE_ES_AppRecord_t *app = app_in(@{3|9}@, CFE_ES_AppState_@{WAITING|STOPPED}@);
    app->Type                    = CFE_ES_AppType_EXTERNAL;
    app->ControlReq.AppTimerMsec = 1000000;
    CFE_ES_Global.TaskData.CommandCounter = 1;
    double wait = next_round(3);
    CHECK(wait > 0.2 && wait < 0.9);
}
TEST(CFE_ES_BackgroundTask__tells_the_jobs_the_time_that_passed)
{
    pthread_t t;
    core_up();
    CFE_ES_AppRecord_t *app = app_in(@{3|9}@, CFE_ES_AppState_WAITING);
    app->Type                    = CFE_ES_AppType_EXTERNAL;
    app->ControlReq.AppTimerMsec = 1000000;
    CFE_ES_Global.TaskData.CommandCounter = 1;
    CHECK_INT(OS_BinSemCreate(&CFE_ES_Global.BackgroundTask.WorkSem, "BG", 0, 0), OS_SUCCESS);
    double start = unit_seconds();
    pthread_create(&t, NULL, background, NULL);
    usleep(@{600000|900000}@);
    CFE_ES_BackgroundWakeup();
    AWAIT(app->ControlReq.AppTimerMsec <= 1000000 - @{590|890}@);
    CHECK(app->ControlReq.AppTimerMsec >= 1000000 - (unit_seconds() - start) * 1000 - 1);
}

TEST(CFE_ES_BackgroundInit__starts_the_task)
{
    core_app("@{UNIT|CFE_ES}@");
    CHECK_INT(CFE_ES_BackgroundInit(), CFE_SUCCESS);
    CHECK_INT(OS_IdentifyObject(CFE_ES_Global.BackgroundTask.WorkSem), OS_OBJECT_TYPE_OS_BINSEM);
    CFE_ES_TaskRecord_t *task = CFE_ES_LocateTaskRecordByID(CFE_ES_Global.BackgroundTask.TaskID);
    CHECK(CFE_ES_TaskRecordIsMatch(task, CFE_ES_Global.BackgroundTask.TaskID));
    CHECK_STR(task->TaskName, "ES_BG_TASK");
    AWAIT(CFE_ES_Global.BackgroundTask.NumJobsRunning > 0);
}

TEST(CFE_ES_BackgroundInit__reports_a_failure)
{
    osal_id_t id;
    es_up();
    CHECK_INT(CFE_ES_BackgroundInit(), CFE_ES_ERR_RESOURCEID_NOT_VALID); /* only an application has tasks */
    CHECK_HAS(syslog_text(), "Failed to create background task");
    CHECK_INT(OS_BinSemDelete(CFE_ES_Global.BackgroundTask.WorkSem), OS_SUCCESS);
    CHECK_INT(OS_BinSemCreate(&id, "ES_BG_SEM", @{0|1}@, 0), OS_SUCCESS);
    CHECK_INT(CFE_ES_BackgroundInit(), CFE_STATUS_EXTERNAL_RESOURCE_FAIL);
    CHECK_HAS(syslog_text(), "Failed to create background sem");
}
