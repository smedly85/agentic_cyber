#include "psp/fsw/modules/soft_timebase/cfe_psp_soft_timebase.c"
#include "unit.h"

TEST(soft_timebase_Init__starts_the_master_clock)
{
    osal_id_t          id;
    OS_timebase_prop_t info;
    capture();
    osal_up();
    soft_timebase_Init(@{0|4}@);
    CHECK_INT(OS_TimeBaseGetIdByName(&id, "cFS-Master"), OS_SUCCESS);
    CHECK_INT(OS_TimeBaseGetInfo(id, &info), OS_SUCCESS);
    CHECK_INT(info.nominal_interval_time, 10000);
    for (int i = 0; i < 1000 && info.freerun_time < @{30000|50000}@; i++, usleep(2000))
        OS_TimeBaseGetInfo(id, &info);
    CHECK(info.freerun_time >= @{30000|50000}@);
}

TEST(soft_timebase_Init__reports_a_clock_that_exists)
{
    osal_id_t id;
    capture();
    osal_up();
    CHECK_INT(OS_TimeBaseCreate(&id, "cFS-Master", NULL), OS_SUCCESS);
    soft_timebase_Init(@{1|2}@);
    CHECK_HAS(captured(), "Failed to configure software timebase 'cFS-Master'");
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_TIMEBASE), 1);
}
