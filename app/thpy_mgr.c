/*
 * thpy_mgr.c
 *
 *  Created on: Feb 17, 2025
 *      Author: Mahesh Murty
 *
 * Revised: single-MCU direct-call architecture.
 *
 * - stateLock  (recursive mutex): protects thpyObj state.
 * - statusLock (mutex):           protects thpyStatus thpyStatusshot.
 * - ThpyMgrTask runs at 100 ms, calls algo RunCtrlLoop under stateLock,
 *   then thpyStatusshots status under statusLock.
 */

#include "thpy_mgr.h"
#include "bsp/board.h"
#include "app_hal/app_hal_delay.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "timers.h"
#include "app_utils/trice/trice.h"
#include "app_utils/assert/app_assert.h"
#include "thpy_base.h"
#include "snsr_mgr.h"

#define PER_TIMER_INT_MS    100

/* ---------------------------------------------------------------------------
 * Private state
 * --------------------------------------------------------------------------- */
typedef struct _thpy_mgr_state_t
{
    thpy_class_t      thpyObj;
    plantData_t       snsrData;
    thpy_status_t     thpyStatus;   /* Snapshot updated every 100 ms */

    SemaphoreHandle_t stateLock;    /* Recursive: protects thpyObj */
    SemaphoreHandle_t statusLock;   /* Non-recursive: protects thpyStatus    */
    SemaphoreHandle_t timerOvfSem;
    TimerHandle_t     perTimer;
    TaskHandle_t      taskHandle;
} thpy_mgr_state_t;

static thpy_mgr_state_t svcState;

/* ---------------------------------------------------------------------------
 * Internal helpers
 * --------------------------------------------------------------------------- */
static void AcquireStateLock(void)
{
    BaseType_t ok = xSemaphoreTakeRecursive(svcState.stateLock, pdMS_TO_TICKS(2000));
    APP_ASSERT(ok == pdTRUE);
}

static void ReleaseStateLock(void)
{
    xSemaphoreGiveRecursive(svcState.stateLock);
}

static void AcquireStatusLock(void)
{
    BaseType_t ok = xSemaphoreTake(svcState.statusLock, pdMS_TO_TICKS(2000));
    APP_ASSERT(ok == pdTRUE);
}

static void ReleaseStatusLock(void)
{
    xSemaphoreGive(svcState.statusLock);
}

static void PerTimerOvfEvt(TimerHandle_t xTimer)
{
    (void)xTimer;
    xSemaphoreGive(svcState.timerOvfSem);
}

/* Builds and writes the thpyStatus thpyStatusshot — called with stateLock held. */
static void UpdateStatusthpyStatusshot(void)
{
    thpy_status_t thpyStatus = { 0 };

    thpyStatus.vacuumPressure = svcState.snsrData.vacuumPressure;
    thpyStatus.batteryV       = svcState.snsrData.batV;
    SnsrMgrGetBatChrgSts(&thpyStatus.batteryChrgSts);

    if(IsThpyInit(&svcState.thpyObj))
    {
        thpyStatus.type           = svcState.thpyObj.type;
        thpyStatus.cmd            = svcState.thpyObj.GetThpyCmd(&svcState.thpyObj);
        thpyStatus.targetPressure = svcState.thpyObj.GetPressureSp(&svcState.thpyObj);
        thpyStatus.fault          = svcState.thpyObj.GetFaults(&svcState.thpyObj);
        thpyStatus.remTimeS       = svcState.thpyObj.GetRemTime(&svcState.thpyObj);
        thpyStatus.leakPercent    = svcState.thpyObj.GetLeakPercent(&svcState.thpyObj);
    }
    else
    {
        thpyStatus.type           = THPY_TYPE_NONE;
        thpyStatus.cmd            = THPY_CMD_STOP;
        thpyStatus.targetPressure = 0;
        thpyStatus.fault          = THPY_FAULT_NONE;
        thpyStatus.remTimeS       = 0;
        thpyStatus.leakPercent    = 0;
    }

    AcquireStatusLock();
    svcState.thpyStatus = thpyStatus;
    ReleaseStatusLock();
}

/* ---------------------------------------------------------------------------
 * ThpyMgr task — 100 ms periodic
 * --------------------------------------------------------------------------- */
