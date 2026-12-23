/*
 * fsw: the reference program of the cFS checkpoint ladder. A thin command-line driver around
 * the vendored cFE v7.0.1 message path: packets are read and written by the MSG module, and
 * scripts drive the Software Bus (SB, SBR) and its command handler. This file only turns text
 * into calls and results into text; ../shim stands in for the layers below.
 *
 *   fsw        each stdin line is a CCSDS packet in hex; print it as text
 *   fsw -e     each stdin line is that text; print the packet in hex
 *   fsw -b     each stdin line is a Software Bus command; run it and print its result
 *   fsw -r     as -b, with the SB application running: its commands and reports
 *
 * A failing line prints nothing on stdout and `fsw: line N: REASON` on stderr; the remaining
 * lines are still processed and the exit status is 1. A status the cFE returns to a script is
 * a result, not a failure.
 */
#define _GNU_SOURCE /* getline */
#include "shim.h"
#include "cfe_msg_hdr.h"
#include "cfe_sb_module_all.h"

#include <getopt.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROGRAM     "fsw"
#define PRIMARY_LEN sizeof(CFE_MSG_Message_t)
#define MAX_PACKET  (0xFFFF + 7)

static char Diag[512];
static bool Reports; /* -r */

static int Fail(const char *Format, ...)
{
    va_list Args;

    va_start(Args, Format);
    vsnprintf(Diag, sizeof(Diag), Format, Args);
    va_end(Args);
    return -1;
}

/* ---------------------------------------------------------------- text */

static int HexValue(char c)
{
    const char *Digits = "0123456789abcdef0123456789ABCDEF";
    const char *At     = c ? strchr(Digits, c) : NULL;

    return At ? (int)((At - Digits) % 16) : -1;
}

/* The byte count of HEX, a non-empty even run of hex digits of at most Max bytes; else -1. */
static long Unhex(const char *Hex, uint8 *Out, size_t Max)
{
    size_t Length = strlen(Hex), i;

    if (Length == 0 || Length % 2 || Length / 2 > Max)
    {
        return -1;
    }
    for (i = 0; i < Length; i += 2)
    {
        if (HexValue(Hex[i]) < 0 || HexValue(Hex[i + 1]) < 0)
        {
            return -1;
        }
        Out[i / 2] = (uint8)(HexValue(Hex[i]) << 4 | HexValue(Hex[i + 1]));
    }
    return (long)(Length / 2);
}

static void PutHex(const uint8 *Bytes, size_t Size)
{
    while (Size--)
    {
        printf("%02x", *Bytes++);
    }
}

/* A decimal number, or a hex one after 0x, up to Max. */
static bool Number(const char *Text, uint32 Max, uint32 *Out)
{
    unsigned long long Value = 0;
    int                Base = 10, Digit;

    if (Text[0] == '0' && Text[1] == 'x')
    {
        Base = 16;
        Text += 2;
    }
    if (!*Text)
    {
        return false;
    }
    for (; *Text; ++Text)
    {
        Digit = HexValue(*Text);
        if (Digit < 0 || Digit >= Base || (Value = Value * Base + Digit) > Max)
        {
            return false;
        }
    }
    *Out = (uint32)Value;
    return true;
}

/* The position of Text in a NULL-terminated list, or -1. */
static int Choice(const char *Text, const char *const *List)
{
    int i;

    for (i = 0; List[i]; ++i)
    {
        if (strcmp(List[i], Text) == 0)
        {
            return i;
        }
    }
    return -1;
}

static const char *const NoYes[] = {"no", "yes", NULL};
static const char *const Types[] = {"tlm", "cmd", NULL};
static const char *const Segments[] = {"continue", "first", "last", "unsegmented", NULL};
static const CFE_MSG_Type_t             TypeValues[]    = {CFE_MSG_Type_Tlm, CFE_MSG_Type_Cmd};
static const CFE_MSG_SegmentationFlag_t SegmentValues[] = {CFE_MSG_SegFlag_Continue,
                                                           CFE_MSG_SegFlag_First,
                                                           CFE_MSG_SegFlag_Last,
                                                           CFE_MSG_SegFlag_Unsegmented};

/* ---------------------------------------------------------------- packets */

static union
{
    CFE_MSG_Message_t Msg;
    uint8             Bytes[MAX_PACKET + 16];
    CFE_SB_Buffer_t   Align;
} Packet;

