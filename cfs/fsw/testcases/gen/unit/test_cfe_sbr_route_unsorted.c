#include "cfe/modules/sbr/fsw/src/cfe_sbr_route_unsorted.c"
#include "unit.h"

TEST(CFE_SBR_Init__empties_the_routing_table)
{
    CFE_SB_MsgId_t id = CFE_SB_ValueToMsgId(@{0x1806|0x0801}@);
    CFE_SBR_Init();
    CFE_SBR_RouteId_t route = CFE_SBR_AddRoute(id, NULL);
    CFE_SBR_IncrementSequenceCounter(route);
    CHECK(CFE_SB_MsgId_Equal(CFE_SBR_GetMsgId(route), id));
    CFE_SBR_Init();
    CHECK(!CFE_SBR_IsValidRouteId(CFE_SBR_GetRouteId(id)));
    route = CFE_SBR_AddRoute(id, NULL);
    CHECK_INT(CFE_SBR_GetSequenceCounter(route), 0);
    for (int i = 1; i < CFE_PLATFORM_SB_MAX_MSG_IDS; i++) /* there is room for as many as configured */
        CHECK(CFE_SBR_IsValidRouteId(CFE_SBR_AddRoute(CFE_SB_ValueToMsgId(@{0x100|0x1200}@ + i), NULL)));
    CHECK(!CFE_SBR_IsValidRouteId(CFE_SBR_AddRoute(CFE_SB_ValueToMsgId(0x1FFF), NULL)));
}

#define ID(value) CFE_SB_ValueToMsgId(value)
#define NONE CFE_SBR_ValueToRouteId(CFE_PLATFORM_SB_MAX_MSG_IDS)

TEST(CFE_SBR_AddRoute__gives_each_id_its_own_route)
{
    uint32 collisions = 99;
    CFE_SBR_Init();
    CFE_SBR_RouteId_t a = CFE_SBR_AddRoute(ID(@{0x1801|0x0802}@), &collisions), b = CFE_SBR_AddRoute(ID(@{0x1805|0x0803}@), NULL);
    CHECK_INT(collisions, 0);
    CHECK(CFE_SBR_IsValidRouteId(a) && CFE_SBR_IsValidRouteId(b));
    CHECK(CFE_SBR_RouteIdToValue(a) != CFE_SBR_RouteIdToValue(b));
    CHECK_INT(CFE_SBR_RouteIdToValue(CFE_SBR_GetRouteId(ID(@{0x1805|0x0803}@))), CFE_SBR_RouteIdToValue(b));
    collisions = 99;
    CHECK(!CFE_SBR_IsValidRouteId(CFE_SBR_AddRoute(CFE_SB_INVALID_MSG_ID, &collisions)));
    CHECK_INT(collisions, 0);
}

TEST(CFE_SBR_GetMsgId__is_the_id_of_the_route)
{
    CFE_SBR_Init();
    CFE_SBR_AddRoute(ID(0x1900), NULL);
    CFE_SBR_RouteId_t route = CFE_SBR_AddRoute(ID(@{0x1801|0x0802}@), NULL);
    CHECK_INT(CFE_SB_MsgIdToValue(CFE_SBR_GetMsgId(route)), @{0x1801|0x0802}@);
    CHECK(CFE_SB_MsgId_Equal(CFE_SBR_GetMsgId(CFE_SBR_INVALID_ROUTE_ID), CFE_SB_INVALID_MSG_ID));
    CHECK(CFE_SB_MsgId_Equal(CFE_SBR_GetMsgId(NONE), CFE_SB_INVALID_MSG_ID));
}

