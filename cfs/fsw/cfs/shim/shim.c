#include "shim.h"
#include "cfe_config.h"
#include "cfe_es_core_internal.h"
#include "cfe_fs_core_internal.h"
#include "cfe_sb_module_all.h"

#include <stdlib.h>
#include <string.h>

static void *Checked(void *Ptr)
{
    if (Ptr == NULL)
    {
        abort();
    }
    return Ptr;
}

/* ---------------------------------------------------------------- ES: applications */

static char (*Apps)[OS_MAX_API_NAME];
static uint32 AppCount, Current;

void Shim_SetApp(const char *Name)
{
    for (Current = 0; Current < AppCount; ++Current)
    {
        if (strcmp(Apps[Current], Name) == 0)
        {
            return;
        }
    }
    Apps = Checked(realloc(Apps, (AppCount + 1) * sizeof(*Apps)));
    snprintf(Apps[AppCount++], sizeof(*Apps), "%s", Name);
}

const char *Shim_GetApp(void)
{
    return Apps[Current];
}

/* Application and task N have the IDs base + N + 1; every application is its own main task. */
static bool ToIndex(CFE_ResourceId_t Id, uint32 Base, uint32 *Idx)
{
    *Idx = (uint32)(CFE_ResourceId_ToInteger(Id) - Base - 1);
    return *Idx < AppCount;
}

CFE_Status_t CFE_ES_GetAppID(CFE_ES_AppId_t *AppIdPtr)
{
    *AppIdPtr = CFE_ES_APPID_C(CFE_ResourceId_FromInteger(CFE_ES_APPID_BASE + Current + 1));
    return CFE_SUCCESS;
}

CFE_Status_t CFE_ES_GetTaskID(CFE_ES_TaskId_t *TaskIdPtr)
{
    *TaskIdPtr = CFE_ES_TASKID_C(CFE_ResourceId_FromInteger(CFE_ES_TASKID_BASE + Current + 1));
    return CFE_SUCCESS;
}

CFE_Status_t CFE_ES_GetAppName(char *AppName, CFE_ES_AppId_t AppId, size_t BufferLength)
{
    uint32 Idx;

    if (!ToIndex(CFE_RESOURCEID_UNWRAP(AppId), CFE_ES_APPID_BASE, &Idx))
    {
        AppName[0] = '\0';
        return CFE_ES_ERR_RESOURCEID_NOT_VALID;
    }
    snprintf(AppName, BufferLength, "%s", Apps[Idx]);
    return CFE_SUCCESS;
}

CFE_Status_t CFE_ES_TaskID_ToIndex(CFE_ES_TaskId_t TaskID, uint32 *Idx)
{
    return ToIndex(CFE_RESOURCEID_UNWRAP(TaskID), CFE_ES_TASKID_BASE, Idx) ? CFE_SUCCESS
                                                                            : CFE_ES_ERR_RESOURCEID_NOT_VALID;
}

CFE_Status_t CFE_ES_GetTaskInfo(CFE_ES_TaskInfo_t *TaskInfo, CFE_ES_TaskId_t TaskId)
{
    uint32 Idx;

    if (CFE_ES_TaskID_ToIndex(TaskId, &Idx) != CFE_SUCCESS)
    {
        return CFE_ES_ERR_RESOURCEID_NOT_VALID;
    }
    memset(TaskInfo, 0, sizeof(*TaskInfo));
    snprintf(TaskInfo->AppName, sizeof(TaskInfo->AppName), "%s", Apps[Idx]);
    snprintf(TaskInfo->TaskName, sizeof(TaskInfo->TaskName), "%s", Apps[Idx]);
    return CFE_SUCCESS;
}

void CFE_ES_IncrementTaskCounter(void)
{
}

void CFE_ES_PerfLogAdd(uint32 Marker, uint32 EntryExit)
{
}

CFE_Status_t CFE_ES_WaitForSystemState(uint32 MinSystemState, uint32 TimeOutMilliseconds)
{
    return CFE_SUCCESS;
}

void CFE_ES_ExitApp(uint32 ExitStatus)
{
    abort();
}

CFE_Status_t CFE_ES_WriteToSysLog(const char *SpecStringPtr, ...)
{
    return CFE_SUCCESS;
}

/* ---------------------------------------------------------------- ES: memory pools */

typedef union
{
    size_t           Size;
    CFE_ES_PoolAlign_t Align;
} PoolHeader_t;

