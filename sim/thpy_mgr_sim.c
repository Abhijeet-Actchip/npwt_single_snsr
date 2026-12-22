/*
 * thpy_mgr_sim.c
 *
 * Simulator implementation of ThpyMgr and AppMgr therapy APIs.
 * Uses UIPlatform mutexes (pthreads) instead of FreeRTOS semaphores.
 */

#include "app/thpy_mgr.h"
#include "app/app_mgr.h"
#include "app/ui_platform.h"
#include "gui_mgr/screenhandler.h"
#include "gui_mgr/screens/thpy_config_screen.h"
#include "gui_mgr/screens/thpy_run_screen.h"
#include "config/appconfig.h"
#include <math.h>
#include <string.h>

#define SIM_LEAK_DET_THRESH_PCT     10.0f
#define SIM_LEAK_DET_TIME_S         30U
#define SIM_LEAK_CYCLE_MS           60000U  /* 60 s repeating cycle */
#define SIM_LEAK_START_MS           25000U  /* 0..25 s normal, 25..60 s (35 s) at 0 mmHg */
#define SIM_BAT_VOLTAGE_THRESH      9.2f
#define SIM_BAT_DEFAULT_VOLTAGE_V   12.0f

/* ---------------------------------------------------------------------------
 * Simulated ThpyMgr state
 * --------------------------------------------------------------------------- */
typedef struct
{
    bool                isInit;
    bool                isRunning;
    bool                isPaused;
    thpy_req_t          req;
    int32_t             remTimeS;
    uint32_t            tickAccumMs;
    uint32_t            leakCycleMs;
    uint32_t            faultAccumMs;
    uint8_t             leakCtr;
    thpy_fault_t        fault;
    float               leakPercent;
    float               currentPress;
    float               ripplePhase;
    thpy_status_t       status;
    ui_platform_mutex_t stateLock;
    ui_platform_mutex_t statusLock;
} sim_thpy_state_t;

typedef struct
{
    bool     hasOnOffPhases;
    bool     isOnPhaseActive;
    bool     isPaused;
    uint16_t offTimeSec;
    int16_t  minPressureMmHg;
} sim_app_state_t;

static sim_thpy_state_t simThpy = { 0 };
static sim_app_state_t  simApp  = { 0 };
static float simBatVoltageV = SIM_BAT_DEFAULT_VOLTAGE_V;

/* ---------------------------------------------------------------------------
 * ThpyMgr API (Simulator)
 * --------------------------------------------------------------------------- */
int8_t ThpyMgrInit(void)
{
    if(simThpy.isInit)
    {
        return APP_ERR_NONE;
    }

    simThpy.stateLock  = UIPlatform_MutexCreate();
    simThpy.statusLock = UIPlatform_MutexCreate();
    if((simThpy.stateLock == NULL) || (simThpy.statusLock == NULL))
    {
        return APP_ERR_NO_MEM;
    }

    simThpy.isInit = true;
    return APP_ERR_NONE;
}

int8_t ThpyMgrRunTherapy(const thpy_req_t *req)
{
    if(req == NULL)
    {
        return APP_ERR_INV_ARG;
    }

    if(!simThpy.isInit)
    {
        ThpyMgrInit();
    }

    UIPlatform_MutexLock(simThpy.stateLock);

    simThpy.req          = *req;
    simThpy.isRunning    = true;
    simThpy.isPaused     = false;
    simThpy.remTimeS     = req->hasTherapyTime ? req->therapyTimeS : -1;
    simThpy.tickAccumMs  = 0U;
    simThpy.leakCycleMs  = 0U;
    simThpy.faultAccumMs = 0U;
    simThpy.leakCtr      = 0U;
    simThpy.fault        = THPY_FAULT_NONE;
    simThpy.leakPercent  = 0.0f;

    UIPlatform_MutexUnlock(simThpy.stateLock);

    return APP_ERR_NONE;
}

