/*
 * app_mgr.c
 *
 *  Created on: Feb 17, 2025
 *      Author: Mahesh Murty
 *
 * Revised: single-MCU, direct ThpyMgr API calls.
 *
 * AppMgr is responsible for:
 *   - Boot sequence (boot screen → select screen)
 *   - Building thpy_req_t from thpy_config_t and calling ThpyMgrRunTherapy()
 *   - ON/OFF phase switching for CYCLIC and VARIABLE modes (100 ms task loop)
 *   - Polling ThpyMgrGetTherapyStatus() and pushing update to run screen
 *   - Power management (battery, power jack)
 */

#include "app_mgr.h"
#include "gui_mgr.h"
#include "gui_mgr/screenhandler.h"
#include "gui_mgr/screens/thpy_config_screen.h"
#include "gui_mgr/screens/thpy_run_screen.h"
#include "thpy_mgr.h"
#include "FreeRTOS.h"
#include "task.h"
#include "bsp/board.h"
#include "snsr_mgr.h"
#include "app_hal/app_hal_delay.h"

#include "../app_utils/trice/trice.h"
#include "../utilities/eeprom_emulation/core/eeprom_emul_core.h"
#include "generated/utilities/mx_eeprom_emulation_app.h"

/* ---------------------------------------------------------------------------
 * Compile-time options
 * --------------------------------------------------------------------------- */
#define ENABLE_FLASH_BIT_CLEAR          0

/* Disabling for this application, All power is managed by the power button */
#define DISABLE_POWER_SEQUENCING        1

#define FLASH_VAR_ADDRESS               0x0001

#define POWER_SW_PRESS_THRESH           30      // 3 secs
#define POWER_JACK_DET_THRESH           20      // 2 secs

#define BATTERY_VOLTAGE_THRESH          9.2f
#define BATTERY_NOT_PRESENT_THRESH_MS   120

#define BATTERY_ADC_OFFSET              0.055f
#define BATTERY_MAX_VOLTAGE             12.0
#define GET_BATTERY_PERCENT(x)          ((x / BATTERY_MAX_VOLTAGE) * 100)
#define BOOT_SCR_DURATION_MS            5000U
#define APP_MGR_LOOP_PERIOD_MS          100U
#define BAT_UI_UPDATE_TICKS             5U      /* 500 ms */
#define BAT_CHRG_DET_THRESH             3U      /* 300 ms */
#define WARN_BEEP_ON_TICKS              3U      /* 300 ms ON */
#define WARN_BEEP_OFF_TICKS             7U      /* 700 ms OFF */
#define WARN_BEEP_PULSE_TICKS           (WARN_BEEP_ON_TICKS + WARN_BEEP_OFF_TICKS)
#define WARN_BEEP_COUNT                 5U
#define WARN_BEEP_PHASE_TICKS           (WARN_BEEP_COUNT * WARN_BEEP_PULSE_TICKS)
#define WARN_SILENCE_TICKS              300U    /* 30 s OFF (300 * 100 ms) */
#define WARN_CYCLE_TOTAL_TICKS          (WARN_BEEP_PHASE_TICKS + WARN_SILENCE_TICKS)

/* ---------------------------------------------------------------------------
 * Private state
 * --------------------------------------------------------------------------- */
typedef struct _app_mgr_state_t
{
    thpy_type_t   activeMode;        /* UI-level mode for phase switching */
    bool          hasOnOffPhases;    /* true for CYCLIC and VARIABLE      */
    bool          isOnPhaseActive;   /* Current ON/OFF phase              */
    bool          isPaused;          /* Therapy paused by user            */
    volatile bool triggerLowBatStartAlarm; /* Triggered when START blocked on low bat */
    uint16_t      lowBatStartAlarmTicks;   /* Remaining ticks for START block alarm   */
    uint16_t      offTimeSec;        /* OFF phase duration                */
    int16_t       minPressureMmHg;   /* Variable: min pressure setpoint   */
    uint32_t      thpyRunTimeS;      /* Continuous therapy elapsed time   */
    TickType_t    runTimeTicks;      /* Tick anchor for 1 s run timer     */
} app_mgr_state_t;