CFE_Status_t CFE_ES_PoolCreateEx(CFE_ES_MemHandle_t *PoolID,
                                 void               *MemPtr,
                                 size_t              Size,
                                 uint16              NumBlockSizes,
                                 const size_t       *BlockSizes,
                                 bool                UseMutex)
{
    *PoolID = CFE_ES_MEMHANDLE_C(CFE_ResourceId_FromInteger(CFE_ES_POOLID_BASE + 1));
    return CFE_SUCCESS;
}

int32 CFE_ES_GetPoolBuf(CFE_ES_MemPoolBuf_t *BufPtr, CFE_ES_MemHandle_t Handle, size_t Size)
{
    PoolHeader_t *Header = Checked(calloc(1, sizeof(*Header) + Size));

    Header->Size = Size;
    *BufPtr      = Header + 1;
    return (int32)Size;
}

int32 CFE_ES_PutPoolBuf(CFE_ES_MemHandle_t Handle, CFE_ES_MemPoolBuf_t BufPtr)
{
    PoolHeader_t *Header = (PoolHeader_t *)BufPtr - 1;
    int32         Size   = (int32)Header->Size;

    free(Header);
    return Size;
}

/* ---------------------------------------------------------------- OSAL: one thread, queues in memory */

typedef struct
{
    bool   Used;
    char   Name[OS_MAX_API_NAME];
    uint32 Depth, Count, Head;
    void  *Items[OS_QUEUE_MAX_DEPTH];
} Queue_t;

static Queue_t Queues[OS_MAX_QUEUES];

static Queue_t *QueueOf(osal_id_t Id)
{
    unsigned long Idx = OS_ObjectIdToInteger(Id) - 1;

    return Idx < OS_MAX_QUEUES && Queues[Idx].Used ? &Queues[Idx] : NULL;
}

int32 OS_QueueGetIdByName(osal_id_t *queue_id, const char *queue_name)
{
    uint32 i;

    for (i = 0; i < OS_MAX_QUEUES; ++i)
    {
        if (Queues[i].Used && strcmp(Queues[i].Name, queue_name) == 0)
        {
            *queue_id = OS_ObjectIdFromInteger(i + 1);
            return OS_SUCCESS;
        }
    }
    return OS_ERR_NAME_NOT_FOUND;
}

int32 OS_QueueCreate(osal_id_t        *queue_id,
                     const char       *queue_name,
                     osal_blockcount_t queue_depth,
                     size_t            data_size,
                     uint32            flags)
{
    uint32 i;

    if (queue_name == NULL)
    {
        return OS_INVALID_POINTER;
    }
    if (strlen(queue_name) >= OS_MAX_API_NAME)
    {
        return OS_ERR_NAME_TOO_LONG;
    }
    if (OS_QueueGetIdByName(queue_id, queue_name) == OS_SUCCESS)
    {
        return OS_ERR_NAME_TAKEN;
    }
    for (i = 0; i < OS_MAX_QUEUES && Queues[i].Used; ++i)
    {
    }
    if (i == OS_MAX_QUEUES)
    {
        return OS_ERR_NO_FREE_IDS;
    }
    memset(&Queues[i], 0, sizeof(Queues[i]));
    Queues[i].Used  = true;
    Queues[i].Depth = queue_depth;
    strcpy(Queues[i].Name, queue_name);
    *queue_id = OS_ObjectIdFromInteger(i + 1);
    return OS_SUCCESS;
}

int32 OS_QueueDelete(osal_id_t queue_id)
{
    Queue_t *Queue = QueueOf(queue_id);

    if (Queue == NULL)
    {
        return OS_ERR_INVALID_ID;
    }
    Queue->Used = false;
    return OS_SUCCESS;
}

/* Nothing else runs, so waiting on an empty queue always ends in the timeout. */
int32 OS_QueueGet(osal_id_t queue_id, void *data, size_t size, size_t *size_copied, int32 timeout)
{
    Queue_t *Queue = QueueOf(queue_id);

    *size_copied = 0;
    if (Queue == NULL)
    {
        return OS_ERR_INVALID_ID;
    }
    if (Queue->Count == 0)
    {
        return timeout == OS_CHECK ? OS_QUEUE_EMPTY : OS_QUEUE_TIMEOUT;
    }
    memcpy(data, &Queue->Items[Queue->Head], sizeof(void *));
    Queue->Head = (Queue->Head + 1) % Queue->Depth;
    --Queue->Count;
    *size_copied = sizeof(void *);
    return OS_SUCCESS;
}

int32 OS_QueuePut(osal_id_t queue_id, const void *data, size_t size, uint32 flags)
{
    Queue_t *Queue = QueueOf(queue_id);

    if (Queue == NULL)
    {
        return OS_ERR_INVALID_ID;
    }
    if (Queue->Count == Queue->Depth)
    {
        return OS_QUEUE_FULL;
    }
    memcpy(&Queue->Items[(Queue->Head + Queue->Count++) % Queue->Depth], data, sizeof(void *));
    return OS_SUCCESS;
}