int8_t ThpyMgrStopTherapy(void)
{
    if(!simThpy.isInit)
    {
        return APP_ERR_NONE;
    }

    UIPlatform_MutexLock(simThpy.stateLock);

    simThpy.isRunning    = false;
    simThpy.isPaused     = false;
    simThpy.remTimeS     = 0;
    simThpy.leakCycleMs  = 0U;
    simThpy.faultAccumMs = 0U;
    simThpy.leakCtr      = 0U;
    simThpy.fault        = THPY_FAULT_NONE;
    simThpy.leakPercent  = 0.0f;
    simThpy.currentPress = 0.0f;

    UIPlatform_MutexUnlock(simThpy.stateLock);

    return APP_ERR_NONE;
}

int8_t ThpyMgrPauseTherapy(void)
{
    int8_t ret = APP_ERR_INV_STATE;

    if(!simThpy.isInit)
    {
        return ret;
    }

    UIPlatform_MutexLock(simThpy.stateLock);
    if(simThpy.isRunning)
    {
        simThpy.isPaused = true;
        ret = APP_ERR_NONE;
    }
    UIPlatform_MutexUnlock(simThpy.stateLock);

    return ret;
}

int8_t ThpyMgrResumeTherapy(void)
{
    int8_t ret = APP_ERR_INV_STATE;

    if(!simThpy.isInit)
    {
        return ret;
    }

    UIPlatform_MutexLock(simThpy.stateLock);
    if(simThpy.isRunning)
    {
        simThpy.isPaused = false;
        ret = APP_ERR_NONE;
    }
    UIPlatform_MutexUnlock(simThpy.stateLock);

    return ret;
}

int8_t ThpyMgrGetTherapyStatus(thpy_status_t *out)
{
    if(out == NULL)
    {
        return APP_ERR_INV_ARG;
    }

    if(!simThpy.isInit)
    {
        memset(out, 0, sizeof(thpy_status_t));
        return APP_ERR_NONE;
    }

    UIPlatform_MutexLock(simThpy.statusLock);
    *out = simThpy.status;
    UIPlatform_MutexUnlock(simThpy.statusLock);

    return APP_ERR_NONE;
}

/* ---------------------------------------------------------------------------
 * AppMgr API (Simulator)
 * --------------------------------------------------------------------------- */
int8_t AppMgrStartTherapy(const thpy_config_t *cfg)
{
    if(cfg == NULL)
    {
        return APP_ERR_INV_ARG;
    }

    if(simBatVoltageV <= SIM_BAT_VOLTAGE_THRESH)
    {
        return APP_ERR_LOW_BAT;
    }

    thpy_req_t req = { 0 };
    req.type = THPY_TYPE_CONTINUOUS;

    switch(cfg->mode)
    {
        case THPY_SEL_CONTINUOUS:
            req.targetPressure       = (float)cfg->pressureMmHg;
            req.hasTherapyTime       = false;
            req.therapyTimeS         = -1;
            simApp.hasOnOffPhases    = false;
            break;

        case THPY_SEL_CYCLIC:
            req.targetPressure       = (float)cfg->maxPressureMmHg;
            req.hasTherapyTime       = true;
            req.therapyTimeS         = (int32_t)cfg->onTimeSec;
            simApp.hasOnOffPhases    = true;
            simApp.minPressureMmHg   = 0;
            simApp.offTimeSec        = cfg->offTimeSec;
            break;

        case THPY_SEL_VARIABLE:
            req.targetPressure       = (float)cfg->maxPressureMmHg;
            req.hasTherapyTime       = true;
            req.therapyTimeS         = (int32_t)cfg->onTimeSec;
            simApp.hasOnOffPhases    = true;
            simApp.minPressureMmHg   = cfg->minPressureMmHg;
            simApp.offTimeSec        = cfg->offTimeSec;
            break;

        default:
            return APP_ERR_INV_ARG;
    }

    simApp.isOnPhaseActive = true;
    simApp.isPaused        = false;

    return ThpyMgrRunTherapy(&req);
}

