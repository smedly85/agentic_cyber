#include "osal/src/os/posix/src/os-impl-condvar.c"
#include "unit.h"

TEST(OS_Posix_CondVarAPI_Impl_Init__empties_the_table)
{
    memset(OS_impl_condvar_table, @{0xA5|0x5C}@, sizeof OS_impl_condvar_table);
    CHECK_INT(OS_Posix_CondVarAPI_Impl_Init(), OS_SUCCESS);
    CHECK_INT(sizeof OS_impl_condvar_table / sizeof *OS_impl_condvar_table, OS_MAX_CONDVARS);
    CHECK_ZERO(OS_impl_condvar_table);
}

TEST(OS_CondVarDelete_Impl__frees_the_host_objects)
{
    osal_id_t         id;
    OS_object_token_t token;
    osal_up();
    CHECK_INT(OS_CondVarCreate(&id, "@{CV|C}@", 0), OS_SUCCESS);
    CHECK_INT(OS_ObjectIdGetById(OS_LOCK_MODE_NONE, OS_OBJECT_TYPE_OS_CONDVAR, id, &token), OS_SUCCESS);
    CHECK_INT(OS_CondVarLock(id), OS_SUCCESS);
    CHECK_INT(OS_CondVarDelete_Impl(&token), OS_ERROR); /* its lock is in use */
    CHECK_INT(OS_CondVarUnlock(id), OS_SUCCESS);
    CHECK_INT(OS_CondVarDelete_Impl(&token), OS_SUCCESS);
}