static TaskHandle_t     taskHandle;
static app_mgr_state_t  appState;
static uint8_t          enFlashRead = 0;

static ee_object_t eeObj = {};
static int8_t Board_FlashRead(uint32_t *data);
static int8_t Board_FlashWrite(uint32_t data);
/* ---------------------------------------------------------------------------
 * Private functions — board / power management
 * --------------------------------------------------------------------------- */
static int8_t BoardPowerCtrl(bool en)
{
    static int8_t state = -1;

    if(state == en)
        return APP_ERR_NONE;

    if(en)
    {
        trice(iD(4944), "dbg: APP-MGR : Board Power ON\n");
        Board_CtrlDisplayBacklight(1);
        APPHAL_Delay(100);
        Board_LedPwrOnCtrl(1);
    }
    else
    {
        trice(iD(5326), "dbg: APP-MGR : Board Power OFF\n");
        Board_LedPwrOnCtrl(0);
        Board_EnableBoostConv(0);
        Board_CtrlDisplayBacklight(0);
    }

    state = en;
    return APP_ERR_NONE;
}

#if(DISABLE_POWER_SEQUENCING != 1)
static int8_t BatteryMonitoring(bool en)
{
    float batV = 0;
    uint32_t uvCutoffSensed = 1;
    Board_FlashRead(&uvCutoffSensed);
    trice32(iD(2337), "dbg: APP-MGR : uvCutoff State : %d\n", uvCutoffSensed);

    if(en && uvCutoffSensed)
    {
        SnsrMgrGetBatV(&batV);
        batV -= BATTERY_ADC_OFFSET;

        if(batV < BATTERY_VOLTAGE_THRESH)
        {
            trice(iD(6275), "dbg: APP-MGR : Battery under cutOff voltage\n");
            Board_EnableBoostConv(0);
            Board_FlashWrite(0);
            enFlashRead = 1;
        }
        else
        {
            trice(iD(3714), "dbg: APP-MGR : Battery greater than cutOff voltage \n");
            Board_EnableBoostConv(1);
        }
    }

    return APP_ERR_NONE;
}

static int8_t PollPowerJack(uint8_t *prevState, uint8_t *status)
{
    static uint8_t jackCtr = 0;
    uint8_t curState = 0;
    uint32_t uvCutoffSensed = 1;

    if(curState == *prevState)
    {
        jackCtr++;
    }
    else
    {
        jackCtr = 1;
        *prevState = curState;
    }

    if(jackCtr > POWER_JACK_DET_THRESH)
    {
        jackCtr = 0;
        Board_FlashRead(&uvCutoffSensed);

        if(curState)
        {
            if(*status || (!uvCutoffSensed))
            {
                trice(iD(1183), "dbg: APP-MGR : Jack Detected\n");
                *status = 0;
                Board_EnableBoostConv(0);
                Board_FlashWrite(1);
            }
        }
        else
        {
            if(!(*status))
            {
                trice(iD(7697), "dbg: APP-MGR : Jack not Detected\n");
                *status = 1;
            }
        }
    }
    return APP_ERR_NONE;
}
#endif

static int8_t Board_EEInit(void)
{
    ee_status eeStatus = EE_OK;
    eeObj.crc_object = EEPROM_EMULATION_CRC_HANDLE();
    eeObj.f_object = EEPROM_EMULATION_FLASH_HANDLE();
    eeObj.time_object = NULL;

    if(HAL_FLASH_ITF_Unlock(HAL_FLASH) != HAL_OK)
    {
        return APP_ERR_STHAL;
    }

    eeStatus = EE_Init(&eeObj, EE_FORCED_ERASE);

    if(HAL_FLASH_ITF_Lock(HAL_FLASH) != HAL_OK)
    {
        return APP_ERR_STHAL;
    }

    if(eeStatus != EE_OK)
    {
        return APP_ERR_STHAL;
    }

    return APP_ERR_NONE;
}