int8_t AppMgrPauseTherapy(void)
{
    int8_t ret = ThpyMgrPauseTherapy();
    if(ret == APP_ERR_NONE)
    {
        simApp.isPaused = true;
    }
    return ret;
}

int8_t AppMgrResumeTherapy(void)
{
    int8_t ret = ThpyMgrResumeTherapy();
    if(ret == APP_ERR_NONE)
    {
        simApp.isPaused = false;
    }
    return ret;
}

int8_t AppMgrStopTherapy(void)
{
    simApp.hasOnOffPhases  = false;
    simApp.isOnPhaseActive = false;
    simApp.isPaused        = false;
    return ThpyMgrStopTherapy();
}

/* ---------------------------------------------------------------------------
 * Periodic simulation ticks (called every 100 ms from mock_data.c)
 * --------------------------------------------------------------------------- */
void ThpyMgrSimTick(uint32_t elapsedMs)
{
    if(!simThpy.isInit)
    {
        return;
    }

    UIPlatform_MutexLock(simThpy.stateLock);

    thpy_status_t snap = { 0 };
    snap.batteryV       = 11.8f;
    snap.batteryChrgSts = 0U;

    if(simThpy.isRunning)
    {
        if(!simThpy.isPaused)
        {
            simThpy.leakCycleMs = (simThpy.leakCycleMs + elapsedMs) % SIM_LEAK_CYCLE_MS;

            if(simThpy.leakCycleMs >= SIM_LEAK_START_MS)
            {
                /* Hold achieved pressure at 0 mmHg for > 30 s to trigger leak fault. */
                simThpy.currentPress = 0.0f;
            }
            else
            {
                /* Smoothly approach target pressure with small ripple. */
                simThpy.currentPress += (simThpy.req.targetPressure - simThpy.currentPress) * 0.08f;
                simThpy.ripplePhase  += 0.15f;
            }

            if(simThpy.remTimeS > 0)
            {
                simThpy.tickAccumMs += elapsedMs;
                if(simThpy.tickAccumMs >= 1000U)
                {
                    simThpy.tickAccumMs -= 1000U;
                    simThpy.remTimeS--;
                }
            }

            /* 1 s periodic leak detection matching thpy_algo_cont.c */
            simThpy.faultAccumMs += elapsedMs;
            if(simThpy.faultAccumMs >= 1000U)
            {
                simThpy.faultAccumMs -= 1000U;
                float measured = (simThpy.leakCycleMs >= SIM_LEAK_START_MS)
                                 ? 0.0f
                                 : (simThpy.currentPress + (sinf(simThpy.ripplePhase) * 1.5f));

                if(simThpy.req.targetPressure != 0.0f)
                {
                    simThpy.leakPercent = ((simThpy.req.targetPressure - measured) / simThpy.req.targetPressure) * 100.0f;
                }
                else
                {
                    simThpy.leakPercent = 0.0f;
                }

                if(simThpy.leakPercent > SIM_LEAK_DET_THRESH_PCT)
                {
                    if(simThpy.leakCtr < SIM_LEAK_DET_TIME_S)
                    {
                        simThpy.leakCtr++;
                    }
                    else
                    {
                        simThpy.fault = THPY_FAULT_PIPE_LEAKING;
                    }
                }
                else
                {
                    simThpy.leakCtr = 0U;
                    simThpy.fault   = THPY_FAULT_NONE;
                }
            }
        }

        snap.type           = simThpy.req.type;
        snap.cmd            = simThpy.isPaused ? THPY_CMD_PAUSE : THPY_CMD_START;
        snap.targetPressure = simThpy.req.targetPressure;
        snap.remTimeS       = simThpy.remTimeS;
        snap.fault          = simThpy.fault;
        snap.leakPercent    = (simThpy.fault == THPY_FAULT_PIPE_LEAKING) ? simThpy.leakPercent : 0.0f;
        snap.vacuumPressure = (simThpy.leakCycleMs >= SIM_LEAK_START_MS)
                              ? 0.0f
                              : (simThpy.currentPress + (sinf(simThpy.ripplePhase) * 1.5f));
    }
    else
    {
        snap.type           = THPY_TYPE_NONE;
        snap.cmd            = THPY_CMD_STOP;
        snap.targetPressure = 0.0f;
        snap.remTimeS       = 0;
        snap.fault          = THPY_FAULT_NONE;
        snap.vacuumPressure = 0.0f;
    }

    UIPlatform_MutexLock(simThpy.statusLock);
    simThpy.status = snap;
    UIPlatform_MutexUnlock(simThpy.statusLock);

    UIPlatform_MutexUnlock(simThpy.stateLock);
}

