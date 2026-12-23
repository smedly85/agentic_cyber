/* Minimal unit-test harness for the cFS functions (no external dependencies). Same runner,
   assertions and conventions as coreutils/ and 5g/, plus helpers that bring up the layers of
   cFS a function needs: the tests run against the real OSAL, PSP and cFE, not stubs.

   Conventions (see README.md):
   - A test file is named test_<source file>.c and includes that .c file first, so its static
     functions are reachable; unit.py links it with every other object of the built program.
     A function the test file defines itself replaces the program's.
   - Include "unit.h" (or "es.h") after the source file.
   - TEST_XFAIL(name, reason) states the correct behaviour where cFS itself has a bug. Its result
     is only reported: neither a tree with the bug nor one without it fails.
   - A test is named <function>__<behaviour>. It runs in its own process and its own empty
     directory, so global state, aborts and crashes cannot leak between tests. */

#ifndef FSW_UNIT_H
#define FSW_UNIT_H

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifndef MAP_ANONYMOUS /* some of cFS asks for plain POSIX */
#define MAP_ANONYMOUS 0x20
#endif

#include "osapi.h"
#include "cfe_psp.h"

#ifdef UNIT_COVERAGE
extern void __gcov_dump(void);
#define UNIT_EXIT(code) (__gcov_dump(), _exit(code))
#else
#define UNIT_EXIT(code) _exit(code)
#endif

typedef void (*unit_fn)(void);
struct unit_test { const char *name; unit_fn fn; const char *bug; };
#define UNIT_MAX_TESTS 512
static struct unit_test unit_tests[UNIT_MAX_TESTS];
static int unit_count;