static int8_t Board_FlashRead(uint32_t *data)
{
    ee_status eeStatus = EE_OK;
    uint16_t readAddress = FLASH_VAR_ADDRESS;

    if(data == NULL)
    {
        return APP_ERR_INV_ARG;
    }

    if(HAL_FLASH_ITF_Unlock(HAL_FLASH) != HAL_OK)
    {
        return APP_ERR_STHAL;
    }

    eeStatus = EE_ReadVariable32bits(readAddress, data);

    if(HAL_FLASH_ITF_Lock(HAL_FLASH) != HAL_OK)
    {
        return APP_ERR_STHAL;
    }

    if(eeStatus != EE_OK)
    {
        return APP_ERR_STHAL;
    }

    return APP_ERR_NONE;
}

static int8_t Board_FlashWrite(uint32_t data)
{
    ee_status eeStatus = EE_OK;
    uint16_t writeAddress = FLASH_VAR_ADDRESS;

    if(HAL_FLASH_ITF_Unlock(HAL_FLASH) != HAL_OK)
    {
        return APP_ERR_STHAL;
    }

    eeStatus = EE_WriteVariable32bits(writeAddress, data);

    if(HAL_FLASH_ITF_Lock(HAL_FLASH) != HAL_OK)
    {
        return APP_ERR_STHAL;
    }

    if(eeStatus != EE_OK)
    {
        return APP_ERR_STHAL;
    }

    return APP_ERR_NONE;
}

/* ---------------------------------------------------------------------------
 * ON/OFF phase switching for CYCLIC / VARIABLE (called in AppMgrTask loop)
 * --------------------------------------------------------------------------- */
static void HandleOnOffPhases(const thpy_status_t *status)
{
    if(!appState.hasOnOffPhases || appState.isPaused)
    {
        return;
    }

    /* remTimeS == 0 signals the current phase has completed. */
    if(status->remTimeS != 0)
    {
        return;
    }

    const thpy_config_t *cfg = ThpyConfigGet();

    if(appState.isOnPhaseActive)
    {
        /* ON phase done → start OFF phase at min pressure (or 0 for CYCLIC). */
        appState.isOnPhaseActive = false;

        thpy_req_t req = { 0 };
        req.type           = THPY_TYPE_CONTINUOUS;
        req.targetPressure = (float)appState.minPressureMmHg;
        req.hasTherapyTime = true;
        req.therapyTimeS   = (int32_t)cfg->offTimeSec;

        trice32(iD(4355), "dbg: APP-MGR : Therapy phase OFF target=%d dur=%d\n",
                (int32_t)appState.minPressureMmHg, (int32_t)cfg->offTimeSec);
        ThpyMgrRunTherapy(&req);
    }
    else
    {
        /* OFF phase done → start ON phase again. */
        appState.isOnPhaseActive = true;

        thpy_req_t req = { 0 };
        req.type           = THPY_TYPE_CONTINUOUS;
        req.targetPressure = (float)cfg->maxPressureMmHg;
        req.hasTherapyTime = true;
        req.therapyTimeS   = (int32_t)cfg->onTimeSec;

        trice32(iD(3164), "dbg: APP-MGR : Therapy phase ON target=%d dur=%d\n",
                (int32_t)cfg->maxPressureMmHg, (int32_t)cfg->onTimeSec);
        ThpyMgrRunTherapy(&req);
    }
}

/* Run 5-beep / 30 s silent warning cycle while active; reset when inactive. */
static bool RunWarningBeepCycle(bool isActive, uint16_t *tickCount)
{
    if(!isActive)
    {
        *tickCount = 0U;
        return false;
    }

    bool beepOn = false;
    if(*tickCount < WARN_BEEP_PHASE_TICKS)
    {
        beepOn = ((*tickCount % WARN_BEEP_PULSE_TICKS) < WARN_BEEP_ON_TICKS);
    }

    *tickCount = (uint16_t)((*tickCount + 1U) % WARN_CYCLE_TOTAL_TICKS);
    return beepOn;
}