static void SimUpdateBattery(void)
{
    static const float simBatLevelsV[] = { 12.0f, 11.0f, 10.2f, 9.5f, 9.0f };
    static const bool simChrgStates[]  = { false, false, false, false, false,
                                           true,  true,  true,  true,  true };
    static uint8_t tickCount = 0U;
    static uint8_t stepIdx = 0U;

    if(tickCount == 0U)
    {
        uint8_t levelIdx = (uint8_t)(stepIdx % (sizeof(simBatLevelsV) / sizeof(simBatLevelsV[0])));
        simBatVoltageV = simBatLevelsV[levelIdx];
        UIUpdateBattery(simBatVoltageV, simChrgStates[stepIdx]);
        stepIdx = (uint8_t)((stepIdx + 1U) % (sizeof(simChrgStates) / sizeof(simChrgStates[0])));
    }

    tickCount = (uint8_t)((tickCount + 1U) % 20U);
}

void AppMgrSimTick(void)
{
    SimUpdateBattery();

    if(GetActiveScreenId() != UI_THPY_RUN_SCREEN)
    {
        return;
    }

    thpy_status_t status = { 0 };
    ThpyMgrGetTherapyStatus(&status);

    /* ON/OFF phase switching for CYCLIC and VARIABLE modes. */
    if(simApp.hasOnOffPhases && !simApp.isPaused && (status.remTimeS == 0))
    {
        const thpy_config_t *cfg = ThpyConfigGet();
        thpy_req_t req = { 0 };
        req.type           = THPY_TYPE_CONTINUOUS;
        req.hasTherapyTime = true;

        if(simApp.isOnPhaseActive)
        {
            simApp.isOnPhaseActive = false;
            req.targetPressure     = (float)simApp.minPressureMmHg;
            req.therapyTimeS       = (int32_t)cfg->offTimeSec;
        }
        else
        {
            simApp.isOnPhaseActive = true;
            req.targetPressure     = (float)cfg->maxPressureMmHg;
            req.therapyTimeS       = (int32_t)cfg->onTimeSec;
        }

        ThpyMgrRunTherapy(&req);
    }

    static uint8_t simTickDiv = 0U;
    static uint32_t simRunTimeS = 0U;
    if(simApp.isPaused || (status.cmd == THPY_CMD_PAUSE) || (status.type == THPY_TYPE_NONE))
    {
        simTickDiv = 0U;
        if(status.type == THPY_TYPE_NONE)
        {
            simRunTimeS = 0U;
        }
    }
    else if(!simApp.hasOnOffPhases)
    {
        simTickDiv++;
        if(simTickDiv >= 10U)
        {
            simTickDiv = 0U;
            simRunTimeS++;
        }
    }

    uint32_t displayTimeS = simApp.hasOnOffPhases
                            ? ((status.remTimeS > 0) ? (uint32_t)status.remTimeS : 0U)
                            : simRunTimeS;
    ThpyRunUpdateStatus(&status, displayTimeS);
}
