#include "osal/src/os/portable/os-impl-posix-dl-symtab.c"
#include "unit.h"

TEST(OS_ModuleSymbolLookup_Impl__looks_in_the_module)
{
    OS_object_token_t token = { .obj_type = OS_OBJECT_TYPE_OS_MODULE, .obj_idx = @{1|4}@ };
    cpuaddr           at    = 0;
    void             *math  = dlopen("libm.so.6", RTLD_NOW);
    CHECK(math != NULL);
    OS_OBJECT_TABLE_GET(OS_impl_module_table, token)->dl_handle = math;
    CHECK_INT(OS_ModuleSymbolLookup_Impl(&token, &at, "@{cos|exp}@"), OS_SUCCESS);
    CHECK(at == (cpuaddr)dlsym(math, "@{cos|exp}@"));
    CHECK_INT(OS_ModuleSymbolLookup_Impl(&token, &at, "@{no_such|missing_symbol}@"), OS_ERROR);
}

TEST(OS_GenericSymbolLookup_Impl__reports_a_missing_symbol)
{
    cpuaddr at   = @{5|9}@;
    void   *math = dlopen("libm.so.6", RTLD_NOW);
    CHECK_INT(OS_GenericSymbolLookup_Impl(math, &at, "@{no_such|missing_symbol}@"), OS_ERROR);
    CHECK_INT(at, 0);
    CHECK_INT(OS_GenericSymbolLookup_Impl(math, &at, "@{sqrt|log}@"), OS_SUCCESS); /* the earlier error is forgotten */
    CHECK(at == (cpuaddr)dlsym(math, "@{sqrt|log}@"));
}
