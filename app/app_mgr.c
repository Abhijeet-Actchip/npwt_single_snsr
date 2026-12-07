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
#define LOW_BAT_BEEP_PERIOD_TICKS       20U     /* 2.0 s period */
#define LOW_BAT_BEEP_ON_TICKS           2U      /* 200 ms ON */
#define PIPE_LEAK_BEEP_PERIOD_TICKS     10U     /* 1.0 s period */
#define PIPE_LEAK_BEEP_ON_TICKS         3U      /* 300 ms ON */

/* ---------------------------------------------------------------------------
 * Private state
 * --------------------------------------------------------------------------- */
typedef struct _app_mgr_state_t
{
    thpy_type_t  activeMode;        /* UI-level mode for phase switching */
    bool         hasOnOffPhases;    /* true for CYCLIC and VARIABLE      */
    bool         isOnPhaseActive;   /* Current ON/OFF phase              */
    bool         isPaused;          /* Therapy paused by user            */
    uint16_t     offTimeSec;        /* OFF phase duration                */
    int16_t      minPressureMmHg;   /* Variable: min pressure setpoint   */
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

        ThpyMgrRunTherapy(&req);
    }
}

/* Poll switches and return true if any switch is pressed. */
static bool PollSwitches(void)
{
    /* True values mean switch not pressed (active-low hardware). */
    bool noSwPressed = (Board_ReadSwDOWN() && Board_ReadSwUP() &&
                        Board_ReadSwLEFT() && Board_ReadSwRIGHT() &&
                        Board_ReadSwENTER());

    return !noSwPressed;
}

/* Periodic buzzer pattern while battery voltage is at or below threshold. */
static bool LowBatteryVoltageWarning(float batV)
{
    static uint8_t tickCount = 0U;

    if(batV > BATTERY_VOLTAGE_THRESH)
    {
        tickCount = 0U;
        return false;
    }

    bool beepOn = (tickCount < LOW_BAT_BEEP_ON_TICKS);
    tickCount = (uint8_t)((tickCount + 1U) % LOW_BAT_BEEP_PERIOD_TICKS);
    return beepOn;
}

/* Periodic buzzer pattern while THPY_FAULT_PIPE_LEAKING is active. */
static bool PipeLeakWarning(thpy_fault_t fault)
{
    static uint8_t tickCount = 0U;

    if(fault != THPY_FAULT_PIPE_LEAKING)
    {
        tickCount = 0U;
        return false;
    }

    bool beepOn = (tickCount < PIPE_LEAK_BEEP_ON_TICKS);
    tickCount = (uint8_t)((tickCount + 1U) % PIPE_LEAK_BEEP_PERIOD_TICKS);
    return beepOn;
}

/* Poll switch, low battery, and pipe leak events and drive buzzer PWM. */
static void PollBuzzerEvents(float batV, thpy_fault_t activeFault)
{
    bool swBeep     = PollSwitches();
    bool lowBatBeep = LowBatteryVoltageWarning(batV);
    bool leakBeep   = PipeLeakWarning(activeFault);

    Board_CtrlBuzzerPWM((swBeep || lowBatBeep || leakBeep) ? 1U : 0U);
}

/* Read battery voltage and update Battery UI */
static void PollAndUpdateBatteryUI(float *batV)
{
	if(batV == NULL)
		return;

	static uint8_t batUiTickCount = 0U;
    SnsrMgrGetBatV(batV);
	if(batUiTickCount == 0U)
	{
		UIUpdateBattery(*batV);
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
		HandleOnOffPhases(&status);
		ThpyRunUpdateStatus(&status);
		*fault = status.fault;
	}
}

/* ---------------------------------------------------------------------------
 * AppMgr task
 * --------------------------------------------------------------------------- */
static void AppMgrTask(void *args)
{
    (void)args;

    Board_EnableBatVDiv(1);
    Board_EEInit();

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

    thpy_req_t req = { 0 };

    /* All modes use continuous algo. AppMgr handles ON/OFF for CYCLIC/VARIABLE. */
    req.type = THPY_TYPE_CONTINUOUS;

    switch(cfg->mode)
    {
        case THPY_SEL_CONTINUOUS:
            req.targetPressure = (float)cfg->pressureMmHg;
            req.hasTherapyTime = false;
            req.therapyTimeS   = -1;
            appState.hasOnOffPhases  = false;
            break;

        case THPY_SEL_CYCLIC:
            req.targetPressure = (float)cfg->maxPressureMmHg;
            req.hasTherapyTime = true;
            req.therapyTimeS   = (int32_t)cfg->onTimeSec;
            appState.hasOnOffPhases  = true;
            appState.minPressureMmHg = 0;
            appState.offTimeSec      = cfg->offTimeSec;
            break;

        case THPY_SEL_VARIABLE:
            req.targetPressure = (float)cfg->maxPressureMmHg;
            req.hasTherapyTime = true;
            req.therapyTimeS   = (int32_t)cfg->onTimeSec;
            appState.hasOnOffPhases  = true;
            appState.minPressureMmHg = cfg->minPressureMmHg;
            appState.offTimeSec      = cfg->offTimeSec;
            break;

        default:
            return APP_ERR_INV_ARG;
    }

    appState.activeMode      = req.type;
    appState.isOnPhaseActive = true;
    appState.isPaused        = false;

    return ThpyMgrRunTherapy(&req);
}

int8_t AppMgrPauseTherapy(void)
{
    int8_t ret = ThpyMgrPauseTherapy();
    if(ret == APP_ERR_NONE)
    {
        appState.isPaused = true;
    }
    return ret;
}

int8_t AppMgrResumeTherapy(void)
{
    int8_t ret = ThpyMgrResumeTherapy();
    if(ret == APP_ERR_NONE)
    {
        appState.isPaused = false;
    }
    return ret;
}

int8_t AppMgrStopTherapy(void)
{
    appState.hasOnOffPhases  = false;
    appState.isOnPhaseActive = false;
    appState.isPaused        = false;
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