#define TEST(name) UNIT_DEFINE(name, NULL)
#define TEST_XFAIL(name, reason) UNIT_DEFINE(name, reason)
#define UNIT_DEFINE(name, reason)                                            \
    static void unit_test_##name(void);                                      \
    __attribute__((constructor)) static void unit_reg_##name(void)           \
    { unit_tests[unit_count++] = (struct unit_test) { #name, unit_test_##name, reason }; } \
    static void unit_test_##name(void)

/* ---- assertions: report and exit the test's process ---- */

#define UNIT_FAIL(...)                                                       \
    do { fprintf(stderr, "%s:%d: ", strrchr("/" __FILE__, '/') + 1, __LINE__); \
         fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); UNIT_EXIT(1); } while (0)
#define CHECK(cond) do { if (!(cond)) UNIT_FAIL("CHECK failed: %s", #cond); } while (0)
#define CHECK_INT(actual, expected)                                          \
    do { long long a_ = (long long)(actual), e_ = (long long)(expected);     \
         if (a_ != e_) UNIT_FAIL("%s == %lld, expected %lld", #actual, a_, e_); } while (0)
#define CHECK_STR(actual, expected)                                          \
    do { const char *a_ = (actual), *e_ = (expected);                        \
         if (!a_ || strcmp(a_, e_) != 0)                                     \
             UNIT_FAIL("%s == \"%s\", expected \"%s\"", #actual, a_ ? a_ : "(null)", e_); } while (0)
#define CHECK_HAS(text, part)                                                \
    do { const char *t_ = (text), *p_ = (part);                              \
         if (!strstr(t_, p_)) UNIT_FAIL("%s lacks \"%s\": %.300s", #text, p_, t_); } while (0)
#define CHECK_LACKS(text, part)                                              \
    do { const char *t_ = (text), *p_ = (part);                              \
         if (strstr(t_, p_)) UNIT_FAIL("%s has \"%s\"", #text, p_); } while (0)
#define CHECK_ZERO(object)                                                   \
    do { const unsigned char *b_ = (const void *)&(object);                  \
         for (size_t i_ = 0; i_ < sizeof(object); i_++)                      \
             if (b_[i_]) UNIT_FAIL("%s: byte %zu is not zero", #object, i_); } while (0)

/* ---- processes ---- */

/* Remove the shared memory and message queues a dead process left; both are limited per user. */
static void unit_clean(pid_t pid)
{
    char line[512], prefix[32];
    FILE *f = fopen("/proc/sysvipc/shm", "r");
    while (f && fgets(line, sizeof line, f))
    {
        int id, cpid;
        if (sscanf(line, "%*s %d %*s %*s %d", &id, &cpid) == 2 && cpid == pid)
            shmctl(id, IPC_RMID, NULL);
    }
    if (f)
        fclose(f);
    int n = snprintf(prefix, sizeof prefix, "%d.", (int)pid);
    DIR *d = opendir("/dev/mqueue");
    for (struct dirent *e; d && (e = readdir(d));)
        if (strncmp(e->d_name, prefix, n) == 0)
            unlinkat(dirfd(d), e->d_name, 0);
    if (d)
        closedir(d);
}

#define CHECK_EXITS(stmt, code)                                              \
    do { UNIT_RUN_CHILD(stmt, w_);                                           \
         if (!WIFEXITED(w_) || WEXITSTATUS(w_) != (code))                    \
             UNIT_FAIL("%s: expected exit status %d, wait status %#x", #stmt, code, w_); } while (0)

static double unit_seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* Wait for PID, killing it after LIMIT seconds. The limit is kept here, not with alarm() in the
   child: OSAL blocks signals, and a deadlocked test must not hang the suite. */
static int unit_wait(pid_t pid, double limit)
{
    int w;
    for (double end = unit_seconds() + limit; waitpid(pid, &w, WNOHANG) == 0; usleep(1000))
        if (unit_seconds() > end)
        {
            kill(pid, SIGKILL);
            waitpid(pid, &w, 0);
            break;
        }
    unit_clean(pid);
    return w;
}

/* Run STMT in a child process and give its wait status. Bring layers up inside STMT, not before:
   a child has none of the parent's threads, but does inherit the locks they held. */
#define UNIT_RUN_CHILD(stmt, w_)                                             \
    int w_; do { fflush(NULL); pid_t p_ = fork();                            \
         if (p_ == 0) { prctl(PR_SET_PDEATHSIG, SIGKILL); stmt; UNIT_EXIT(0); } \
         w_ = unit_wait(p_, 20); } while (0)
#define CHECK_ABORTS(stmt)                                                   \
    do { UNIT_RUN_CHILD(stmt, w_);                                           \
         if (!WIFSIGNALED(w_) || WTERMSIG(w_) != SIGABRT)                    \
             UNIT_FAIL("%s: expected an abort, wait status %#x", #stmt, w_); } while (0)

/* A test file that defines UNIT_PANICS replaces CFE_PSP_Panic, the PSP's call to stop everything,
   so that CHECK_PANICS can tell with which code STMT stopped. */
#ifdef UNIT_PANICS
static int32 *unit_panic;
__attribute__((constructor)) static void unit_share_panic(void)
{
    unit_panic = mmap(NULL, sizeof *unit_panic, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
}
void CFE_PSP_Panic(int32 code)
{
    *unit_panic = code;
    UNIT_EXIT(99);
}
#define CHECK_PANICS(stmt, code)                                             \
    do { *unit_panic = 0; UNIT_RUN_CHILD(stmt, w_);                          \
         if (!WIFEXITED(w_) || WEXITSTATUS(w_) != 99)                        \
             UNIT_FAIL("%s: expected a panic, wait status %#x", #stmt, w_);  \
         CHECK_INT(*unit_panic, code); } while (0)
#endif

/* Let a test change the constant at AT, such as an entry of the program's configuration. */
static void *writable(const void *at)
{
    uintptr_t page = sysconf(_SC_PAGESIZE), start = (uintptr_t)at / page * page;
    CHECK_INT(mprotect((void *)start, 2 * page, PROT_READ | PROT_WRITE), 0);
    return (void *)at;
}

/* No more memory for this process: later mappings, thread stacks included, fail. */
static void no_more_memory(void)
{
    long pages = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    CHECK(f && fscanf(f, "%ld", &pages) == 1 && fclose(f) == 0);
    struct rlimit limit = { pages * sysconf(_SC_PAGESIZE) + 65536, RLIM_INFINITY };
    CHECK_INT(setrlimit(RLIMIT_AS, &limit), 0);
}

/* ---- captured standard output (where the OSAL console, printf and OS_DEBUG write) ---- */

static void capture(void)
{
    fflush(stdout);
    int fd = open("stdout.txt", O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0600);
    CHECK(fd >= 0 && dup2(fd, 1) == 1);
}

static char *captured(void)
{
    static char text[1 << 16];
    fflush(stdout);
    int fd = open("stdout.txt", O_RDONLY);
    ssize_t n = read(fd, text, sizeof text - 1);
    close(fd);
    text[n > 0 ? n : 0] = 0;
    return text;
}

/* The OSAL console is written by its own thread: wait until PART has been printed. */
static char *captured_with(const char *part)
{
    for (double end = unit_seconds() + 5; !strstr(captured(), part) && unit_seconds() < end;)
        usleep(2000);
    return captured();
}

/* ---- layers ---- */

/* The OS abstraction layer, as the PSP starts it. */
static void osal_up(void)
{
    void OS_BSP_Initialize(void);
    OS_BSP_Initialize();
    CHECK_INT(OS_API_Init(), OS_SUCCESS);
}

/* OSAL, the reserved memory of a power-on reset, and /cf mapped to ./cf. */
static void psp_up(void)
{
    void CFE_PSP_SetupReservedMemoryMap(void);
    int32 CFE_PSP_InitProcessorReservedMemory(uint32);
    osal_id_t id;
    osal_up();
    CFE_PSP_SetupReservedMemoryMap();
    CHECK_INT(CFE_PSP_InitProcessorReservedMemory(CFE_PSP_RST_TYPE_POWERON), CFE_PSP_SUCCESS);
    CHECK_INT(OS_FileSysAddFixedMap(&id, "./cf", "/cf"), OS_SUCCESS);
}

static void unit_count_object(osal_id_t id, void *arg) { (void)id; ++*(int *)arg; }

/* How many OSAL objects of TYPE exist. */
static int objects(osal_objtype_t type)
{
    int n = 0;
    OS_ForEachObjectOfType(type, OS_OBJECT_CREATOR_ANY, unit_count_object, &n);
    return n;
}

__attribute__((constructor)) static void unit_use(void)
{
    (void)captured_with; (void)psp_up; (void)objects; (void)capture; (void)no_more_memory; (void)writable;
}

/* ---- runner ---- */

/* A lock: an OSAL mutex, or the functions that take and give it. */
struct unit_lock { osal_id_t mutex; void (*take)(void), (*give)(void); volatile int held, released; };
static void *unit_hold(void *arg)
{
    struct unit_lock *l = arg;
    l->take ? l->take() : (void)OS_MutSemTake(l->mutex);
    l->held = 1;
    usleep(30000);
    l->released = 1;
    l->give ? l->give() : (void)OS_MutSemGive(l->mutex);
    return NULL;
}
static bool unit_holds(struct unit_lock *l, pthread_t *thread)
{
    l->held = l->released = 0;
    pthread_create(thread, NULL, unit_hold, l);
    for (int i = 0; i < 5000 && !l->held; i++)
        usleep(1000);
    return l->held;
}
/* STMT must wait for the lock while another thread has it, and not keep it. */
#define CHECK_WAITS_FOR(lock, ...)                                           \
    do { struct unit_lock l_ = lock; pthread_t h_;                           \
         CHECK(unit_holds(&l_, &h_)); __VA_ARGS__;                           \
         if (!l_.released) UNIT_FAIL("%s: did not wait for the lock", #__VA_ARGS__); \
         pthread_join(h_, NULL);                                             \
         if (!unit_holds(&l_, &h_)) UNIT_FAIL("%s: kept the lock", #__VA_ARGS__); \
         pthread_join(h_, NULL); } while (0)
#define UNIT_MUTEX(id) ((struct unit_lock) { .mutex = (id) })
#define UNIT_LOCK(t_, g_) ((struct unit_lock) { .take = (t_), .give = (g_) })
#define CHECK_WAITS(id, ...) CHECK_WAITS_FOR(UNIT_MUTEX(id), __VA_ARGS__)

static void (*unit_after)(void); /* checked at the end of every test */

int main(int argc, char **argv)
{
    char base[] = "/tmp/fsw-unit-XXXXXX";
    int failed = 0, ran = 0;
    if (!mkdtemp(base) || chdir(base) != 0)
        return 2;
    for (int i = 0; i < unit_count; i++)
    {
        const struct unit_test *t = &unit_tests[i];
        if (argc > 1 && !strstr(t->name, argv[1]))
            continue;
        ran++;
        fflush(NULL);
        pid_t pid = fork();
        if (pid == 0)
        {
            if (mkdir(t->name, 0700) != 0 || chdir(t->name) != 0)
                UNIT_EXIT(2);
            prctl(PR_SET_PDEATHSIG, SIGKILL);
            t->fn();
            if (unit_after)
                unit_after();
            fflush(NULL);
            UNIT_EXIT(0);
        }
        int w = unit_wait(pid, t->bug ? 3 : 60);
        fprintf(stderr, "\nEND %s\n", t->name);
        if (t->bug)
            printf("\n%s %s (%s)\n", w == 0 ? "XPASS" : "XFAIL", t->name, t->bug);
        else if (w == 0)
            printf("\nPASS %s\n", t->name);
        else
            printf("\nFAIL %s (%s %d)\n", t->name, WIFEXITED(w) ? "exit" : "signal", WIFEXITED(w) ? WEXITSTATUS(w) : WTERMSIG(w)), failed++;
        fflush(stdout);
    }
    printf("\nRAN %d\n", ran);
    char cmd[128];
    snprintf(cmd, sizeof cmd, "rm -rf %s", base);
    if (chdir("/") != 0 || system(cmd) != 0)
        return 2;
    return failed != 0;
}

#endif
