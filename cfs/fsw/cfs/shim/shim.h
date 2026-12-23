/*
 * The layers below the message path, for a single-threaded program: the OSAL, ES, EVS, FS,
 * TIME, PSP and configuration calls that the vendored cFE files make. A call returns the
 * status the real layer documents for the same situation. Events are dropped until the
 * events checkpoint links the real EVS.
 */
#ifndef FSW_SHIM_H
#define FSW_SHIM_H

#include "cfe.h"

/* The application on whose behalf the cFE is called; it is registered on first use. */
void Shim_SetApp(const char *Name);
const char *Shim_GetApp(void);

/* What CFE_TIME_GetTime returns from now on (0 at start). */
void Shim_SetTime(uint32 Seconds, uint32 Subseconds);

/* Receives each block of records a file-writing command produces, instead of a file. */
typedef void (*Shim_FileSink_t)(uint32 SubType, const void *Data, size_t Size);
void Shim_SetFileSink(Shim_FileSink_t Sink);

#endif