TEST(CFE_SBR_SetDestListHeadPtr__belongs_to_the_route)
{
    CFE_SB_DestinationD_t one, two;
    CFE_SBR_Init();
    CFE_SBR_RouteId_t a = CFE_SBR_AddRoute(ID(@{0x1801|0x0802}@), NULL), b = CFE_SBR_AddRoute(ID(0x1900), NULL);
    CFE_SBR_SetDestListHeadPtr(a, &one), CFE_SBR_SetDestListHeadPtr(b, &two);
    CFE_SBR_SetDestListHeadPtr(CFE_SBR_INVALID_ROUTE_ID, &two); /* harms nothing */
    CHECK(CFE_SBR_RDATA.RoutingTbl[CFE_SBR_RouteIdToValue(a)].ListHeadPtr == &one);
    CHECK(CFE_SBR_RDATA.RoutingTbl[CFE_SBR_RouteIdToValue(b)].ListHeadPtr == &two);
}
TEST(CFE_SBR_GetDestListHeadPtr__is_what_was_set)
{
    CFE_SB_DestinationD_t one;
    CFE_SBR_Init();
    CFE_SBR_RouteId_t a = CFE_SBR_AddRoute(ID(@{0x1801|0x0802}@), NULL);
    CHECK(CFE_SBR_GetDestListHeadPtr(a) == NULL);
    CFE_SBR_SetDestListHeadPtr(a, &one);
    CHECK(CFE_SBR_GetDestListHeadPtr(a) == &one);
    CHECK(CFE_SBR_GetDestListHeadPtr(CFE_SBR_INVALID_ROUTE_ID) == NULL);
    CHECK(CFE_SBR_GetDestListHeadPtr(NONE) == NULL);
}

TEST(CFE_SBR_IncrementSequenceCounter__wraps_after_14_bits)
{
    CFE_SBR_Init();
    CFE_SBR_RouteId_t a = CFE_SBR_AddRoute(ID(@{0x1801|0x0802}@), NULL), b = CFE_SBR_AddRoute(ID(0x1900), NULL);
    CFE_SBR_IncrementSequenceCounter(a);
    CHECK_INT(CFE_SBR_GetSequenceCounter(a), 1);
    CHECK_INT(CFE_SBR_GetSequenceCounter(b), 0);
    for (int i = 1; i < 0x3FFF; i++)
        CFE_SBR_IncrementSequenceCounter(a);
    CHECK_INT(CFE_SBR_GetSequenceCounter(a), 0x3FFF);
    CFE_SBR_IncrementSequenceCounter(a);
    CHECK_INT(CFE_SBR_GetSequenceCounter(a), 0);
    CFE_SBR_IncrementSequenceCounter(NONE); /* harms nothing */
}
TEST(CFE_SBR_GetSequenceCounter__is_that_of_the_route)
{
    CFE_SBR_Init();
    CFE_SBR_RouteId_t a = CFE_SBR_AddRoute(ID(@{0x1801|0x0802}@), NULL);
    CFE_SBR_RDATA.RoutingTbl[CFE_SBR_RouteIdToValue(a)].SeqCnt = @{123|4567}@;
    CHECK_INT(CFE_SBR_GetSequenceCounter(a), @{123|4567}@);
    CHECK_INT(CFE_SBR_GetSequenceCounter(CFE_SBR_INVALID_ROUTE_ID), 0);
    CHECK_INT(CFE_SBR_GetSequenceCounter(NONE), 0);
}

static int  seen[20], seen_count;
static void see(CFE_SBR_RouteId_t route, void *arg)
{
    CHECK(arg == seen);
    seen[seen_count++] = CFE_SBR_RouteIdToValue(route);
}
TEST(CFE_SBR_ForEachRouteId__calls_for_each_route_or_a_part_of_them)
{
    CFE_SBR_Throttle_t part = { .StartIndex = 0, .MaxLoop = @{4|3}@, .NextIndex = 77 };
    CFE_SBR_Init();
    CFE_SBR_ForEachRouteId(see, seen, NULL);
    CHECK_INT(seen_count, 0);
    for (int i = 0; i < @{6|7}@; i++)
        CFE_SBR_AddRoute(ID(0x1801 + i), NULL);
    CFE_SBR_ForEachRouteId(see, seen, NULL);
    CHECK_INT(seen_count, @{6|7}@);
    CHECK(seen[0] == 0 && seen[5] == 5);
    seen_count = 0;
    CFE_SBR_ForEachRouteId(see, seen, &part);
    CHECK_INT(seen_count, @{4|3}@);
    CHECK_INT(part.NextIndex, @{4|3}@);
    part.StartIndex = part.NextIndex, part.MaxLoop = @{2|4}@; /* exactly the rest */
    CFE_SBR_ForEachRouteId(see, seen, &part);
    CHECK_INT(seen_count, @{6|7}@);
    CHECK_INT(seen[@{4|3}@], @{4|3}@);
    CHECK_INT(part.NextIndex, 0); /* done */
}
