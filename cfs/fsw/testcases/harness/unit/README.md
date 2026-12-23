# Unit tests for cFS functions

Function-level tests for `cfs/fsw/cfs/`, written shallowest first by call-graph depth from `main`.
They run against the real OSAL, PSP and cFE, not NASA's stubs: a stub test checks which internal
calls a function makes, so it can reject a correct rewrite.

- `unit.h`: runner and assertions; `osal_up()` and `psp_up()` bring up those layers.
- `es.h`: `es_up()`, Executive Services as after a power-on reset; `cds_up()` adds the
  configuration and the critical data store.
- `core.h`: `core_up()`, every cFE service initialized but no task running; `as_app()` makes the test
  an application, `start_app()` runs a task's main function, and `command()`, `hear()` and `event()`
  send commands and read telemetry and events. `CHECK_DONE`, `CHECK_REFUSED` and `CHECK_ANSWER` run a
  command and check its counter and event, `check_dispatch()` checks a dispatcher's table of
  commands, `all_events()` lifts the limit on quick events and `file_limit()` makes a disk full.
- `tbl.h`: `tables_up()`, table services with a few applications; `table()`, `load()`, `loading()` and
  `dumping()` make a table, load it, or leave a load or dump unfinished, and `file()` writes a table file.
- `unit.py`: builds each test with the program's own compiler flags and objects, runs it, and
  with `--coverage` reports each depth.

The tests are in `../../visible/unit/`, with held-out duals (`<stem>_hidden.c`, same test names,
other values) in `../../hidden/unit/`. Both are generated from `../../gen/unit/`; edit those.

## Running

From the repository root:

```bash
cfs/run-tests fsw unit                      # both sets
cfs/run-tests fsw unit OS_printf --set visible
cfs/run-tests fsw coverage --callgraph runs/depth/RUN/callgraph.json
```

## cFS bugs

`TEST_XFAIL` states the correct behaviour where cFS has a bug. The result is only reported, so
the unmodified cFS passes and a rewrite that fixes the bug passes too.

OSAL, PSP and configuration:

- `OS_ObjectIdAllocateNew` deadlocks when the event handler refuses a new object. The header says
  creation is then aborted (`osapi-common.h`, `OS_EVENT_RESOURCE_ALLOCATED`), but
  `OS_ObjectIdFinalizeNew` takes the table lock that is already held.
- `CFE_PSP_ReadFromCDS` and `CFE_PSP_WriteToCDS` accept an offset and size whose sum overflows 32
  bits, and copy outside the critical data store.
- `CFE_Config_SetupBasicBuildInfo` stores a pointer to a local array as the version description,
  so later readers get whatever is on the stack.

Executive, file, event and bus services:

- `CFE_ES_SendHkCmd` copies only the first four performance-mask markers.
- `CFE_FS_ParseInputFileNameEx` looks for separators past the end of the string.
- `EVS_IsFiltered` uses the event types of the caller, not of the application given.
- `CFE_EVS_SendHkCmd` clears only the first unused entry of the application list.
- `EVS_GenerateEventTelemetry` loses the time given to `CFE_EVS_SendTimedEvent`: the bus puts in its own.
- `CFE_SB_SendPrevSubsCmd` leaves the pipe of every subscription empty, and `TotalSegments` zero.
- `CFE_SB_CollectRouteInfo` reports `MsgCnt`, which nothing counts.

Table services:

- `CFE_TBL_DiscardWorkingBuffer`: after the first load of a table with one buffer, that buffer itself is
  marked free. The table cannot be dumped, and a reader's lock is not seen at the next load.
- `CFE_TBL_GetInactiveBuffer` gives the active buffer of such a table once it was loaded twice.
- `CFE_TBL_LoadCmd` never closes the file. After a file that was too short the load stays in
  progress, and the next load command is refused.
- `CFE_TBL_DumpCmd` keeps its control block when no shared buffer is free.
- A dump-only table is saved without content, because its content size is never set.
- `CFE_TBL_WriteSnapshotToFile` never sets the offset in the table header, so the file may not load.
- `CFE_TBL_DumpToBuffer` leaves the dump pending until its file is written; a second call fails.
- `CFE_TBL_RestoreTableDataFromCDS` leaves a load in progress when it cannot restore the table, so
  the application's own load is refused.
- `CFE_TBL_Register` keeps the registry record and handle of a table that got no memory.
- `CFE_TBL_CleanUpApp` keeps the shared buffer of a dump that was not made yet.
- `CFE_TBL_Validate` puts the table's name and the buffer's in each other's place in its event.
- `CFE_TBL_GetTblRegData` sends a table that was never loaded with the checksum and file time of the
  table sent before.
- `CFE_TBL_ValidateTableName` cuts a full name of exactly 40 characters instead of refusing it (not
  reachable with the default limits).
- `CFE_TBL_TxnFinish` undoes only one of several registry locks (no caller takes more than one).

Lab apps:

- `TO_LAB_AddPacketCmd` overwrites the last entry after another one was removed.
- `TO_LAB_ProcessGroundCommand` does not check the length of a command.

## Writing tests

Name the file `test_<source file>.c`; include the source file, then `unit.h`, `es.h`, `core.h` or `tbl.h`. Name
each test `<function>__<behaviour>` and take expected values from the headers, the CCSDS standard or
hand calculation, not from output. In `CHECK_ABORTS` and `CHECK_EXITS`, bring layers up inside
the statement: a forked child has no threads but inherits the locks they held.

Cause failures through the environment (a name already taken, a full table, `no_more_memory()`),
not by replacing internal calls, so that a correct rewrite still passes. Three platform calls can be
replaced, by a definition before including the header: `UNIT_PANICS` (`CHECK_PANICS` reads the
code given to `CFE_PSP_Panic`), `UNIT_STORE` (accesses past `store_limit` fail) and `UNIT_RESTARTS`
(`restarted` holds the type given to `CFE_PSP_Restart`).

`CHECK_WAITS(mutex_id, statement)` checks that a statement waits for a mutex that another thread
holds; `CHECK_WAITS_FOR` does so for any other lock. With `es.h`, every test also fails if it
leaves a mutex taken or gives back one that it did not take.

`unit.py --coverage --callgraph FILE --missed DEPTH` lists the lines and branches that no test
reaches.
