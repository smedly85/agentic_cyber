#include "osal/src/os/shared/src/osapi-module.c"
#include "unit.h"

TEST(OS_ModuleAPI_Init__empties_the_table)
{
    memset(OS_module_table, 0x5C, sizeof OS_module_table);
    CHECK_INT(OS_ModuleAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_module_table);
}

TEST(OS_ModuleUnload__unloads_once)
{
    osal_id_t id, map;
    cpuaddr   address;
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&map, ".", "/lib"), OS_SUCCESS);
    CHECK_INT(system("cp /lib/*-linux-gnu/libm.so.6 x.so"), 0);
    CHECK_INT(OS_ModuleLoad(&id, "CALC", "/lib/x.so", OS_MODULE_FLAG_LOCAL_SYMBOLS), OS_SUCCESS);
    CHECK_INT(OS_ModuleSymbolLookup(id, &address, "sin"), OS_SUCCESS);
    CHECK_INT(system("grep -q /x.so /proc/$PPID/maps"), 0);
    CHECK_INT(OS_ModuleUnload(id), OS_SUCCESS);
    CHECK(system("grep -q /x.so /proc/$PPID/maps") != 0); /* gone from memory */
    CHECK_INT(OS_ModuleSymbolLookup(id, &address, "sin"), OS_ERR_INVALID_ID);
    CHECK_INT(OS_ModuleUnload(id), OS_ERR_INVALID_ID);
    CHECK_INT(OS_ModuleUnload(OS_ObjectIdFromInteger(0xA0004)), OS_ERR_INVALID_ID);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MODULE), 0);
}

static int here;
OS_static_symbol_record_t OS_STATIC_SYMBOL_TABLE[] = {
    { "Open", (void (*)(void))&here, "IO" }, { "Start2", (void (*)(void))(&here + 1), "FS" }, { "Start2", (void (*)(void))(&here + 2), "IO" }, { NULL, NULL, NULL }
};

TEST(OS_ModuleLoad_Static__knows_the_modules_that_are_linked_in)
{
    CHECK_INT(OS_ModuleLoad_Static("IO"), OS_SUCCESS);
    CHECK_INT(OS_ModuleLoad_Static("FS"), OS_SUCCESS);
    CHECK_INT(OS_ModuleLoad_Static("Start2"), OS_ERR_NAME_NOT_FOUND);
}

TEST(OS_SymbolLookup_Static__finds_the_symbol_of_the_module)
{
    cpuaddr at = 5;
    CHECK_INT(OS_SymbolLookup_Static(&at, "Open", "IO"), OS_SUCCESS);
    CHECK(at == (cpuaddr)&here);
    CHECK_INT(OS_SymbolLookup_Static(&at, "Start2", "IO"), OS_SUCCESS);
    CHECK(at == (cpuaddr)(&here + 2));
    CHECK_INT(OS_SymbolLookup_Static(&at, "Start2", NULL), OS_SUCCESS); /* any module: the first */
    CHECK(at == (cpuaddr)(&here + 1));
    CHECK_INT(OS_SymbolLookup_Static(&at, "Open", "FS"), OS_ERROR);
    CHECK_INT(OS_SymbolLookup_Static(&at, "Opens", NULL), OS_ERROR);
    CHECK(at == (cpuaddr)(&here + 1));
}

static void lib_dir(void)
{
    osal_id_t map;
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&map, ".", "/lib"), OS_SUCCESS);
    CHECK_INT(system("cp /lib/*-linux-gnu/libm.so.6 x.so"), 0);
}

TEST(OS_ModuleLoad__loads_a_file_or_a_linked_in_module)
{
    osal_id_t        id, found;
    OS_module_prop_t info;
    lib_dir();
    CHECK_INT(OS_ModuleLoad(&id, "CALC", "/lib/x.so", OS_MODULE_FLAG_GLOBAL_SYMBOLS), OS_SUCCESS);
    CHECK_INT(OS_ModuleInfo(id, &info), OS_SUCCESS);
    CHECK_STR(info.name, "CALC");
    CHECK_STR(info.filename, "/lib/x.so");
    CHECK_INT(OS_ModuleLoad(&found, "CALC", "/lib/x.so", 0), OS_ERR_NAME_TAKEN);
    CHECK_INT(OS_ModuleLoad(&id, "IO", "/nowhere/at/all", 0), OS_SUCCESS); /* its file does not matter */
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MODULE), 2);
}