int32 OS_GetResourceName(osal_id_t object_id, char *buffer, size_t buffer_size)
{
    Queue_t *Queue = QueueOf(object_id);

    if (Queue == NULL)
    {
        return OS_ERR_INVALID_ID;
    }
    snprintf(buffer, buffer_size, "%s", Queue->Name);
    return OS_SUCCESS;
}

int32 OS_MutSemCreate(osal_id_t *sem_id, const char *sem_name, uint32 options)
{
    *sem_id = OS_ObjectIdFromInteger(1);
    return OS_SUCCESS;
}

int32 OS_MutSemTake(osal_id_t sem_id)
{
    return OS_SUCCESS;
}

int32 OS_MutSemGive(osal_id_t sem_id)
{
    return OS_SUCCESS;
}

/* ---------------------------------------------------------------- TIME, PSP, EVS, configuration */

static CFE_TIME_SysTime_t Now;

void Shim_SetTime(uint32 Seconds, uint32 Subseconds)
{
    Now.Seconds    = Seconds;
    Now.Subseconds = Subseconds;
}

CFE_TIME_SysTime_t CFE_TIME_GetTime(void)
{
    return Now;
}

void CFE_PSP_GetTime(OS_time_t *LocalTime)
{
    *LocalTime = OS_TimeFromTotalMilliseconds(0);
}

uint32 CFE_PSP_GetProcessorId(void)
{
    return 1;
}

CFE_Status_t CFE_EVS_Register(const void *Filters, uint16 NumEventFilters, uint16 FilterScheme)
{
    return CFE_SUCCESS;
}

CFE_Status_t CFE_EVS_SendEvent(uint16 EventID, CFE_EVS_EventType_Enum_t EventType, const char *Spec, ...)
{
    return CFE_SUCCESS;
}

CFE_Status_t CFE_EVS_SendEventWithAppID(uint16                   EventID,
                                        CFE_EVS_EventType_Enum_t EventType,
                                        CFE_ES_AppId_t           AppID,
                                        const char              *Spec,
                                        ...)
{
    return CFE_SUCCESS;
}

CFE_Config_ArrayValue_t CFE_Config_GetArrayValue(CFE_ConfigId_t ConfigId)
{
    CFE_Config_ArrayValue_t None = {0, NULL};

    return None;
}

void CFE_Config_GetVersionString(char       *Buf,
                                 size_t      Size,
                                 const char *Component,
                                 const char *SrcVersion,
                                 const char *CodeName,
                                 const char *LastOffcRel)
{
    snprintf(Buf, Size, "%s %s", Component, SrcVersion);
}

/* ---------------------------------------------------------------- FS: files go to the sink at once */

static Shim_FileSink_t FileSink;

void Shim_SetFileSink(Shim_FileSink_t Sink)
{
    FileSink = Sink;
}

const char *CFE_FS_GetDefaultMountPoint(CFE_FS_FileCategory_t FileCategory)
{
    return "/ram";
}

const char *CFE_FS_GetDefaultExtension(CFE_FS_FileCategory_t FileCategory)
{
    return ".dat";
}

int32 CFE_FS_ParseInputFileNameEx(char       *OutputBuffer,
                                  const char *InputBuffer,
                                  size_t      OutputBufSize,
                                  size_t      InputBufSize,
                                  const char *DefaultInput,
                                  const char *DefaultPath,
                                  const char *DefaultExtension)
{
    snprintf(OutputBuffer, OutputBufSize, "%s", DefaultInput);
    return CFE_SUCCESS;
}

bool CFE_FS_BackgroundFileDumpIsPending(const CFE_FS_FileWriteMetaData_t *Meta)
{
    return Meta->IsPending;
}

int32 CFE_FS_BackgroundFileDumpRequest(CFE_FS_FileWriteMetaData_t *Meta)
{
    uint32 Record   = 0;
    size_t Position = sizeof(CFE_FS_Header_t);
    size_t Size;
    void  *Data;
    bool   IsEOF;

    do
    {
        Data  = NULL;
        Size  = 0;
        IsEOF = Meta->GetData(Meta, Record++, &Data, &Size);
        if (Size > 0)
        {
            FileSink(Meta->FileSubType, Data, Size);
            Position += Size;
        }
    } while (!IsEOF);
    Meta->OnEvent(Meta, CFE_FS_FileWriteEvent_COMPLETE, CFE_SUCCESS, Record, 0, Position);
    return CFE_SUCCESS;
}