static void ThpyMgrTask(void *args)
{
    (void)args;

    BaseType_t status = xTimerStart(svcState.perTimer, pdMS_TO_TICKS(100));
    APP_ASSERT(status == pdPASS);

    const uint32_t semWaitTicks = pdMS_TO_TICKS(PER_TIMER_INT_MS + 10);

    while(1)
    {
        status = xSemaphoreTake(svcState.timerOvfSem, semWaitTicks);
        APP_ASSERT(status == pdTRUE);

        SnsrMgrReadPlantData(&svcState.snsrData);

        AcquireStateLock();

        if(IsThpyInit(&svcState.thpyObj))
        {
            svcState.thpyObj.RunCtrlLoop(&svcState.thpyObj, &svcState.snsrData);
        }

        UpdateStatusthpyStatusshot();

        ReleaseStateLock();
    }
}

/* ---------------------------------------------------------------------------
 * Public API
 * --------------------------------------------------------------------------- */
int8_t ThpyMgrInit(void)
{
    BaseType_t status;

    svcState.stateLock = xSemaphoreCreateRecursiveMutex();
    if(svcState.stateLock == NULL)
    {
        return APP_ERR_NO_MEM;
    }

    svcState.statusLock = xSemaphoreCreateMutex();
    if(svcState.statusLock == NULL)
    {
        return APP_ERR_NO_MEM;
    }

    svcState.timerOvfSem = xSemaphoreCreateBinary();
    if(svcState.timerOvfSem == NULL)
    {
        return APP_ERR_NO_MEM;
    }

    svcState.thpyObj.lock = xSemaphoreCreateMutex();
    if(svcState.thpyObj.lock == NULL)
    {
        return APP_ERR_NO_MEM;
    }

    svcState.perTimer = xTimerCreate("THPY-TIMER",
                                     pdMS_TO_TICKS(PER_TIMER_INT_MS),
                                     pdTRUE, NULL, PerTimerOvfEvt);
    if(svcState.perTimer == NULL)
    {
        return APP_ERR_NO_MEM;
    }

    status = xTaskCreate(ThpyMgrTask, "THPYMGR",
                         THERAPY_MGR_STACK_SIZE, NULL,
                         THERAPY_MGR_PRIORITY, &svcState.taskHandle);
    if(status != pdPASS)
    {
        return APP_ERR_NO_MEM;
    }

    return APP_ERR_NONE;
}

int8_t ThpyMgrRunTherapy(const thpy_req_t *req)
{
    int8_t retVal;

    if(req == NULL)
    {
        return APP_ERR_INV_ARG;
    }

    AcquireStateLock();

    /* Stop any currently running therapy. */
    if(IsThpyInit(&svcState.thpyObj))
    {
        svcState.thpyObj.DeInit(&svcState.thpyObj);
    }

    /* All UI therapy modes route through THPY_TYPE_CONTINUOUS at algo level. */
    svcState.thpyObj.type = THPY_TYPE_CONTINUOUS;

    svcState.thpyObj.thpyDurationS = req->hasTherapyTime ? req->therapyTimeS : -1;

    retVal = ThpyInit(&svcState.thpyObj);

    if(retVal == APP_ERR_NONE)
    {
        svcState.thpyObj.SetPressureSp(&svcState.thpyObj, req->targetPressure);
    }

    ReleaseStateLock();

    return retVal;
}

int8_t ThpyMgrStopTherapy(void)
{
    int8_t retVal = APP_ERR_NONE;

    AcquireStateLock();

    if(IsThpyInit(&svcState.thpyObj))
    {
        retVal = svcState.thpyObj.DeInit(&svcState.thpyObj);
    }

    ReleaseStateLock();

    return retVal;
}

int8_t ThpyMgrPauseTherapy(void)
{
    int8_t retVal = APP_ERR_INV_STATE;

    AcquireStateLock();

    if(IsThpyInit(&svcState.thpyObj))
    {
        retVal = svcState.thpyObj.PauseThpy(&svcState.thpyObj);
    }

    ReleaseStateLock();

    return retVal;
}

int8_t ThpyMgrResumeTherapy(void)
{
    int8_t retVal = APP_ERR_INV_STATE;

    AcquireStateLock();

    if(IsThpyInit(&svcState.thpyObj))
    {
        retVal = svcState.thpyObj.ResumeThpy(&svcState.thpyObj);
    }

    ReleaseStateLock();

    return retVal;
}

int8_t ThpyMgrGetTherapyStatus(thpy_status_t *out)
{
    if(out == NULL)
    {
        return APP_ERR_INV_ARG;
    }

    AcquireStatusLock();
    *out = svcState.thpyStatus;
    ReleaseStatusLock();

    return APP_ERR_NONE;
}

void ThpyMgrPrintDiags(void)
{
    if(svcState.taskHandle != NULL)
    {
        uint32_t space = uxTaskGetStackHighWaterMark(svcState.taskHandle) * sizeof(StackType_t);
        trice32(iD(5102), "dbg: diag: THPYMGR stack rem = %d \n", space);
    }
}