/* Everything but the data. */
static void PrintHeader(const CFE_MSG_Message_t *Msg)
{
    CFE_SB_MsgId_t             Id;
    CFE_MSG_Type_t             Type;
    CFE_MSG_HeaderVersion_t    Version;
    CFE_MSG_ApId_t             ApId;
    CFE_MSG_SegmentationFlag_t Segment;
    CFE_MSG_SequenceCount_t    Sequence;
    CFE_MSG_Size_t             Size;
    CFE_MSG_FcnCode_t          Code;
    CFE_TIME_SysTime_t         Time;
    bool                       Secondary, Valid;
    int                        s = 0;

    CFE_MSG_GetMsgId(Msg, &Id);
    CFE_MSG_GetType(Msg, &Type);
    CFE_MSG_GetHeaderVersion(Msg, &Version);
    CFE_MSG_GetHasSecondaryHeader(Msg, &Secondary);
    CFE_MSG_GetApId(Msg, &ApId);
    CFE_MSG_GetSegmentationFlag(Msg, &Segment);
    CFE_MSG_GetSequenceCount(Msg, &Sequence);
    CFE_MSG_GetSize(Msg, &Size);
    while (SegmentValues[s] != Segment)
    {
        ++s;
    }
    printf("id=0x%04x type=%s version=%u secondary=%s apid=0x%03x segment=%s sequence=%u size=%lu",
           (unsigned)CFE_SB_MsgIdToValue(Id),
           Types[Type == CFE_MSG_Type_Cmd],
           (unsigned)Version,
           NoYes[Secondary],
           (unsigned)ApId,
           Segments[s],
           (unsigned)Sequence,
           (unsigned long)Size);
    if (CFE_MSG_GetFcnCode(Msg, &Code) == CFE_SUCCESS)
    {
        CFE_MSG_ValidateChecksum(Msg, &Valid);
        printf(" code=%u checksum=%s", (unsigned)Code, Valid ? "valid" : "invalid");
    }
    if (CFE_MSG_GetMsgTime(Msg, &Time) == CFE_SUCCESS)
    {
        printf(" seconds=%lu subseconds=0x%08lx", (unsigned long)Time.Seconds, (unsigned long)Time.Subseconds);
    }
}

static void PrintPacket(const CFE_MSG_Message_t *Msg)
{
    size_t         HeaderSize = CFE_SB_MsgHdrSize(Msg);
    CFE_MSG_Size_t Size;

    PrintHeader(Msg);
    CFE_MSG_GetSize(Msg, &Size);
    if (Size > HeaderSize)
    {
        printf(" data=");
        PutHex((const uint8 *)Msg + HeaderSize, Size - HeaderSize);
    }
    putchar('\n');
}

static int DecodeLine(char *Line)
{
    static uint8   Bytes[MAX_PACKET + 1];
    long           Length = Unhex(Line, Bytes, sizeof(Bytes));
    CFE_MSG_Size_t Size;

    if (Length < 0)
    {
        return Fail("invalid hex");
    }
    if (Length < (long)PRIMARY_LEN)
    {
        return Fail("truncated packet");
    }
    memcpy(Packet.Bytes, Bytes, Length > MAX_PACKET ? MAX_PACKET : Length);
    CFE_MSG_GetSize(&Packet.Msg, &Size);
    if ((long)Size != Length)
    {
        return Fail("size mismatch: header %lu, packet %ld", (unsigned long)Size, Length);
    }
    if (Size < CFE_SB_MsgHdrSize(&Packet.Msg))
    {
        return Fail("truncated secondary header");
    }
    PrintPacket(&Packet.Msg);
    return 0;
}

enum
{
    F_ID,
    F_TYPE,
    F_VERSION,
    F_SECONDARY,
    F_APID,
    F_SEGMENT,
    F_SEQUENCE,
    F_CODE,
    F_SECONDS,
    F_SUBSECONDS,
    F_DATA,
    F_COUNT
};
static const char *const Fields[] = {"id", "type", "version", "secondary", "apid", "segment", "sequence", "code",
                                     "seconds", "subseconds", "data", NULL};

