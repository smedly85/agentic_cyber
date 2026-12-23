/* Fixed virtual-to-host directory mappings. */
#include "osal/src/os/shared/src/osapi-filesys.c"
#include "unit.h"

TEST(OS_FileSysAddFixedMap__maps_a_virtual_directory)
{
    osal_id_t id;
    char      host[OS_MAX_LOCAL_PATH_LEN];
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&id, "./@{data|store}@", "/@{d|s}@"), OS_SUCCESS);
    CHECK(OS_ObjectIdDefined(id));
    CHECK_INT(OS_TranslatePath("/@{d|s}@/sub/f.txt", host), OS_SUCCESS);
    CHECK_STR(host, "./@{data|store}@/sub/f.txt");
    CHECK(OS_filesys_table[OSAL_INDEX_C(0)].flags & OS_FILESYS_FLAG_IS_FIXED || OS_filesys_table[OSAL_INDEX_C(1)].flags & OS_FILESYS_FLAG_IS_FIXED);
}

TEST(OS_FileSysAddFixedMap__creates_a_missing_directory)
{
    osal_id_t   id;
    struct stat s;
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&id, "./@{new|fresh}@", "/n"), OS_SUCCESS);
    CHECK(stat("@{new|fresh}@", &s) == 0 && S_ISDIR(s.st_mode));
}

TEST(OS_FileSysAddFixedMap__refuses_bad_arguments)
{
    osal_id_t id;
    char      path[OS_MAX_LOCAL_PATH_LEN + @{10|1}@];
    osal_up();
    memset(path, 'p', sizeof path);
    path[sizeof path - 1] = 0;
    CHECK_INT(OS_FileSysAddFixedMap(NULL, ".", "/a"), OS_INVALID_POINTER);
    CHECK_INT(OS_FileSysAddFixedMap(&id, NULL, "/a"), OS_INVALID_POINTER);
    CHECK_INT(OS_FileSysAddFixedMap(&id, ".", NULL), OS_INVALID_POINTER);
    CHECK_INT(OS_FileSysAddFixedMap(&id, path, "/a"), OS_FS_ERR_PATH_TOO_LONG);
    CHECK_INT(OS_FileSysAddFixedMap(&id, ".", path), OS_FS_ERR_PATH_TOO_LONG);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_FILESYS), 0);
}

TEST(OS_FileSysAddFixedMap__refuses_a_virtual_path_in_use)
{
    osal_id_t a, b;
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&a, "./one", "/@{v|w}@"), OS_SUCCESS);
    CHECK_INT(OS_FileSysAddFixedMap(&b, "./two", "/@{v|w}@"), OS_ERR_NAME_TAKEN);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_FILESYS), 1);
}

TEST(OS_FileSysAddFixedMap__a_failure_leaves_no_mapping)
{
    osal_id_t id;
    osal_up();
    close(open("plain", O_CREAT | O_WRONLY, 0600));
    CHECK_INT(OS_FileSysAddFixedMap(&id, "./plain", "/@{p|q}@"), OS_FS_ERR_DRIVE_NOT_CREATED);
    CHECK(!OS_ObjectIdDefined(id));
    CHECK_INT(OS_FileSysAddFixedMap(&id, "./other", "/@{p|q}@"), OS_SUCCESS);
}

TEST(OS_FileSysAPI_Init__empties_the_table)
{
    memset(OS_filesys_table, @{0xA5|0x5C}@, sizeof OS_filesys_table);
    CHECK_INT(OS_FileSysAPI_Init(), OS_SUCCESS);
    CHECK_ZERO(OS_filesys_table);
}

/* ---- volumes ---- */

static OS_filesys_internal_record_t *volume(const char *device)
{
    for (int i = 0; i < OS_MAX_FILE_SYSTEMS; i++)
        if (OS_ObjectIdDefined(OS_global_filesys_table[i].active_id) && strcmp(OS_filesys_table[i].device_name, device) == 0)
            return &OS_filesys_table[i];
    UNIT_FAIL("no volume %s", device);
}

