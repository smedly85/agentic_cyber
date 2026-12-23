#include "osal/src/os/posix/src/os-impl-filesys.c"
#include "unit.h"

static OS_object_token_t             token = { .obj_type = OS_OBJECT_TYPE_OS_FILESYS, .obj_idx = 1 };
static OS_filesys_internal_record_t *record(uint8 type, const char *mount)
{
    OS_filesys_internal_record_t *r = &OS_filesys_table[1];
    memset(r, 0, sizeof *r);
    r->fstype = type;
    snprintf(r->system_mountpt, sizeof r->system_mountpt, "%s", mount);
    return r;
}

TEST(OS_FileSysMountVolume_Impl__creates_the_mount_point)
{
    struct stat s;
    record(OS_FILESYS_TYPE_FS_BASED, "mnt");
    CHECK_INT(OS_FileSysMountVolume_Impl(&token), OS_SUCCESS);
    CHECK(stat("mnt", &s) == 0 && S_ISDIR(s.st_mode));
    CHECK_INT(OS_FileSysMountVolume_Impl(&token), OS_SUCCESS); /* it may exist */
}

TEST(OS_FileSysMountVolume_Impl__refuses_a_file_or_an_impossible_path)
{
    close(open("file", O_CREAT | O_WRONLY, 0600));
    record(OS_FILESYS_TYPE_FS_BASED, "file");
    CHECK_INT(OS_FileSysMountVolume_Impl(&token), OS_FS_ERR_DRIVE_NOT_CREATED);
    record(OS_FILESYS_TYPE_FS_BASED, "no/such/parent");
    CHECK_INT(OS_FileSysMountVolume_Impl(&token), OS_FS_ERR_DRIVE_NOT_CREATED);
}

TEST(OS_FileSysMountVolume_Impl__cannot_mount_a_real_disk)
{
    record(OS_FILESYS_TYPE_NORMAL_DISK, ".");
    CHECK_INT(OS_FileSysMountVolume_Impl(&token), OS_ERR_NOT_IMPLEMENTED);
}

TEST(OS_FileSysStartVolume_Impl__puts_a_ram_disk_in_shared_memory)
{
    OS_filesys_internal_record_t *r = record(OS_FILESYS_TYPE_VOLATILE_DISK, "");
    strcpy(r->volume_name, "RAM7");
    CHECK_INT(OS_FileSysStartVolume_Impl(&token), OS_SUCCESS);
    CHECK_STR(r->system_mountpt, "/dev/shm/osal:RAM7");
}

TEST(OS_FileSysStartVolume_Impl__recognizes_a_device_file)
{
    OS_filesys_internal_record_t *r = record(OS_FILESYS_TYPE_UNKNOWN, "");
    strcpy(r->device_name, "/dev/sda1");
    CHECK_INT(OS_FileSysStartVolume_Impl(&token), OS_SUCCESS);
    CHECK_INT(r->fstype, OS_FILESYS_TYPE_NORMAL_DISK);
}

TEST(OS_FileSysStartVolume_Impl__leaves_a_mapped_directory_alone)
{
    OS_filesys_internal_record_t *r = record(OS_FILESYS_TYPE_FS_BASED, "./x");
    CHECK_INT(OS_FileSysStartVolume_Impl(&token), OS_SUCCESS);
    CHECK_STR(r->system_mountpt, "./x");
    CHECK_INT(r->fstype, OS_FILESYS_TYPE_FS_BASED);
}

TEST(OS_FileSysStartVolume_Impl__leaves_other_devices_unknown)
{
    OS_filesys_internal_record_t *r = record(OS_FILESYS_TYPE_UNKNOWN, "");
    strcpy(r->device_name, "ramdev0");
    CHECK_INT(OS_FileSysStartVolume_Impl(&token), OS_SUCCESS);
    CHECK_INT(r->fstype, OS_FILESYS_TYPE_UNKNOWN);
}

TEST(OS_Posix_FileSysAPI_Impl_Init__succeeds) { CHECK_INT(OS_Posix_FileSysAPI_Impl_Init(), OS_SUCCESS); }

TEST(OS_FileSysStatVolume_Impl__reports_the_size_of_the_host_disk)
{
    OS_statvfs_t   got = { 0 };
    struct statvfs host;
    CHECK_INT(statvfs("/proc", &host), 0);
    record(OS_FILESYS_TYPE_FS_BASED, "/proc");
    got.total_blocks = 12345;
    CHECK_INT(OS_FileSysStatVolume_Impl(&token, &got), OS_SUCCESS);
    CHECK_INT(got.block_size, host.f_bsize);
    CHECK_INT(got.total_blocks, host.f_blocks);
    CHECK(got.blocks_free <= got.total_blocks);
    record(OS_FILESYS_TYPE_FS_BASED, "./missing");
    CHECK_INT(OS_FileSysStatVolume_Impl(&token, &got), OS_ERROR);
}

/* On Linux a volume is a directory: these three leave its files alone. */
static void keeps_files(int32 (*operation)(const OS_object_token_t *))
{
    CHECK_INT(mkdir("vol", 0700), 0);
    close(open("vol/f", O_CREAT | O_WRONLY, 0600));
    record(OS_FILESYS_TYPE_VOLATILE_DISK, "./vol");
    CHECK_INT(operation(&token), OS_SUCCESS);
    CHECK_INT(access("vol/f", F_OK), 0);
}
TEST(OS_FileSysFormatVolume_Impl__keeps_the_directory) { keeps_files(OS_FileSysFormatVolume_Impl); }
TEST(OS_FileSysStopVolume_Impl__keeps_the_directory) { keeps_files(OS_FileSysStopVolume_Impl); }
TEST(OS_FileSysUnmountVolume_Impl__keeps_the_directory) { keeps_files(OS_FileSysUnmountVolume_Impl); }