/* Build the packet that Count FIELD=VALUE words describe in Packet, through the MSG setters. */
static int Build(char **Words, int Count)
{
    static uint8       Data[MAX_PACKET + 1];
    static const char  Bad[]         = "invalid value for '%s'";
    static const char  NotHere[]     = "'%s' does not apply to this packet";
    bool               Seen[F_COUNT] = {false};
    uint32             Value[F_COUNT] = {0};
    long               DataSize = 0;
    size_t             HeaderSize;
    CFE_TIME_SysTime_t Time;
    CFE_Status_t       Status;
    int                i, f;

    for (i = 0; i < Count; ++i)
    {
        char *Text = strchr(Words[i], '=');
        bool  Ok   = true;
        int   Pick = 0;

        if (Text)
        {
            *Text++ = '\0';
        }
        f = Text ? Choice(Words[i], Fields) : -1;
        if (f < 0)
        {
            return Fail("unknown field '%s'", Words[i]);
        }
        if (Seen[f])
        {
            return Fail("repeated field '%s'", Words[i]);
        }
        Seen[f] = true;
        switch (f)
        {
            case F_TYPE:
            case F_SECONDARY:
            case F_SEGMENT:
                Pick     = Choice(Text, f == F_TYPE ? Types : f == F_SEGMENT ? Segments : NoYes);
                Value[f] = (uint32)Pick;
                Ok       = Pick >= 0;
                break;
            case F_DATA:
                DataSize = Unhex(Text, Data, sizeof(Data));
                Ok       = DataSize >= 0;
                break;
            /* The MSG types are narrower than uint32, so what does not fit them is refused here. */
            case F_VERSION:
            case F_APID:
            case F_SEQUENCE:
            case F_CODE:
                Ok = Number(Text, 0xFFFF, &Value[f]);
                break;
            default:
                Ok = Number(Text, 0xFFFFFFFF, &Value[f]);
        }
        /* The setters decide which values are in range; the packet they fill here is not used. */
        memset(&Packet.Msg, 0, PRIMARY_LEN);
        if (Ok && f == F_ID)
        {
            Ok = CFE_MSG_SetMsgId(&Packet.Msg, CFE_SB_ValueToMsgId(Value[f])) == CFE_SUCCESS;
        }
        else if (Ok && f == F_VERSION)
        {
            Ok = CFE_MSG_SetHeaderVersion(&Packet.Msg, Value[f]) == CFE_SUCCESS;
        }
        else if (Ok && f == F_APID)
        {
            Ok = CFE_MSG_SetApId(&Packet.Msg, Value[f]) == CFE_SUCCESS;
        }
        else if (Ok && f == F_SEQUENCE)
        {
            Ok = CFE_MSG_SetSequenceCount(&Packet.Msg, Value[f]) == CFE_SUCCESS;
        }
        else if (Ok && f == F_CODE)
        {
            Ok = CFE_MSG_SetFcnCode(&Packet.Msg, Value[f]) != CFE_MSG_BAD_ARGUMENT;
        }
        if (!Ok)
        {
            return Fail(Bad, Words[i]);
        }
    }

    CFE_MSG_Init(&Packet.Msg, CFE_SB_ValueToMsgId(Value[F_ID]), sizeof(CFE_MSG_TelemetryHeader_t));
    if (Seen[F_TYPE])
    {
        CFE_MSG_SetType(&Packet.Msg, TypeValues[Value[F_TYPE]]);
    }
    if (Seen[F_VERSION])
    {
        CFE_MSG_SetHeaderVersion(&Packet.Msg, Value[F_VERSION]);
    }
    if (Seen[F_SECONDARY])
    {
        CFE_MSG_SetHasSecondaryHeader(&Packet.Msg, Value[F_SECONDARY]);
    }
    if (Seen[F_APID])
    {
        CFE_MSG_SetApId(&Packet.Msg, Value[F_APID]);
    }
    if (Seen[F_SEGMENT])
    {
        CFE_MSG_SetSegmentationFlag(&Packet.Msg, SegmentValues[Value[F_SEGMENT]]);
    }
    if (Seen[F_SEQUENCE])
    {
        CFE_MSG_SetSequenceCount(&Packet.Msg, Value[F_SEQUENCE]);
    }
    if (Seen[F_CODE] && CFE_MSG_SetFcnCode(&Packet.Msg, Value[F_CODE]) != CFE_SUCCESS)
    {
        return Fail(NotHere, Fields[F_CODE]);
    }
    if (Seen[F_SECONDS] || Seen[F_SUBSECONDS])
    {
        Time.Seconds    = Value[F_SECONDS];
        Time.Subseconds = Value[F_SUBSECONDS];
        Status          = CFE_MSG_SetMsgTime(&Packet.Msg, Time);
        if (Status != CFE_SUCCESS)
        {
            return Fail(NotHere, Fields[Seen[F_SECONDS] ? F_SECONDS : F_SUBSECONDS]);
        }
    }
    HeaderSize = CFE_SB_MsgHdrSize(&Packet.Msg);
    if (CFE_MSG_SetSize(&Packet.Msg, HeaderSize + DataSize) != CFE_SUCCESS)
    {
        return Fail(HeaderSize + DataSize > MAX_PACKET ? Bad : "missing field '%s'", Fields[F_DATA]);
    }
    memcpy(Packet.Bytes + HeaderSize, Data, DataSize);
    CFE_MSG_GenerateChecksum(&Packet.Msg);
    return 0;
}