/* Periodic buzzer pattern while battery voltage is at or below threshold. */
static bool LowBatteryVoltageWarning(float batV, bool suppress)
{
    static uint16_t tickCount = 0U;

    return RunWarningBeepCycle((!suppress && (batV <= BATTERY_VOLTAGE_THRESH)), &tickCount);
}

/* Periodic buzzer pattern while THPY_FAULT_PIPE_LEAKING or THPY_FAULT_CANISTER_FULL is active. */
static bool PipeLeakWarning(thpy_fault_t fault)
{
    static uint16_t tickCount = 0U;
    bool isFaultActive = (fault == THPY_FAULT_PIPE_LEAKING) || (fault == THPY_FAULT_CANISTER_FULL);

    return RunWarningBeepCycle(isFaultActive, &tickCount);
}

/* Immediate 5-beep warning cycle when therapy START is blocked by low battery. */
static bool LowBatStartWarning(bool *isActiveOut)
{
    static uint16_t tickCount = 0U;

    if(appState.triggerLowBatStartAlarm)
    {
        appState.triggerLowBatStartAlarm = false;
        appState.lowBatStartAlarmTicks   = WARN_BEEP_PHASE_TICKS;
        tickCount                        = 0U;
    }

    bool isActive = (appState.lowBatStartAlarmTicks > 0U);
    if(isActive)
    {
        appState.lowBatStartAlarmTicks--;
    }

    if(isActiveOut != NULL)
    {
        *isActiveOut = isActive;
    }

    return RunWarningBeepCycle(isActive, &tickCount);
}

/* Poll switch, low battery, and pipe leak events and drive buzzer PWM. */
static void PollBuzzerEvents(float batV, thpy_fault_t activeFault)
{
    bool swBeep            = GuiMgrIsKeyPressed();
    bool lowBatStartActive = false;
    bool lowBatStartBeep   = LowBatStartWarning(&lowBatStartActive);
    bool lowBatBeep        = LowBatteryVoltageWarning(batV, lowBatStartActive);
    bool leakBeep          = PipeLeakWarning(activeFault);

    Board_CtrlBuzzerPWM((swBeep || lowBatBeep || leakBeep || lowBatStartBeep) ? 1U : 0U);
}

/* Poll charger IC status pins with consecutive-sample debounce. */
static bool PollBatteryChargingSt(void)
{
    static uint8_t chrgCtr = 0U;
    static uint8_t prevRawState = 0U;
    static uint8_t debouncedState = 0U;
    uint8_t curState = 0U;

    if(SnsrMgrGetBatChrgSts(&curState) != APP_ERR_NONE)
    {
        return (debouncedState != 0U);
    }

    if(curState == prevRawState)
    {
        if(chrgCtr < BAT_CHRG_DET_THRESH)
        {
            chrgCtr++;
        }
    }
    else
    {
        chrgCtr = 1U;
        prevRawState = curState;
    }

    if(chrgCtr >= BAT_CHRG_DET_THRESH)
    {
        chrgCtr = 0U;
        if(curState != debouncedState)
        {
            debouncedState = curState;
            if(debouncedState != 0U)
            {
                trice(iD(2521), "dbg: APP-MGR : Charger Connected\n");
            }
            else
            {
                trice(iD(6472), "dbg: APP-MGR : Charger Disconnected\n");
            }
        }
    }

    return (debouncedState != 0U);
}

/* Read battery voltage and charging status, and update Battery UI */
static void PollAndUpdateBatteryUI(float *batV)
{
	if(batV == NULL)
		return;

	static uint8_t batUiTickCount = 0U;
    bool isCharging = PollBatteryChargingSt();
    SnsrMgrGetBatV(batV);
	if(batUiTickCount == 0U)
	{
		UIUpdateBattery(*batV, isCharging);
	}
	batUiTickCount = (uint8_t)((batUiTickCount + 1U) % BAT_UI_UPDATE_TICKS);
}

