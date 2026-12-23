#include "osal/src/os/portable/os-impl-posix-dl-symtab.c"
#include "unit.h"

TEST(OS_ModuleSymbolLookup_Impl__looks_in_the_module)
{
    OS_object_token_t token = { .obj_type = OS_OBJECT_TYPE_OS_MODULE, .obj_idx = 4 };
    cpuaddr           at    = 0;
    void             *math  = dlopen("libm.so.6", RTLD_NOW);
    CHECK(math != NULL);
    OS_OBJECT_TABLE_GET(OS_impl_module_table, token)->dl_handle = math;
    CHECK_INT(OS_ModuleSymbolLookup_Impl(&token, &at, "exp"), OS_SUCCESS);
    CHECK(at == (cpuaddr)dlsym(math, "exp"));
    CHECK_INT(OS_ModuleSymbolLookup_Impl(&token, &at, "missing_symbol"), OS_ERROR);
}

TEST(OS_GenericSymbolLookup_Impl__reports_a_missing_symbol)
{
    cpuaddr at   = 9;
    void   *math = dlopen("libm.so.6", RTLD_NOW);
    CHECK_INT(OS_GenericSymbolLookup_Impl(math, &at, "missing_symbol"), OS_ERROR);
    CHECK_INT(at, 0);
    CHECK_INT(OS_GenericSymbolLookup_Impl(math, &at, "log"), OS_SUCCESS); /* the earlier error is forgotten */
    CHECK(at == (cpuaddr)dlsym(math, "log"));
}