/* The first volume that was made. */
static OS_filesys_internal_record_t *first_volume(void)
{
    for (int i = 0; i < OS_MAX_FILE_SYSTEMS; i++)
        if (OS_ObjectIdDefined(OS_global_filesys_table[i].active_id))
            return &OS_filesys_table[i];
    UNIT_FAIL("no volume");
}

static void check_make(int32 (*make)(char *, const char *, const char *, size_t, osal_blockcount_t))
{
    char long_name[OS_FS_DEV_NAME_LEN + 1], device[OS_FS_DEV_NAME_LEN];
    osal_up();
    CHECK_INT(make(NULL, "/dev@{0|1}@", "RAM@{8|9}@", @{512|1024}@, @{20|40}@), OS_SUCCESS);
    OS_filesys_internal_record_t *made = volume("/dev@{0|1}@");
    CHECK_STR(made->volume_name, "RAM@{8|9}@");
    CHECK_INT(made->blocksize, @{512|1024}@);
    CHECK_INT(made->numblocks, @{20|40}@);
    CHECK_INT(made->fstype, OS_FILESYS_TYPE_VOLATILE_DISK);
    CHECK_INT(made->flags, OS_FILESYS_FLAG_IS_READY);
    CHECK_INT(make(NULL, "/dev@{0|1}@", "RAM", 512, 20), OS_ERR_NAME_TAKEN);
    CHECK_INT(make(NULL, NULL, "RAM", 512, 20), OS_INVALID_POINTER);
    CHECK_INT(make(NULL, "/d", NULL, 512, 20), OS_INVALID_POINTER);
    CHECK_INT(make(NULL, "@{|/d}@", "@{RAM|}@", 512, 20), OS_FS_ERR_PATH_INVALID);
    memset(long_name, 'l', sizeof long_name);
    long_name[sizeof long_name - 1] = 0;
    CHECK_INT(make(NULL, long_name, "RAM", 512, 20), OS_FS_ERR_PATH_TOO_LONG);
    CHECK_INT(make(NULL, "/d", long_name, 512, 20), OS_FS_ERR_PATH_TOO_LONG);
    for (int i = 1; i < OS_MAX_FILE_SYSTEMS; i++)
    {
        snprintf(device, sizeof device, "/more%d", i);
        CHECK_INT(make(NULL, device, "RAM", 512, 20), OS_SUCCESS);
    }
    CHECK_INT(make(NULL, "/last", "RAM", 512, 20), OS_FS_ERR_DEVICE_NOT_FREE);
}
TEST(OS_mkfs__makes_a_volume_ready_to_mount) { check_make(OS_mkfs); }
TEST(OS_initfs__takes_over_a_volume_ready_to_mount) { check_make(OS_initfs); }

TEST(OS_FileSys_Initialize__a_volume_with_memory_or_a_ram_name_is_volatile)
{
    static char memory[@{1024|2048}@];
    bool        format = @{true|false}@;
    osal_up();
    CHECK_INT(OS_FileSys_Initialize(memory, "/a", "DISK", 512, @{2|4}@, format), OS_SUCCESS);
    CHECK_INT(volume("/a")->fstype, OS_FILESYS_TYPE_VOLATILE_DISK);
    CHECK(volume("/a")->address == memory);
    CHECK_INT(OS_FileSys_Initialize(NULL, "/b", "@{RAM|RAMDISK}@", 512, 2, format), OS_SUCCESS);
    CHECK_INT(volume("/b")->fstype, OS_FILESYS_TYPE_VOLATILE_DISK);
    CHECK_INT(OS_FileSys_Initialize(NULL, "@{/c|/ram}@", "@{DISK|ram}@", 512, 2, !format), OS_SUCCESS);
    CHECK_INT(volume("@{/c|/ram}@")->fstype, OS_FILESYS_TYPE_UNKNOWN);
}

static bool have(const char *path)
{
    osal_id_t id;
    int32     status = OS_OpenCreate(&id, path, OS_FILE_FLAG_CREATE, OS_READ_WRITE);
    if (status == OS_SUCCESS)
        OS_close(id);
    return status == OS_SUCCESS;
}

