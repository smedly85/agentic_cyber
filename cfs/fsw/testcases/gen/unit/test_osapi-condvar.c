#include "osal/src/os/shared/src/osapi-condvar.c"
#include "unit.h"

TEST(OS_CondVarAPI_Init__empties_the_table)
{
    memset(OS_condvar_table, @{0xA5|0x5C}@, sizeof OS_condvar_table);
    CHECK_INT(OS_CondVarAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_condvar_table);
}

TEST(OS_CondVarDelete__removes_the_object_once)
{
    osal_id_t id, again, other;
    osal_up();
    CHECK_INT(OS_CondVarCreate(&id, "@{CV|C}@", 0), OS_SUCCESS);
    CHECK_INT(OS_CondVarDelete(id), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_CONDVAR), 0);
    CHECK_INT(OS_CondVarDelete(id), OS_ERR_INVALID_ID);
    CHECK_INT(OS_CondVarCreate(&again, "@{CV|C}@", 0), OS_SUCCESS); /* the name is free again */
    CHECK(!OS_ObjectIdEqual(id, again));
    CHECK_INT(OS_MutSemCreate(&other, "other", 0), OS_SUCCESS);
    CHECK_INT(OS_CondVarDelete(@{other|OS_OBJECT_ID_UNDEFINED}@), OS_ERR_INVALID_ID);
    CHECK_INT(OS_CondVarDelete(@{OS_ObjectIdFromInteger(12345)|other}@), OS_ERR_INVALID_ID);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_CONDVAR), 1);
}
