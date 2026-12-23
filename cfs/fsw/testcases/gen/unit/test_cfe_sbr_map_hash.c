#include "cfe/modules/sbr/fsw/src/cfe_sbr_map_hash.c"
#include "unit.h"

TEST(CFE_SBR_Init_Map__forgets_every_route)
{
    CFE_SB_MsgId_t id = CFE_SB_ValueToMsgId(@{0x1806|0x0801}@);
    CFE_SBR_Init_Map();
    CFE_SBR_AddRoute(id, NULL);
    CHECK(CFE_SBR_IsValidRouteId(CFE_SBR_GetRouteId(id)));
    CFE_SBR_Init_Map();
    CHECK(!CFE_SBR_IsValidRouteId(CFE_SBR_GetRouteId(id)));
    CHECK_ZERO(CFE_SBR_MSGMAP);
}

#define ID(value) CFE_SB_ValueToMsgId(value)

TEST(CFE_SBR_MsgIdHash__spreads_the_ids_over_the_map)
{
    int      used = 0;
    static bool taken[CFE_SBR_MSG_MAP_SIZE];
    for (int i = 0; i < 256; i++)
    {
        uint32 hash = CFE_SBR_MsgIdHash(ID(@{0x1800|0x0800}@ + i));
        CHECK(hash < CFE_SBR_MSG_MAP_SIZE);
        CHECK_INT(CFE_SBR_MsgIdHash(ID(@{0x1800|0x0800}@ + i)), hash);
        used += !taken[hash], taken[hash] = true;
    }
    CHECK(used > 200);
}

/* Two valid ids with the same hash. */
static void twins(CFE_SB_MsgId_t *a, CFE_SB_MsgId_t *b)
{
    for (int i = 1; i < 0x1FFF; i++)
        for (int j = i + 1; j < 0x1FFF; j++)
            if (CFE_SBR_MsgIdHash(ID(i)) == CFE_SBR_MsgIdHash(ID(j)) && CFE_SBR_MsgIdHash(ID(i)) != @{1|2}@)
            {
                *a = ID(i), *b = ID(j);
                return;
            }
    CHECK(false);
}

TEST(CFE_SBR_SetRouteId__steps_over_places_that_are_taken)
{
    CFE_SB_MsgId_t a, b;
    twins(&a, &b);
    CFE_SBR_Init();
    CHECK_INT(CFE_SBR_SetRouteId(a, CFE_SBR_ValueToRouteId(@{4|7}@)), 0);
    CHECK_INT(CFE_SBR_SetRouteId(b, CFE_SBR_ValueToRouteId(@{5|9}@)), 1);
    uint32 at = CFE_SBR_MsgIdHash(a);
    CHECK_INT(CFE_SBR_RouteIdToValue(CFE_SBR_MSGMAP[at]), @{4|7}@);
    CHECK_INT(CFE_SBR_RouteIdToValue(CFE_SBR_MSGMAP[(at + 1) % CFE_SBR_MSG_MAP_SIZE]), @{5|9}@);
    CHECK_INT(CFE_SBR_SetRouteId(CFE_SB_INVALID_MSG_ID, CFE_SBR_ValueToRouteId(1)), 0);
}

TEST(CFE_SBR_SetRouteId__goes_on_at_the_start_of_the_map)
{
    CFE_SB_MsgId_t last = ID(1);
    CFE_SBR_Init();
    for (int i = 1; CFE_SBR_MsgIdHash(last) != CFE_SBR_MSG_MAP_SIZE - 1; i++)
        last = ID(i);
    CFE_SBR_MSGMAP[CFE_SBR_MSG_MAP_SIZE - 1] = CFE_SBR_ValueToRouteId(3);
    CHECK_INT(CFE_SBR_SetRouteId(last, CFE_SBR_ValueToRouteId(@{4|7}@)), 1);
    CHECK_INT(CFE_SBR_RouteIdToValue(CFE_SBR_MSGMAP[0]), @{4|7}@);
}

TEST(CFE_SBR_GetRouteId__finds_an_id_behind_its_twin)
{
    CFE_SB_MsgId_t a, b;
    uint32         collisions;
    twins(&a, &b);
    CFE_SBR_Init();
    CFE_SBR_RouteId_t first = CFE_SBR_AddRoute(a, &collisions);
    CHECK_INT(collisions, 0);
    CHECK(!CFE_SBR_IsValidRouteId(CFE_SBR_GetRouteId(b)));
    CFE_SBR_RouteId_t second = CFE_SBR_AddRoute(b, &collisions);
    CHECK_INT(collisions, 1);
    CHECK_INT(CFE_SBR_RouteIdToValue(CFE_SBR_GetRouteId(a)), CFE_SBR_RouteIdToValue(first));
    CHECK_INT(CFE_SBR_RouteIdToValue(CFE_SBR_GetRouteId(b)), CFE_SBR_RouteIdToValue(second));
    CHECK(!CFE_SBR_IsValidRouteId(CFE_SBR_GetRouteId(CFE_SB_INVALID_MSG_ID)));
}