/* Get therapy status and update UI */
static void PollAndUpdateThpyStatus(thpy_fault_t *fault)
{
	if(fault == NULL)
		return;

	/* Poll therapy status and update run screen if active. */
	if(GetActiveScreenId() == UI_THPY_RUN_SCREEN)
	{
		thpy_status_t status = { 0 };
		ThpyMgrGetTherapyStatus(&status);
		if(status.fault == THPY_FAULT_CANISTER_FULL)
		{
			appState.isPaused = (status.cmd == THPY_CMD_PAUSE);
		}

		/* Single RTOS tick-difference timer for Continuous mode (matches appmgr_ref). */
		TickType_t currTicks = xTaskGetTickCount();
		if(appState.isPaused || (status.cmd == THPY_CMD_PAUSE) || (status.type == THPY_TYPE_NONE))
		{
			appState.runTimeTicks = currTicks;
		}
		else if(!appState.hasOnOffPhases && ((currTicks - appState.runTimeTicks) >= pdMS_TO_TICKS(1000)))
		{
			appState.runTimeTicks += pdMS_TO_TICKS(1000);
			appState.thpyRunTimeS++;
		}

		HandleOnOffPhases(&status);

		/* Display count-down (remTimeS) for Cyclic / Variable, count-up for Continuous. */
		uint32_t displayTimeS = appState.hasOnOffPhases
		                        ? ((status.remTimeS > 0) ? (uint32_t)status.remTimeS : 0U)
		                        : appState.thpyRunTimeS;
		ThpyRunUpdateStatus(&status, displayTimeS);
		*fault = status.fault;
	}
	else
	{
		*fault = THPY_FAULT_NONE;
	}
}

/* ---------------------------------------------------------------------------
 * AppMgr task
 * --------------------------------------------------------------------------- */
static void AppMgrTask(void *args)
{
    (void)args;

    Board_EnableBatVDiv(1);
    /** TODO: Make use of conditional compilation variable to disable EE. */
//    Board_EEInit();

#if(ENABLE_FLASH_BIT_CLEAR == 1)
    Board_FlashWrite(0);
#endif

#if(DISABLE_POWER_SEQUENCING == 1)
    BoardPowerCtrl(1);
    APPHAL_Delay(1000);
#else
    uint8_t isDeviceOn    = 0;
	uint8_t isRunningOnBat = 0;
	uint8_t tempJackSt    = 0;
	uint32_t uvCutoffSensed = 1;

#endif

    /* Wait for GUI manager, show boot screen. */
    while(!GuiMgrIsReady())
    {
        APPHAL_Delay(10);
    }
    UIInit();
    UISelectScreen(UI_BOOT_SCREEN);
    APPHAL_Delay(BOOT_SCR_DURATION_MS);
    UISelectScreen(UI_THPY_SELECT_SCREEN);

    thpy_fault_t activeFault = THPY_FAULT_NONE;
    float batV = (float)BATTERY_MAX_VOLTAGE;

    while(1)
    {

#if(DISABLE_POWER_SEQUENCING != 1)
        if(enFlashRead)
        {
            Board_FlashRead(&uvCutoffSensed);
            isDeviceOn = uvCutoffSensed;
            trice32(iD(3951), "dbg: APP-MGR : Flash flag update, uvCutOff state : %d\n", isDeviceOn);
            enFlashRead = 0;
            BoardPowerCtrl(isDeviceOn);
        }
        PollPowerJack(&tempJackSt, &isRunningOnBat);
        BatteryMonitoring(isRunningOnBat);
#endif

        PollAndUpdateBatteryUI(&batV);
        PollAndUpdateThpyStatus(&activeFault);
        PollBuzzerEvents(batV, activeFault);

        APPHAL_Delay(APP_MGR_LOOP_PERIOD_MS);
    }
}

/* ---------------------------------------------------------------------------
 * Public API
 * --------------------------------------------------------------------------- */
int8_t AppMgrInit(void)
{
    BaseType_t status;

    status = xTaskCreate(AppMgrTask, "APPMGR",
                         APP_MGR_STACK_SIZE, NULL,
                         APP_MGR_PRIORITY, &taskHandle);
    if(status != pdPASS)
    {
        return APP_ERR_NO_MEM;
    }

    return APP_ERR_NONE;
}