TEST(OS_mount__makes_the_volume_usable_under_its_path)
{
    char name[OS_MAX_PATH_LEN + 1];
    osal_up();
    CHECK_INT(OS_mkfs(NULL, "/dv", "RAM-unit-@{m1|m2}@", 512, 20), OS_SUCCESS);
    CHECK(!have("/@{vol|mem}@/x"));
    CHECK_INT(OS_mount("/dv", "/@{vol|mem}@"), OS_SUCCESS);
    CHECK(have("/@{vol|mem}@/x"));
    CHECK_INT(access("/dev/shm/osal:RAM-unit-@{m1|m2}@/x", F_OK), 0);
    CHECK_INT(system("rm -r /dev/shm/osal:RAM-unit-@{m1|m2}@"), 0);
    CHECK_INT(OS_mount("/dv", "/again"), OS_ERR_NAME_NOT_FOUND); /* it is mounted */
    CHECK_INT(OS_mount("/@{none|dvd}@", "/n"), OS_ERR_NAME_NOT_FOUND);
    CHECK_INT(OS_mount(NULL, "/n"), OS_INVALID_POINTER);
    CHECK_INT(OS_mount("/dv", NULL), OS_INVALID_POINTER);
    memset(name, 'n', sizeof name);
    name[sizeof name - 1] = 0;
    CHECK_INT(OS_mount(name, "/n"), OS_FS_ERR_PATH_TOO_LONG);
    CHECK_INT(OS_mount("/dv", name), OS_FS_ERR_PATH_TOO_LONG);
}

TEST(OS_mount__needs_a_place_on_the_host)
{
    osal_up();
    CHECK_INT(OS_mkfs(NULL, "/dv", "@{DISK|HD}@", 512, 20), OS_SUCCESS); /* a disk of unknown type has none */
    CHECK_INT(OS_mount("/dv", "/@{v|w}@"), OS_ERR_NAME_NOT_FOUND);
    CHECK_INT(volume("/dv")->flags, OS_FILESYS_FLAG_IS_READY);
}

TEST(OS_unmount__ends_access_until_mounted_again)
{
    osal_id_t id;
    char      name[OS_MAX_PATH_LEN + 1];
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&id, "./d", "/@{fix|map}@"), OS_SUCCESS);
    CHECK(have("/@{fix|map}@/x"));
    CHECK_INT(OS_unmount("/@{fix|map}@"), OS_SUCCESS);
    CHECK(!have("/@{fix|map}@/x"));
    CHECK_INT(OS_unmount("/@{fix|map}@"), OS_ERR_NAME_NOT_FOUND);
    CHECK_INT(OS_mount("/@{fix|map}@", "/@{two|new}@"), OS_SUCCESS);
    CHECK(have("/@{two|new}@/x"));
    CHECK_INT(OS_unmount(NULL), OS_INVALID_POINTER);
    memset(name, '/', sizeof name);
    name[sizeof name - 1] = 0;
    CHECK_INT(OS_unmount(name), OS_FS_ERR_PATH_TOO_LONG);
}

TEST(OS_unmount__refuses_a_volume_that_is_half_mounted)
{
    osal_id_t id;
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&id, "./d", "/@{h|k}@"), OS_SUCCESS);
    first_volume()->flags &= ~OS_FILESYS_FLAG_IS_@{MOUNTED_SYSTEM|READY}@;
    CHECK_INT(OS_unmount("/@{h|k}@"), OS_ERR_NAME_NOT_FOUND);
}

TEST(OS_rmfs__forgets_the_volume)
{
    char name[OS_MAX_PATH_LEN + 1];
    osal_up();
    CHECK_INT(OS_mkfs(NULL, "/@{old|dv}@", "RAM", 512, 20), OS_SUCCESS);
    CHECK_INT(OS_rmfs("/@{old|dv}@"), OS_SUCCESS);
    CHECK_INT(objects(OS_OBJECT_TYPE_OS_FILESYS), 0);
    CHECK_INT(OS_rmfs("/@{old|dv}@"), OS_ERR_NAME_NOT_FOUND);
    for (int i = 0; i <= OS_MAX_FILE_SYSTEMS; i++) /* its place is free again */
    {
        CHECK_INT(OS_mkfs(NULL, "/@{old|dv}@", "RAM", 512, 20), OS_SUCCESS);
        CHECK_INT(OS_rmfs("/@{old|dv}@"), OS_SUCCESS);
    }
    CHECK_INT(OS_rmfs(NULL), OS_INVALID_POINTER);
    memset(name, 'r', sizeof name);
    name[sizeof name - 1] = 0;
    CHECK_INT(OS_rmfs(name), OS_FS_ERR_PATH_TOO_LONG);
}

