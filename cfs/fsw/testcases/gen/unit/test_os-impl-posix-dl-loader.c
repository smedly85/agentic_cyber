#define _GNU_SOURCE
#include "osal/src/os/portable/os-impl-posix-dl-loader.c"
#include "unit.h"
#include <dlfcn.h>

static OS_object_token_t                 token = { .obj_type = OS_OBJECT_TYPE_OS_MODULE, .obj_idx = @{1|4}@ };
static OS_impl_module_internal_record_t *impl;
static int32 load(uint32 flags)
{
    CHECK_INT(system("test -f x.so || cp /lib/*-linux-gnu/libm.so.6 x.so"), 0);
    impl = OS_OBJECT_TABLE_GET(OS_impl_module_table, token);
    OS_OBJECT_TABLE_GET(OS_module_table, token)->flags = flags;
    return OS_ModuleLoad_Impl(&token, "./x.so");
}

TEST(OS_ModuleLoad_Impl__shares_symbols_only_when_asked)
{
    CHECK_INT(load(OS_MODULE_FLAG_LOCAL_SYMBOLS), OS_SUCCESS);
    CHECK(dlsym(impl->dl_handle, "@{cos|sin}@") != NULL);
    CHECK(dlsym(RTLD_DEFAULT, "@{cosl|sinl}@") == NULL);
    CHECK_INT(load(OS_MODULE_FLAG_GLOBAL_SYMBOLS), OS_SUCCESS);
    CHECK(dlsym(RTLD_DEFAULT, "@{cosl|sinl}@") != NULL);
}

TEST(OS_ModuleLoad_Impl__reports_an_unusable_file)
{
    impl = OS_OBJECT_TABLE_GET(OS_impl_module_table, token);
    CHECK_INT(OS_ModuleLoad_Impl(&token, "./@{absent|gone}@.so"), OS_ERROR);
    CHECK_INT(system("echo @{text|words}@ > bad.so"), 0);
    CHECK_INT(OS_ModuleLoad_Impl(&token, "./bad.so"), OS_ERROR);
    CHECK(impl->dl_handle == NULL);
}

TEST(OS_ModuleUnload_Impl__takes_it_out_of_memory)
{
    CHECK_INT(load(OS_MODULE_FLAG_@{LOCAL|GLOBAL}@_SYMBOLS), OS_SUCCESS);
    CHECK_INT(system("grep -q /x.so /proc/$PPID/maps"), 0);
    CHECK_INT(OS_ModuleUnload_Impl(&token), OS_SUCCESS);
    CHECK(impl->dl_handle == NULL);
    CHECK(system("grep -q /x.so /proc/$PPID/maps") != 0);
}

TEST(OS_ModuleGetInfo_Impl__has_nothing_to_add)
{
    OS_module_prop_t info;
    memset(&info, 0, sizeof info);
    CHECK_INT(OS_ModuleGetInfo_Impl(&token, &info), OS_SUCCESS);
    CHECK(!info.addr.valid); /* the host does not tell where a module is */
}
