/*
 * mock_data.c
 *
 * Simulator background loop driving ThpyMgrSimTick() and AppMgrSimTick()
 * at 100 ms intervals (matching the embedded ThpyMgr / AppMgr period).
 */

#include "mock_data.h"
#include "app/thpy_mgr.h"
#include "app/ui_platform.h"
#include "config/appconfig.h"
#include <stddef.h>
#include <stdint.h>

#define SIM_TICK_INTERVAL_MS    100U

extern void ThpyMgrSimTick(uint32_t elapsedMs);
extern void AppMgrSimTick(void);

static void MockDataTask(void *arg)
{
    (void)arg;

    while(1)
    {
        ThpyMgrSimTick(SIM_TICK_INTERVAL_MS);
        AppMgrSimTick();
        UIPlatform_Delay(SIM_TICK_INTERVAL_MS);
    }
}

void MockDataStart(void)
{
    ThpyMgrInit();
    UIPlatform_CreateTask(MockDataTask, "MOCK", 256U, NULL, 1U, NULL);
}