TEST(OS_FileSysStatVolume__reports_a_mounted_volume)
{
    osal_id_t    id;
    OS_statvfs_t got = { 0 };
    char         name[OS_MAX_PATH_LEN + 1];
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&id, ".", "/@{s|t}@"), OS_SUCCESS);
    CHECK_INT(OS_FileSysStatVolume("/@{s|t}@", &got), OS_SUCCESS);
    CHECK(got.block_size > 0 && got.total_blocks >= got.blocks_free && got.total_blocks > 0);
    CHECK_INT(OS_FileSysStatVolume("/@{other|st}@", &got), OS_ERR_NAME_NOT_FOUND);
    CHECK_INT(OS_FileSysStatVolume(NULL, &got), OS_INVALID_POINTER);
    CHECK_INT(OS_FileSysStatVolume("/@{s|t}@", NULL), OS_INVALID_POINTER);
    memset(name, 's', sizeof name);
    name[sizeof name - 1] = 0;
    CHECK_INT(OS_FileSysStatVolume(name, &got), OS_FS_ERR_PATH_TOO_LONG);
}

TEST(OS_FileSysFilterFree__matches_unused_records)
{
    OS_common_record_t record = { .active_id = OS_ObjectIdFromInteger(@{0xC0001|0xC0009}@) };
    CHECK(!OS_FileSysFilterFree(NULL, NULL, &record));
    record.active_id = OS_OBJECT_ID_UNDEFINED;
    CHECK(OS_FileSysFilterFree(NULL, NULL, &record));
}

TEST(OS_FileSys_FindVirtMountPoint__matches_whole_directories_of_mounted_volumes)
{
    OS_object_token_t             token = { .obj_type = OS_OBJECT_TYPE_OS_FILESYS, .obj_idx = @{2|5}@ };
    OS_common_record_t            unused = { 0 };
    OS_filesys_internal_record_t *r = &OS_filesys_table[@{2|5}@];
    r->flags = OS_FILESYS_FLAG_IS_MOUNTED_VIRTUAL;
    strcpy(r->virtual_mountpt, "/@{data|log}@");
    CHECK(OS_FileSys_FindVirtMountPoint("/@{data|log}@", &token, &unused));
    CHECK(OS_FileSys_FindVirtMountPoint("/@{data|log}@/a/b", &token, &unused));
    CHECK(!OS_FileSys_FindVirtMountPoint("/@{database|logs}@", &token, &unused));
    CHECK(!OS_FileSys_FindVirtMountPoint("/@{dat|lo}@", &token, &unused));
    r->flags = OS_FILESYS_FLAG_IS_MOUNTED_SYSTEM | OS_FILESYS_FLAG_IS_READY;
    CHECK(!OS_FileSys_FindVirtMountPoint("/@{data|log}@", &token, &unused));
    r->flags = OS_FILESYS_FLAG_IS_MOUNTED_VIRTUAL, r->virtual_mountpt[0] = 0;
    CHECK(!OS_FileSys_FindVirtMountPoint("/@{data|log}@", &token, &unused));
    memset(r->virtual_mountpt, '/', sizeof r->virtual_mountpt); /* not terminated */
    CHECK(!OS_FileSys_FindVirtMountPoint("/@{data|log}@", &token, &unused));
}