int8_t AppMgrStartTherapy(const thpy_config_t *cfg)
{
    if(cfg == NULL)
    {
        return APP_ERR_INV_ARG;
    }

    float batV = 0.0f;
    if((SnsrMgrGetBatV(&batV) == APP_ERR_NONE) && (batV <= BATTERY_VOLTAGE_THRESH))
    {
        appState.triggerLowBatStartAlarm = true;
        trice0(iD(6900), "dbg: APP-MGR : Therapy START blocked - low battery\n");
        return APP_ERR_LOW_BAT;
    }

    thpy_req_t req = { 0 };

    /* All modes use continuous algo. AppMgr handles ON/OFF for CYCLIC/VARIABLE. */
    req.type = THPY_TYPE_CONTINUOUS;

    bool         hasOnOffPhases = false;
    int16_t      minPressMmHg   = 0;
    uint16_t     offTimeSec     = 0U;

    switch(cfg->mode)
    {
        case THPY_SEL_CONTINUOUS:
            req.targetPressure = (float)cfg->pressureMmHg;
            req.hasTherapyTime = false;
            req.therapyTimeS   = -1;
            break;

        case THPY_SEL_CYCLIC:
            req.targetPressure = (float)cfg->maxPressureMmHg;
            req.hasTherapyTime = true;
            req.therapyTimeS   = (int32_t)cfg->onTimeSec;
            hasOnOffPhases     = true;
            minPressMmHg       = 0;
            offTimeSec         = cfg->offTimeSec;
            break;

        case THPY_SEL_VARIABLE:
            req.targetPressure = (float)cfg->maxPressureMmHg;
            req.hasTherapyTime = true;
            req.therapyTimeS   = (int32_t)cfg->onTimeSec;
            hasOnOffPhases     = true;
            minPressMmHg       = cfg->minPressureMmHg;
            offTimeSec         = cfg->offTimeSec;
            break;

        default:
            return APP_ERR_INV_ARG;
    }

    /* Disable phase switching before starting so AppMgrTask cannot switch on stale status. */
    appState.hasOnOffPhases = false;

    trice32(iD(3883), "dbg: APP-MGR : Therapy START mode=%d target=%d\n",
            (int32_t)cfg->mode, (int32_t)req.targetPressure);
    int8_t ret = ThpyMgrRunTherapy(&req);
    if(ret == APP_ERR_NONE)
    {
        appState.activeMode      = req.type;
        appState.hasOnOffPhases  = hasOnOffPhases;
        appState.minPressureMmHg = minPressMmHg;
        appState.offTimeSec      = offTimeSec;
        appState.isOnPhaseActive = true;
        appState.isPaused        = false;
        appState.thpyRunTimeS    = 0U;
        appState.runTimeTicks    = xTaskGetTickCount();
    }

    return ret;
}

int8_t AppMgrPauseTherapy(void)
{
    int8_t ret = ThpyMgrPauseTherapy();
    if(ret == APP_ERR_NONE)
    {
        appState.isPaused = true;
        trice0(iD(4759), "dbg: APP-MGR : Therapy PAUSE\n");
    }
    return ret;
}

int8_t AppMgrResumeTherapy(void)
{
    int8_t ret = ThpyMgrResumeTherapy();
    if(ret == APP_ERR_NONE)
    {
        appState.isPaused     = false;
        appState.runTimeTicks = xTaskGetTickCount();
        trice0(iD(6352), "dbg: APP-MGR : Therapy RESUME\n");
    }
    return ret;
}

int8_t AppMgrStopTherapy(void)
{
    appState.hasOnOffPhases  = false;
    appState.isOnPhaseActive = false;
    appState.isPaused        = false;
    trice0(iD(2647), "dbg: APP-MGR : Therapy STOP\n");
    return ThpyMgrStopTherapy();
}

void AppMgrPrintDiags(void)
{
    if(taskHandle != NULL)
    {
        uint32_t space = uxTaskGetStackHighWaterMark(taskHandle) * sizeof(StackType_t);
        trice32(iD(2570), "dbg: diag: APPMGR stack rem = %d \n", space);
    }
}
