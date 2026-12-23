#include "psp/fsw/pc-linux/src/cfe_psp_exception.c"
#include "cfe_psp_memory.h"
#include "unit.h"

TEST(CFE_PSP_AttachExceptions__handles_interrupt_and_terminate)
{
    struct sigaction before, after;
    psp_up();
    sigaction(@{SIGINT|SIGTERM}@, NULL, &before);
    CHECK(before.sa_handler == SIG_DFL);
    CFE_PSP_AttachExceptions();
    sigaction(SIGINT, NULL, &after);
    CHECK((after.sa_flags & SA_SIGINFO) && after.sa_sigaction != NULL);
    sigaction(SIGTERM, NULL, &after);
    CHECK((after.sa_flags & SA_SIGINFO) && after.sa_sigaction != NULL);
    CHECK(sigismember(&after.sa_mask, @{SIGALRM|SIGUSR2}@)); /* nothing else comes in between but another exception */
    CHECK(!sigismember(&after.sa_mask, SIGILL) && !sigismember(&after.sa_mask, SIGFPE) && !sigismember(&after.sa_mask, SIGBUS) && !sigismember(&after.sa_mask, SIGSEGV));
}

TEST(CFE_PSP_AttachExceptions__discards_older_exceptions)
{
    psp_up();
    CFE_PSP_ReservedMemoryMap.ExceptionStoragePtr->NumWritten = @{3|2}@;
    CHECK_INT(CFE_PSP_Exception_GetCount(), @{3|2}@);
    CFE_PSP_AttachExceptions();
    CHECK_INT(CFE_PSP_Exception_GetCount(), 0);
}

TEST(CFE_PSP_AttachSigHandler__suspends_only_for_synchronous_exceptions)
{
    struct sigaction act;
    sigemptyset(&CFE_PSP_AsyncMask);
    sigaddset(&CFE_PSP_AsyncMask, @{SIGINT|SIGTERM}@);
    CFE_PSP_AttachSigHandler(@{SIGINT|SIGTERM}@);
    sigaction(@{SIGINT|SIGTERM}@, NULL, &act);
    CHECK(act.sa_sigaction == CFE_PSP_ExceptionSigHandler);
    CHECK((act.sa_flags & SA_SIGINFO) && sigismember(&act.sa_mask, @{SIGINT|SIGTERM}@));
    CFE_PSP_AttachSigHandler(@{SIGFPE|SIGBUS}@);
    sigaction(@{SIGFPE|SIGBUS}@, NULL, &act);
    CHECK(act.sa_sigaction == CFE_PSP_ExceptionSigHandlerSuspend);
    CHECK(sigismember(&act.sa_mask, @{SIGFPE|SIGBUS}@) && sigismember(&act.sa_mask, @{SIGINT|SIGTERM}@));
}

TEST(CFE_PSP_SetDefaultExceptionEnvironment__catches_arithmetic_errors_only)
{
    struct sigaction now;
    signal(SIGFPE, SIG_DFL);
    CFE_PSP_SetDefaultExceptionEnvironment();
    sigaction(SIGFPE, NULL, &now);
    CHECK(now.sa_handler != SIG_DFL && now.sa_handler != SIG_IGN);
    CHECK((now.sa_flags & SA_SIGINFO) != 0);
    sigaction(@{SIGSEGV|SIGBUS}@, NULL, &now); /* these still end the program */
    CHECK(now.sa_handler == SIG_DFL);
}

static const char *summary(int sig, int code, size_t size)
{
    static char                 text[64];
    CFE_PSP_Exception_LogData_t log;
    memset(&log, 0, sizeof log);
    memset(text, '#', sizeof text - 1);
    log.context_info.si.si_signo = sig;
    log.context_info.si.si_code  = code;
    log.context_info.si.si_addr  = (void *)@{0x1234abcd|0x7f00}@;
    CHECK_INT(CFE_PSP_ExceptionGetSummary_Impl(&log, text, size), CFE_PSP_SUCCESS);
    return text;
}

TEST(CFE_PSP_ExceptionGetSummary_Impl__names_the_arithmetic_error)
{
#define AT " at ip 0x@{1234abcd|7f00}@"
    CHECK_STR(summary(SIGFPE, FPE_INTDIV, 64), "Integer divide by zero" AT);
    CHECK_STR(summary(SIGFPE, FPE_INTOVF, 64), "Integer overflow" AT);
    CHECK_STR(summary(SIGFPE, FPE_FLTDIV, 64), "Floating-point divide by zero" AT);
    CHECK_STR(summary(SIGFPE, FPE_FLTOVF, 64), "Floating-point overflow" AT);
    CHECK_STR(summary(SIGFPE, FPE_FLTUND, 64), "Floating-point underflow" AT);
    CHECK_STR(summary(SIGFPE, FPE_FLTRES, 64), "Floating-point inexact result" AT);
    CHECK_STR(summary(SIGFPE, FPE_FLTINV, 64), "Invalid floating-point operation" AT);
    CHECK_STR(summary(SIGFPE, FPE_FLTSUB, 64), "Subscript out of range" AT);
    CHECK_STR(summary(SIGFPE, @{0|99}@, 64), "Unknown SIGFPE" AT);
}

TEST(CFE_PSP_ExceptionGetSummary_Impl__names_other_signals_and_keeps_to_the_buffer)
{
    CHECK_STR(summary(SIGINT, 0, 64), "Caught SIGINT");
    CHECK_STR(summary(@{SIGSEGV|SIGILL}@, 0, 64), "Caught Signal @{11|4}@");
    CHECK_STR(summary(SIGINT, 0, @{8|11}@), "@{Caught |Caught SIG}@");
}