TEST(OS_TranslatePath__replaces_the_mount_point)
{
    osal_id_t id;
    char      host[OS_MAX_LOCAL_PATH_LEN];
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&id, "./@{in|here}@", "/@{a|b}@"), OS_SUCCESS);
    CHECK_INT(OS_FileSysAddFixedMap(&id, "./long", "/@{ab|bc}@"), OS_SUCCESS);
    CHECK_INT(OS_TranslatePath("/@{a|b}@/f", host), OS_SUCCESS);
    CHECK_STR(host, "./@{in|here}@/f");
    CHECK_INT(OS_TranslatePath("/@{ab|bc}@/s/t.dat", host), OS_SUCCESS);
    CHECK_STR(host, "./long/s/t.dat");
    CHECK_INT(OS_TranslatePath("/@{a|b}@", host), OS_SUCCESS);
    CHECK_STR(host, "./@{in|here}@");
}

TEST(OS_TranslatePath__refuses_paths_it_cannot_map)
{
    osal_id_t id;
    char      host[OS_MAX_LOCAL_PATH_LEN], path[OS_MAX_PATH_LEN + 8] = "/a/";
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&id, ".", "/a"), OS_SUCCESS);
    CHECK_INT(OS_TranslatePath(NULL, host), OS_INVALID_POINTER);
    CHECK_INT(OS_TranslatePath("/a/f", NULL), OS_INVALID_POINTER);
    CHECK_INT(OS_TranslatePath("@{plain|file.txt}@", host), OS_FS_ERR_PATH_INVALID);
    CHECK_INT(OS_TranslatePath("@{a/f|./a/f}@", host), OS_FS_ERR_PATH_INVALID);
    CHECK_INT(OS_TranslatePath("/a/@{../etc/x|b/../c}@", host), OS_FS_ERR_PATH_INVALID);
    CHECK_INT(OS_TranslatePath("/@{b|A}@/f", host), OS_FS_ERR_PATH_INVALID);
    memset(path + 3, 'n', OS_MAX_FILE_NAME); /* one character too many for a file name */
    CHECK_INT(OS_TranslatePath(path, host), OS_FS_ERR_NAME_TOO_LONG);
    path[2 + OS_MAX_FILE_NAME] = 0;
    CHECK_INT(OS_TranslatePath(path, host), OS_SUCCESS);
    memset(path + 2, '/', sizeof path - 3);
    CHECK_INT(OS_TranslatePath(path, host), OS_FS_ERR_PATH_TOO_LONG);
}

TEST(OS_TranslatePath__needs_a_mounted_volume_and_room_for_the_result)
{
    osal_id_t id;
    char      host[OS_MAX_LOCAL_PATH_LEN], path[OS_MAX_PATH_LEN] = "/@{m|n}@";
    osal_up();
    CHECK_INT(OS_FileSysAddFixedMap(&id, ".", "/@{m|n}@"), OS_SUCCESS);
    memset(first_volume()->system_mountpt, 'x', OS_MAX_LOCAL_PATH_LEN - @{20|30}@);
    first_volume()->system_mountpt[OS_MAX_LOCAL_PATH_LEN - @{20|30}@] = 0;
    strcat(path, "/123456789");
    CHECK_INT(OS_TranslatePath(path, host), OS_SUCCESS);
    CHECK_INT(strlen(host), OS_MAX_LOCAL_PATH_LEN - @{10|20}@);
    memset(path + 3, 'f', @{18|28}@); /* the longest that fits */
    path[@{21|31}@] = 0;
    CHECK_INT(OS_TranslatePath(path, host), OS_@{SUCCESS|FS_ERR_NAME_TOO_LONG}@);
    path[@{12|22}@] = '/';
    CHECK_INT(OS_TranslatePath(path, host), OS_SUCCESS);
    CHECK_INT(strlen(host), OS_MAX_LOCAL_PATH_LEN - 1);
    strcat(path, "f"); /* and one more */
    CHECK_INT(OS_TranslatePath(path, host), OS_FS_ERR_PATH_TOO_LONG);
    first_volume()->flags &= ~OS_FILESYS_FLAG_IS_MOUNTED_SYSTEM;
    CHECK_INT(OS_TranslatePath("/@{m|n}@/f", host), OS_ERR_INCORRECT_OBJ_STATE);
}