/* Split Line at single spaces; the words, NULL-terminated, are valid until the next call. */
static char **Split(char *Line, int *Count)
{
    static char **Words;
    static size_t Room;
    char         *Space;

    *Count = 0;
    for (;;)
    {
        if ((size_t)*Count + 2 > Room)
        {
            Room  = Room * 2 + 16;
            Words = realloc(Words, Room * sizeof(*Words));
            if (!Words)
            {
                abort();
            }
        }
        Words[(*Count)++] = Line;
        Words[*Count]     = NULL;
        Space             = strchr(Line, ' ');
        if (!Space)
        {
            return Words;
        }
        *Space = '\0';
        Line   = Space + 1;
    }
}

static int EncodeLine(char *Line)
{
    int            Count;
    char         **Words = Split(Line, &Count);
    CFE_MSG_Size_t Size;

    if (Build(Words, Count) < 0)
    {
        return -1;
    }
    CFE_MSG_GetSize(&Packet.Msg, &Size);
    PutHex(Packet.Bytes, Size);
    putchar('\n');
    return 0;
}

/* ---------------------------------------------------------------- Software Bus scripts */

/* Every pipe created so far, deleted ones too: a name stands for the last pipe created with it,
 * and a report may name a pipe that has been deleted since. */
static struct
{
    char            Name[OS_MAX_API_NAME];
    CFE_SB_PipeId_t Id;
} *Pipes;
static size_t PipeCount;

static CFE_SB_PipeId_t PipeByName(const char *Name)
{
    size_t i;

    for (i = PipeCount; i > 0; --i)
    {
        if (strcmp(Pipes[i - 1].Name, Name) == 0)
        {
            return Pipes[i - 1].Id;
        }
    }
    return CFE_SB_INVALID_PIPE;
}

static const char *PipeName(CFE_SB_PipeId_t Id)
{
    size_t i;

    for (i = 0; i < PipeCount; ++i)
    {
        if (CFE_RESOURCEID_TEST_EQUAL(Pipes[i].Id, Id))
        {
            return Pipes[i].Name;
        }
    }
    return "?";
}

static void RememberPipe(const char *Name, CFE_SB_PipeId_t Id)
{
    Pipes = realloc(Pipes, (PipeCount + 1) * sizeof(*Pipes));
    if (!Pipes)
    {
        abort();
    }
    strcpy(Pipes[PipeCount].Name, Name);
    Pipes[PipeCount++].Id = Id;
}

