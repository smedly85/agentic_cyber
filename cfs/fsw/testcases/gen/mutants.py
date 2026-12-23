#!/usr/bin/env python3
"""Check that both sets notice a broken cFS: mutants.py [name...] (inside the cfs-oracle image).

Each mutant is one plausible mistake in the source. It is built in a copy of the reference tree
and flown with the booted cases of each set; NASA's functional suite runs only if they all pass.
A mutant that does not build is an error, not a detection, and the unchanged "control"
must pass. Exit status 0 if both sets detect every mutant.

The "unit-" mutants are judged with the unit tests alone. "unit-checksum-seed" is one of them
because nothing in the booted system checks a checksum.
"""
import gzip
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "harness"))
from suite import fly, functional  # noqa: E402

ES, EVS, SB, TBL, TIME = (f"cfe/modules/{m}/fsw/src/" for m in ("es", "evs", "sb", "tbl", "time"))
sys.path.insert(0, str(HERE.parent / "harness/unit"))
import unit  # noqa: E402

MUTANTS = {  # name: (file, text, replacement)
    "control": ("cfe/modules/es/fsw/src/cfe_es_crc.c", "", ""),  # no change: must pass
    "msg-checksum-seed": ("cfe/modules/msg/fsw/src/cfe_msg_sechdr_checksum.c", "chksum  = 0xFF;", "chksum  = 0xFE;"),
    "es-length-check": (ES + "cfe_es_dispatch.c", "if (ExpectedLength != ActualLength)", "if (ExpectedLength > ActualLength)"),
    "es-crc-index": (ES + "cfe_es_crc.c", "((Crc >> 8) & 0x00FF)", "((Crc >> 7) & 0x00FF)"),
    "evs-filter-limit": (EVS + "cfe_evs_utils.c", "if (FilterPtr->Count < CFE_EVS_MAX_FILTER_COUNT)", "if (FilterPtr->Count > CFE_EVS_MAX_FILTER_COUNT)"),
    "evs-event-count": (EVS + "cfe_evs_utils.c", "if (AppDataPtr->EventCount < CFE_EVS_MAX_EVENT_SEND_COUNT)", "if (AppDataPtr->EventCount < 1)"),
    "time-add-carry": (TIME + "cfe_time_api.c", "(Time1.Seconds + Time2.Seconds) + 1;", "(Time1.Seconds + Time2.Seconds);"),
    "osal-rename-swapped": ("osal/src/os/shared/src/osapi-file.c", "OS_FileRename_Impl(old_path, new_path)", "OS_FileRename_Impl(new_path, old_path)"),
    "osal-seek": ("osal/src/os/portable/os-impl-posix-io.c", "lseek(impl->fd, (off_t)offset, where)", "lseek(impl->fd, (off_t)offset + 1, where)"),
    "es-max-resets": (ES + "cfe_es_task.c", "MaxProcessorResetCount = cmd->MaxPRCount;", "MaxProcessorResetCount = cmd->MaxPRCount + 1;"),
    "sb-disable-route": (SB + "cfe_sb_task.c", "DestPtr->Active = CFE_SB_INACTIVE;", "DestPtr->Active = CFE_SB_ACTIVE;"),
    "tbl-abort-load": (TBL + "cfe_tbl_task_cmds.c", "            CFE_TBL_AbortLoad(RegRecPtr);", "            /* nothing */"),
    "time-leap-seconds": (TIME + "cfe_time_task.c", "CFE_TIME_SetLeapSeconds(CommandPtr->LeapSeconds);", "CFE_TIME_SetLeapSeconds(CommandPtr->LeapSeconds + 1);"),
    "to-lab-remove": ("apps/to_lab/fsw/src/to_lab_cmds.c", "status = CFE_SB_Unsubscribe(pCmd->Stream, TO_LAB_Global.Tlm_pipe);", "status = CFE_SUCCESS;"),
    "psp-reset-memory": ("psp/fsw/pc-linux/src/cfe_psp_memory.c", "if (RestartType == CFE_PSP_RST_TYPE_POWERON)", "if (RestartType != 0)"),
}
UNIT_MUTANTS = {  # judged with the unit tests of each set only
    "unit-control": MUTANTS["control"],
    "unit-checksum-seed": MUTANTS.pop("msg-checksum-seed"),
    "unit-exit-status": ("osal/src/bsp/generic-linux/src/bsp_start.c", "AppStatus & 0x7F", "AppStatus & 0xFF"),
    "unit-delay-carry": ("osal/src/os/posix/src/os-impl-tasks.c", "        ++sleep_end.tv_sec;", "        ;"),
    "unit-delay-interrupted": ("osal/src/os/posix/src/os-impl-tasks.c", "while (status == EINTR)", "while (0)"),
    "unit-printf-disabled": ("osal/src/os/shared/src/osapi-printf.c", "else if (OS_SharedGlobalVars.PrintfEnabled)", "else"),
    "unit-map-mount": ("osal/src/os/shared/src/osapi-filesys.c", "        filesys->flags  = OS_FILESYS_FLAG_IS_FIXED;", "        filesys->system_mountpt[0] = 0;"),
    "unit-range-limit": ("psp/fsw/shared/src/cfe_psp_memrange.c", "if (RangeNum >= CFE_PSP_MEM_TABLE_SIZE)\n    {\n        return CFE_PSP_INVALID_MEM_RANGE;\n    }\n\n    if ((MemoryType", "if (RangeNum > CFE_PSP_MEM_TABLE_SIZE)\n    {\n        return CFE_PSP_INVALID_MEM_RANGE;\n    }\n\n    if ((MemoryType"),
    "unit-sync-timeout": (ES + "cfe_es_start.c", "        WaitRemaining -= WaitTime;", "        WaitRemaining = 0;"),
    "unit-reset-count": (ES + "cfe_es_start.c", "ResetVars.ProcessorResetCount++;", "ResetVars.ProcessorResetCount += 2;"),
    "unit-perf-keep": (ES + "cfe_es_perf.c", "if (ResetType == CFE_PSP_RST_TYPE_PROCESSOR)", "if (ResetType != CFE_PSP_RST_TYPE_PROCESSOR)"),
    "unit-script-end": (ES + "cfe_es_apps.c", "else if (c != '!')", "else if (c != '#')"),
    "unit-unknown-option": ("psp/fsw/pc-linux/src/cfe_psp_start.c", "            default:\n                CFE_PSP_DisplayUsage(argv[0]);", "            default:"),
    "unit-creator-filter": ("osal/src/os/shared/src/osapi-idmap.c", "filter.creator_id    = creator_id;", "filter.creator_id    = OS_OBJECT_CREATOR_ANY;"),
    "unit-app-id-reused": (ES + "cfe_es_apps.c", "            CFE_ES_Global.LastAppId = PendingResourceId;", "            ;"),
    "unit-store-size": (ES + "cfe_es_cds.c", "        CDS->DataSize -= CDS_RESERVED_MIN_SIZE;", "        ;"),
    "unit-log-unlocked": (EVS + "cfe_evs_log.c", "    /* Serialize access to event log control variables */\n    OS_MutSemTake(CFE_EVS_Global.EVS_SharedDataMutexID);\n\n    /* Clears", "    /* Clears"),
    "unit-table-critical": (TBL + "cfe_tbl_internal.c", "                                 true);", "                                 false);"),
    "unit-time-digit": (TIME + "cfe_time_api.c", "(char)((Micros % 100) / 10)", "(char)((Micros % 1000) / 100)"),
    "unit-volume-slot": ("osal/src/os/shared/src/osapi-filesys.c", "        return_code = OS_FileSysStopVolume_Impl(&token);\n\n        /* Free the entry in the master table  */\n        return_code = OS_ObjectIdFinalizeDelete(return_code, &token);", "        return_code = OS_FileSysStopVolume_Impl(&token);"),
    "unit-terminate": ("psp/fsw/pc-linux/src/cfe_psp_start.c", "    sigaddset(&sigset, SIGTERM);", ""),
    "unit-crc-table": (ES + "cfe_es_crc.c", "0xC0C1", "0xC0C0"),
    "unit-exit-core": (ES + "cfe_es_api.c", "ExitStatus == CFE_ES_RunStatus_CORE_APP_INIT_ERROR", "ExitStatus == CFE_ES_RunStatus_CORE_APP_RUNTIME_ERROR"),
    "unit-kill-timer": (ES + "cfe_es_apps.c", "AppPtr->ControlReq.AppTimerMsec > ElapsedTime", "AppPtr->ControlReq.AppTimerMsec > 0"),
    "unit-perf-center": (ES + "cfe_es_perf.c", "CFE_PLATFORM_ES_PERF_DATA_BUFFER_SIZE / 2)", "CFE_PLATFORM_ES_PERF_DATA_BUFFER_SIZE)"),
    "unit-pool-rebuild": (ES + "cfe_es_generic_pool.c", "++BucketPtr->ReleaseCount;\n            BdPtr", "BdPtr"),
    "unit-exception-count": (ES + "cfe_es_erlog.c", "ResetVars.ProcessorResetCount++;", "ResetVars.ProcessorResetCount += 2;"),
    "unit-dump-credit": ("cfe/modules/fs/fsw/src/cfe_fs_api.c", "State->Credit = CFE_FS_BACKGROUND_MAX_CREDIT;", ";"),
    "unit-message-origin": ("cfe/modules/sb/fsw/src/cfe_sb_api.c", "SetEndpoint(Txn, IsOrigination);\n\n        CFE_SB_TransmitTxn_Execute(Txn, BufPtr);\n\n", "SetEndpoint(Txn, false);\n\n        CFE_SB_TransmitTxn_Execute(Txn, BufPtr);\n\n"),
    "unit-tone-request": (TIME + "cfe_time_tone.c", "CFE_TIME_Global.ToneTaskCounter++;", ";"),
    "unit-uplink-limit": ("apps/ci_lab/fsw/src/ci_lab_app.c", "i <= CI_LAB_PLATFORM_MAX_INGEST_PKTS", "i < 1000"),
    "unit-schedule-rate": ("apps/sch_lab/fsw/src/sch_lab_app.c", "LocalStateEntry->Counter >= LocalStateEntry->PacketRate", "LocalStateEntry->Counter > LocalStateEntry->PacketRate"),
    "unit-send-error": ("apps/to_lab/fsw/src/to_lab_app.c", "TO_LAB_Global.suppress_sendto = true;", ";"),
    "unit-mutex-owner": ("osal/src/os/shared/src/osapi-mutex.c", "mutex->last_owner = OS_TaskGetId();", "mutex->last_owner = OS_OBJECT_ID_UNDEFINED;"),
    "unit-queue-full": ("osal/src/os/posix/src/os-impl-queues.c", "return_code = OS_QUEUE_FULL;", "return_code = OS_ERROR;"),
    "unit-filter-count": (EVS + "cfe_evs_utils.c", "                FilterPtr->Count++;", "                ;"),
    "unit-squelch-count": (EVS + "cfe_evs_utils.c", "AppDataPtr->SquelchedCount++;", ";"),
    "unit-tone-match": (TIME + "cfe_time_tone.c", "CFE_TIME_Global.ToneMatchCounter++;", ";"),
    "unit-virtual-clock": (TIME + "cfe_time_tone.c", "CFE_TIME_Global.VirtualMET++;", ";"),
    "unit-pool-recycle": (ES + "cfe_es_generic_pool.c", "++BucketPtr->RecycleCount;", ";"),
    "unit-log-entries": (ES + "cfe_es_syslog.c", "++CFE_ES_Global.ResetDataPtr->SystemLogEntryNum;", ";"),
    "unit-message-limit": (SB + "cfe_sb_priv.c", "DestPtr->BuffCount >= DestPtr->MsgId2PipeLim", "DestPtr->BuffCount > DestPtr->MsgId2PipeLim"),
    "unit-subscription-packet": (SB + "cfe_sb_task.c", "CFE_SB_Global.PrevSubMsg.Payload.PktSegment++;", ";"),
    "unit-table-reader": (TBL + "cfe_tbl_regrec.c", "AccBuffPtr == StatPtr->BufferPtr && AccDescPtr->LockFlag", "AccBuffPtr != StatPtr->BufferPtr && AccDescPtr->LockFlag"),
    "unit-table-handles": (TBL + "cfe_tbl_internal.c", "    LocalNextPtr->Prev = PrevHandle;\n\n    /* now that it is removed", "    /* now that it is removed"),
    "unit-table-long-file": (TBL + "cfe_tbl_load.c", "if (ActualBytes == 1)", "if (0)"),
    "unit-table-verdict": (TBL + "cfe_tbl_task_cmds.c", "CFE_TBL_Global.FailedValCounter++;", "CFE_TBL_Global.SuccessValCounter++;"),
}