TEST(OS_ModuleLoad__refuses_bad_names_and_files)
{
    osal_id_t id;
    char      name[OS_MAX_API_NAME + 1];
    lib_dir();
    memset(name, 'n', sizeof name);
    name[sizeof name - 1] = 0;
    CHECK_INT(OS_ModuleLoad(NULL, "a", "/lib/x.so", 0), OS_INVALID_POINTER);
    CHECK_INT(OS_ModuleLoad(&id, NULL, "/lib/x.so", 0), OS_INVALID_POINTER);
    CHECK_INT(OS_ModuleLoad(&id, name, "/lib/x.so", 0), OS_ERR_NAME_TOO_LONG);
    CHECK_INT(OS_ModuleLoad(&id, "a", NULL, 0), OS_INVALID_POINTER);
    CHECK_INT(OS_ModuleLoad(&id, "a", "lib/x.so", 0), OS_FS_ERR_PATH_INVALID);
    CHECK_INT(OS_ModuleLoad(&id, "a", "/lib/gone.so", 0), OS_ERROR);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_MODULE), 0);
}

TEST(OS_ModuleSymbolLookup__looks_in_the_file_then_among_the_linked_in)
{
    osal_id_t file, in;
    cpuaddr   at = 0;
    lib_dir();
    CHECK_INT(OS_ModuleLoad(&file, "F", "/lib/x.so", OS_MODULE_FLAG_LOCAL_SYMBOLS), OS_SUCCESS);
    CHECK_INT(OS_ModuleLoad(&in, "IO", NULL, 0), OS_SUCCESS);
    CHECK_INT(OS_ModuleSymbolLookup(file, &at, "sin"), OS_SUCCESS);
    CHECK(at != 0);
    CHECK_INT(OS_ModuleSymbolLookup(in, &at, "Open"), OS_SUCCESS);
    CHECK(at == (cpuaddr)&here);
    CHECK_INT(OS_ModuleSymbolLookup(file, &at, "Open"), OS_ERROR); /* of the other module */
    CHECK_INT(OS_ModuleSymbolLookup(file, &at, "no_such_symbol"), OS_ERROR);
    CHECK_INT(OS_ModuleSymbolLookup(file, NULL, "cos"), OS_INVALID_POINTER);
    CHECK_INT(OS_ModuleSymbolLookup(file, &at, NULL), OS_INVALID_POINTER);
    CHECK_INT(OS_ModuleSymbolLookup(OS_ObjectIdFromInteger(0xA0005), &at, "cos"), OS_ERR_INVALID_ID);
}

TEST(OS_ModuleInfo__describes_a_loaded_module)
{
    osal_id_t        id;
    OS_module_prop_t info;
    lib_dir();
    CHECK_INT(OS_ModuleLoad(&id, "CALC", "/lib/x.so", OS_MODULE_FLAG_LOCAL_SYMBOLS), OS_SUCCESS);
    memset(&info, 0xFF, sizeof info);
    CHECK_INT(OS_ModuleInfo(id, &info), OS_SUCCESS);
    CHECK_STR(info.name, "CALC");
    CHECK_STR(info.filename, "/lib/x.so");
    CHECK(!info.addr.valid); /* unknown on this host */
    CHECK_INT(OS_ModuleInfo(id, NULL), OS_INVALID_POINTER);
    CHECK_INT(OS_ModuleUnload(id), OS_SUCCESS); /* it is not held */
    CHECK_INT(OS_ModuleInfo(id, &info), OS_ERR_INVALID_ID);
    CHECK_ZERO(info);
}