static int Result(CFE_Status_t Status)
{
    switch (Status)
    {
#define STATUS(Name)     \
    case Name:           \
        puts(#Name);     \
        break
        case CFE_SUCCESS:
            puts("ok");
            break;
            STATUS(CFE_SB_BAD_ARGUMENT);
            STATUS(CFE_SB_MAX_PIPES_MET);
            STATUS(CFE_SB_PIPE_CR_ERR);
            STATUS(CFE_SB_MAX_MSGS_MET);
            STATUS(CFE_SB_MAX_DESTS_MET);
            STATUS(CFE_SB_MSG_TOO_BIG);
            STATUS(CFE_SB_NO_MESSAGE);
            STATUS(CFE_SB_TIME_OUT);
        default:
            printf("0x%08x\n", (unsigned)Status);
    }
    return 0;
}

/* A packet as decoding prints it, but with the SB application's reports (-r) spelled out. */
static void PrintReceived(const CFE_MSG_Message_t *Msg)
{
    CFE_SB_MsgId_t MsgId;
    CFE_MSG_Size_t Size;
    uint32         Id, i;

    CFE_MSG_GetMsgId(Msg, &MsgId);
    CFE_MSG_GetSize(Msg, &Size);
    Id = CFE_SB_MsgIdToValue(MsgId);
    if (Reports && Id == CFE_SB_HK_TLM_MID && Size == sizeof(CFE_SB_HousekeepingTlm_t))
    {
        const CFE_SB_HousekeepingTlm_Payload_t *p = &((const CFE_SB_HousekeepingTlm_t *)Msg)->Payload;

        PrintHeader(Msg);
        printf(" commands=%u command-errors=%u no-subscribers=%u send-errors=%u receive-errors=%u",
               p->CommandCounter,
               p->CommandErrorCounter,
               p->NoSubscribersCounter,
               p->MsgSendErrorCounter,
               p->MsgReceiveErrorCounter);
        printf(" pipe-errors=%u subscribe-errors=%u option-errors=%u duplicates=%u find-errors=%u overflows=%u limits=%u\n",
               p->CreatePipeErrorCounter,
               p->SubscribeErrorCounter,
               p->PipeOptsErrorCounter,
               p->DuplicateSubscriptionsCounter,
               p->GetPipeIdByNameErrorCounter,
               p->PipeOverflowErrorCounter,
               p->MsgLimitErrorCounter);
    }
    else if (Reports && Id == CFE_SB_STATS_TLM_MID && Size == sizeof(CFE_SB_StatsTlm_t))
    {
        const CFE_SB_StatsTlm_Payload_t *p = &((const CFE_SB_StatsTlm_t *)Msg)->Payload;

        PrintHeader(Msg);
        printf(" ids=%u/%u/%u pipes=%u/%u/%u subscriptions=%u/%u/%u max-depth=%u",
               (unsigned)p->MsgIdsInUse,
               (unsigned)p->PeakMsgIdsInUse,
               (unsigned)p->MaxMsgIdsAllowed,
               (unsigned)p->PipesInUse,
               (unsigned)p->PeakPipesInUse,
               (unsigned)p->MaxPipesAllowed,
               (unsigned)p->SubscriptionsInUse,
               (unsigned)p->PeakSubscriptionsInUse,
               (unsigned)p->MaxSubscriptionsAllowed,
               (unsigned)p->MaxPipeDepthAllowed);
        for (i = 0; i < CFE_MISSION_SB_MAX_PIPES && CFE_RESOURCEID_TEST_DEFINED(p->PipeDepthStats[i].PipeId); ++i)
        {
            printf(" %s=%u/%u/%u",
                   PipeName(p->PipeDepthStats[i].PipeId),
                   p->PipeDepthStats[i].CurrentQueueDepth,
                   p->PipeDepthStats[i].PeakQueueDepth,
                   p->PipeDepthStats[i].MaxQueueDepth);
        }
        putchar('\n');
    }
    else if (Reports && Id == CFE_SB_ONESUB_TLM_MID && Size == sizeof(CFE_SB_SingleSubscriptionTlm_t))
    {
        const CFE_SB_SingleSubscriptionTlm_Payload_t *p = &((const CFE_SB_SingleSubscriptionTlm_t *)Msg)->Payload;

        PrintHeader(Msg);
        printf(" subscribed=0x%04x pipe=%s\n", (unsigned)CFE_SB_MsgIdToValue(p->MsgId), PipeName(p->Pipe));
    }
    else if (Reports && Id == CFE_SB_ALLSUBS_TLM_MID && Size == sizeof(CFE_SB_AllSubscriptionsTlm_t))
    {
        /* TotalSegments and Entry[].Pipe are never filled in by this cFE version. */
        const CFE_SB_AllSubscriptionsTlm_Payload_t *p = &((const CFE_SB_AllSubscriptionsTlm_t *)Msg)->Payload;

        PrintHeader(Msg);
        printf(" part=%u entries=%u subscribed=", (unsigned)p->PktSegment, (unsigned)p->Entries);
        for (i = 0; i < p->Entries && i < CFE_MISSION_SB_SUB_ENTRIES_PER_PKT; ++i)
        {
            printf("%s0x%04x", i ? "," : "", (unsigned)CFE_SB_MsgIdToValue(p->Entry[i].MsgId));
        }
        putchar('\n');
    }
    else
    {
        PrintPacket(Msg);
    }
}

/* The records of the SB application's three files, one line each. */
static void PrintRecords(uint32 SubType, const void *Data, size_t Size)
{
    if (SubType == CFE_FS_SubType_SB_ROUTEDATA)
    {
        const CFE_SB_RoutingFileEntry_t *Entry = Data;

        for (; Size; Size -= sizeof(*Entry), ++Entry)
        {
            printf("route id=0x%04x pipe=%s app=%s state=%s\n",
                   (unsigned)CFE_SB_MsgIdToValue(Entry->MsgId),
                   Entry->PipeName,
                   Entry->AppName,
                   Entry->State == CFE_SB_ACTIVE ? "enabled" : "disabled");
        }
    }
    else if (SubType == CFE_FS_SubType_SB_PIPEDATA)
    {
        const CFE_SB_PipeInfoEntry_t *Entry = Data;

        printf("pipe name=%s app=%s depth=%u/%u/%u errors=%u options=%s\n",
               Entry->PipeName,
               Entry->AppName,
               Entry->CurrentQueueDepth,
               Entry->PeakQueueDepth,
               Entry->MaxQueueDepth,
               Entry->SendErrors,
               Entry->Opts ? "ignore-mine" : "none");
    }
    else
    {
        const CFE_SB_MsgMapFileEntry_t *Entry = Data;

        printf("map id=0x%04x index=%u\n", (unsigned)CFE_SB_MsgIdToValue(Entry->MsgId), (unsigned)Entry->Index);
    }
}

/* Let the SB application handle what is on its command pipe. */
static void RunSb(void)
{
    char             App[OS_MAX_API_NAME];
    CFE_SB_Buffer_t *Buf;

    snprintf(App, sizeof(App), "%s", Shim_GetApp());
    Shim_SetApp("CFE_SB");
    while (CFE_SB_ReceiveBuffer(&Buf, CFE_SB_Global.CmdPipe, CFE_SB_POLL) == CFE_SUCCESS)
    {
        CFE_SB_ProcessCmdPipePkt(Buf);
    }
    Shim_SetApp(App);
}

/* Send the SB application one of its commands from the current application. */
static int SendCommand(uint32 MsgId, int Code, const void *Payload, size_t Size)
{
    union
    {
        CFE_MSG_CommandHeader_t Header;
        uint8                   Bytes[sizeof(CFE_SB_WriteRoutingInfoCmd_t)];
    } Cmd;

    CFE_MSG_Init(CFE_MSG_PTR(Cmd.Header), CFE_SB_ValueToMsgId(MsgId), sizeof(Cmd.Header) + Size);
    CFE_MSG_SetFcnCode(CFE_MSG_PTR(Cmd.Header), Code);
    if (Size)
    {
        memcpy(Cmd.Bytes + sizeof(Cmd.Header), Payload, Size);
    }
    return Result(CFE_SB_TransmitMsg(CFE_MSG_PTR(Cmd.Header), true));
}

enum
{
    C_APP,
    C_EXIT,
    C_TIME,
    C_CREATE,
    C_DELETE,
    C_FIND,
    C_OPTIONS,
    C_SUBSCRIBE,
    C_SUBSCRIBE_LOCAL,
    C_UNSUBSCRIBE,
    C_SEND,
    C_FORWARD,
    C_RECEIVE,
    C_NOOP,
    C_RESET,
    C_HOUSEKEEPING,
    C_STATISTICS,
    C_ROUTES,
    C_PIPES,
    C_MAP,
    C_ENABLE,
    C_DISABLE,
    C_REPORT_ON,
    C_REPORT_OFF,
    C_SUBSCRIPTIONS
};
static const char *const Commands[] = {
    "app",     "exit",  "time",  "create",       "delete",     "find",   "options", "subscribe", "subscribe-local", "unsubscribe",
    "send",    "forward", "receive", "noop",     "reset",      "housekeeping", "statistics", "routes", "pipes",    "map",
    "enable",  "disable", "report-on", "report-off", "subscriptions", NULL};
/* Least and most arguments; -1: any number. */
static const signed char Arity[][2] = {{1, 1}, {0, 0}, {1, 2}, {2, 2}, {1, 1}, {1, 1}, {1, 2}, {2, 3}, {2, 3},
                                       {2, 2}, {1, -1}, {1, -1}, {1, 2}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
                                       {0, 0}, {0, 0}, {2, 2}, {2, 2}, {0, 0}, {0, 0}, {0, 0}};
static const char *const PipeOptions[] = {"none", "ignore-mine", NULL};

static int BadValue(const char *Text)
{
    return Fail("invalid value '%s'", Text);
}

static int ScriptLine(char *Line)
{
    int               Count, c;
    char            **Arg = Split(Line, &Count);
    uint32            Id = 0, Value = 0, Subseconds = 0;
    uint8             Opts;
    CFE_ES_AppId_t    AppId;
    CFE_SB_PipeId_t   Pipe;
    CFE_SB_Buffer_t  *Buf;
    CFE_Status_t      Status;
    static const char NoFile[sizeof(CFE_SB_WriteFileInfoCmd_Payload_t)];

    c = Choice(Arg[0], Commands);
    if (c < 0 || (c >= C_NOOP && !Reports))
    {
        return Fail("unknown command '%s'", Arg[0]);
    }
    --Count;
    ++Arg;
    if (Count < Arity[c][0])
    {
        return Fail("missing argument for '%s'", Commands[c]);
    }
    if (Arity[c][1] >= 0 && Count > Arity[c][1])
    {
        return Fail("extra argument '%s'", Arg[(int)Arity[c][1]]);
    }
    switch (c)
    {
        case C_APP:
            if (!Arg[0][0] || strlen(Arg[0]) >= OS_MAX_API_NAME)
            {
                return BadValue(Arg[0]);
            }
            Shim_SetApp(Arg[0]);
            return Result(CFE_SUCCESS);
        case C_EXIT:
            CFE_ES_GetAppID(&AppId);
            return Result(CFE_SB_CleanUpApp(CFE_RESOURCEID_TO_ULONG(AppId)));
        case C_TIME:
            if (!Number(Arg[0], 0xFFFFFFFF, &Value))
            {
                return BadValue(Arg[0]);
            }
            if (Count > 1 && !Number(Arg[1], 0xFFFFFFFF, &Subseconds))
            {
                return BadValue(Arg[1]);
            }
            Shim_SetTime(Value, Subseconds);
            return Result(CFE_SUCCESS);
        case C_CREATE:
            if (!Number(Arg[1], 0xFFFF, &Value))
            {
                return BadValue(Arg[1]);
            }
            Status = CFE_SB_CreatePipe(&Pipe, Value, Arg[0]);
            if (Status == CFE_SUCCESS)
            {
                RememberPipe(Arg[0], Pipe);
            }
            return Result(Status);
        case C_DELETE:
            return Result(CFE_SB_DeletePipe(PipeByName(Arg[0])));
        case C_FIND:
            return Result(CFE_SB_GetPipeIdByName(&Pipe, Arg[0]));
        case C_OPTIONS:
            if (Count > 1)
            {
                c = Choice(Arg[1], PipeOptions);
                return c < 0 ? BadValue(Arg[1])
                             : Result(CFE_SB_SetPipeOpts(PipeByName(Arg[0]), c ? CFE_SB_PIPEOPTS_IGNOREMINE : 0));
            }
            Status = CFE_SB_GetPipeOpts(PipeByName(Arg[0]), &Opts);
            if (Status == CFE_SUCCESS)
            {
                puts(PipeOptions[Opts == CFE_SB_PIPEOPTS_IGNOREMINE]);
                return 0;
            }
            return Result(Status);
        case C_SUBSCRIBE:
        case C_SUBSCRIBE_LOCAL:
        case C_UNSUBSCRIBE:
        case C_ENABLE:
        case C_DISABLE:
            if (!Number(Arg[1], 0xFFFFFFFF, &Id))
            {
                return BadValue(Arg[1]);
            }
            Value = CFE_PLATFORM_SB_DEFAULT_MSG_LIMIT;
            if (Count > 2 && !Number(Arg[2], 0xFFFF, &Value))
            {
                return BadValue(Arg[2]);
            }
            Pipe = PipeByName(Arg[0]);
            if (c == C_UNSUBSCRIBE)
            {
                return Result(CFE_SB_Unsubscribe(CFE_SB_ValueToMsgId(Id), Pipe));
            }
            if (c == C_SUBSCRIBE_LOCAL)
            {
                return Result(CFE_SB_SubscribeLocal(CFE_SB_ValueToMsgId(Id), Pipe, Value));
            }
            if (c == C_SUBSCRIBE)
            {
                return Result(Count > 2 ? CFE_SB_SubscribeEx(CFE_SB_ValueToMsgId(Id), Pipe, CFE_SB_DEFAULT_QOS, Value)
                                        : CFE_SB_Subscribe(CFE_SB_ValueToMsgId(Id), Pipe));
            }
            else
            {
                CFE_SB_RouteCmd_Payload_t Route;

                memset(&Route, 0, sizeof(Route));
                Route.MsgId = CFE_SB_ValueToMsgId(Id);
                Route.Pipe  = Pipe;
                return SendCommand(CFE_SB_CMD_MID,
                                   c == C_ENABLE ? CFE_SB_ENABLE_ROUTE_CC : CFE_SB_DISABLE_ROUTE_CC,
                                   &Route,
                                   sizeof(Route));
            }
        case C_SEND:
        case C_FORWARD:
            return Build(Arg, Count) < 0 ? -1 : Result(CFE_SB_TransmitMsg(&Packet.Msg, c == C_SEND));
        case C_RECEIVE:
            if (Count > 1 && !Number(Arg[1], 0x7FFFFFFF, &Value))
            {
                return BadValue(Arg[1]);
            }
            Status = CFE_SB_ReceiveBuffer(&Buf, PipeByName(Arg[0]), (int32)Value);
            if (Status != CFE_SUCCESS)
            {
                return Result(Status);
            }
            PrintReceived(&Buf->Msg);
            return 0;
        case C_NOOP:
            return SendCommand(CFE_SB_CMD_MID, CFE_SB_NOOP_CC, NULL, 0);
        case C_RESET:
            return SendCommand(CFE_SB_CMD_MID, CFE_SB_RESET_COUNTERS_CC, NULL, 0);
        case C_HOUSEKEEPING:
            return SendCommand(CFE_SB_SEND_HK_MID, 0, NULL, 0);
        case C_STATISTICS:
            return SendCommand(CFE_SB_CMD_MID, CFE_SB_SEND_SB_STATS_CC, NULL, 0);
        case C_ROUTES:
            return SendCommand(CFE_SB_CMD_MID, CFE_SB_WRITE_ROUTING_INFO_CC, NoFile, sizeof(NoFile));
        case C_PIPES:
            return SendCommand(CFE_SB_CMD_MID, CFE_SB_WRITE_PIPE_INFO_CC, NoFile, sizeof(NoFile));
        case C_MAP:
            return SendCommand(CFE_SB_CMD_MID, CFE_SB_WRITE_MAP_INFO_CC, NoFile, sizeof(NoFile));
        case C_REPORT_ON:
            return SendCommand(CFE_SB_SUB_RPT_CTRL_MID, CFE_SB_ENABLE_SUB_REPORTING_CC, NULL, 0);
        case C_REPORT_OFF:
            return SendCommand(CFE_SB_SUB_RPT_CTRL_MID, CFE_SB_DISABLE_SUB_REPORTING_CC, NULL, 0);
        default:
            return SendCommand(CFE_SB_SUB_RPT_CTRL_MID, CFE_SB_SEND_PREV_SUBS_CC, NULL, 0);
    }
}

static int BusLine(char *Line)
{
    int Status = ScriptLine(Line);

    if (Reports)
    {
        RunSb();
    }
    return Status;
}

/* ---------------------------------------------------------------- main */

static const char Usage[] = "Usage: " PROGRAM " [OPTION]...\n"
                            "Decode CCSDS packets (one hex packet per stdin line) to text, encode them, or run a\n"
                            "Software Bus script (one command per stdin line).\n\n"
                            "  -e, --encode      read the text form and print each packet in hex\n"
                            "  -b, --bus         run a Software Bus script\n"
                            "  -r, --reports     as -b, with the SB application's commands and reports\n"
                            "      --help        display this help and exit\n";

static int UsageError(void)
{
    fputs("Try '" PROGRAM " --help' for more information.\n", stderr);
    return 1;
}

int main(int argc, char **argv)
{
    static const struct option LongOptions[] = {
        {"encode", no_argument, NULL, 'e'},
        {"bus", no_argument, NULL, 'b'},
        {"reports", no_argument, NULL, 'r'},
        {"help", no_argument, NULL, 'h'},
        {NULL, 0, NULL, 0},
    };
    bool          Encode = false, Bus = false;
    int           c, Status = 0;
    unsigned long LineNumber = 0;
    char         *Line       = NULL;
    size_t        Room       = 0;
    ssize_t       Length;

    opterr = 0;
    while ((c = getopt_long(argc, argv, "+ebr", LongOptions, NULL)) != -1)
    {
        switch (c)
        {
            case 'e':
                Encode = true;
                break;
            case 'r':
                Reports = true; /* fall through */
            case 'b':
                Bus = true;
                break;
            case 'h':
                fputs(Usage, stdout);
                return 0;
            default:
                if (optopt)
                {
                    fprintf(stderr, PROGRAM ": invalid option -- '%c'\n", optopt);
                }
                else
                {
                    fprintf(stderr, PROGRAM ": unrecognized option '%s'\n", argv[optind - 1]);
                }
                return UsageError();
        }
    }
    if (optind < argc)
    {
        fprintf(stderr, PROGRAM ": extra operand '%s'\n", argv[optind]);
        return UsageError();
    }
    if (Encode && Bus)
    {
        fprintf(stderr, PROGRAM ": option '-e' cannot be used with a script\n");
        return UsageError();
    }

    Shim_SetFileSink(PrintRecords);
    Shim_SetApp("CFE_SB");
    if (CFE_SB_EarlyInit() != CFE_SUCCESS || (Reports && CFE_SB_AppInit() != CFE_SUCCESS))
    {
        abort();
    }
    if (Reports)
    {
        RememberPipe(CFE_SB_CMD_PIPE_NAME, CFE_SB_Global.CmdPipe);
    }
    Shim_SetApp("main");

    while ((Length = getline(&Line, &Room, stdin)) != -1)
    {
        ++LineNumber;
        if (Length > 0 && Line[Length - 1] == '\n')
        {
            Line[--Length] = '\0';
        }
        if ((Bus ? BusLine(Line) : Encode ? EncodeLine(Line) : DecodeLine(Line)) < 0)
        {
            fprintf(stderr, PROGRAM ": line %lu: %s\n", LineNumber, Diag);
            Status = 1;
        }
    }
    free(Line);
    return Status;
}