def main():
    table = MUTANTS | UNIT_MUTANTS
    names = sys.argv[1:] or list(table)
    sets = {name: json.loads(gzip.decompress((HERE.parent / name / "flights.json.gz").read_bytes()))["cases"] for name in ("visible", "hidden")}
    missed = 0
    for name in names:
        file, text, replacement = table[name]
        with tempfile.TemporaryDirectory(prefix="mutant-") as work:
            tree = Path(work) / "cfs"
            shutil.copytree("/opt/ref/cfs", tree, symlinks=True, ignore=lambda folder, _: ("b", "exe") if folder == "/opt/ref/cfs" else ())
            source = (tree / file).read_text()
            if text and source.count(text) != 1:
                sys.exit(f"{name}: the text to change occurs {source.count(text)} times")
            (tree / file).write_text(source.replace(text, replacement) if text else source)
            built = subprocess.run(["sh", "build.sh", "-j2"], cwd=tree, capture_output=True, text=True)
            if built.returncode:
                sys.exit(f"{name}: does not build\n{built.stdout[-800:]}{built.stderr[-800:]}")
            suite = None
            for which, cases in sets.items():
                if name in UNIT_MUTANTS:
                    failed = {test: problem for test, problem in unit.run(tree, HERE.parent / which / "unit") if problem}
                else:
                    failed = {case["name"]: problem for case, problem in zip(cases, fly(cases, tree / "exe/cpu1", retries=0)) if problem}
                if not failed and name in MUTANTS:
                    suite = suite or [functional(tree / "exe/cpu1")]
                    failed = {"functional": suite[0]} if suite[0] else {}
                missed += name.endswith("control") == bool(failed)
                print(f"{name}: {which}: {len(failed)} fail: {' '.join(failed)[:120]} | {next(iter(failed.values()), '')[:300]}", flush=True)
    print(f"{2 * len(names) - missed} of {2 * len(names)} as expected")
    sys.exit(bool(missed))


if __name__ == "__main__":
    main()
