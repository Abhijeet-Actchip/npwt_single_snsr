/*
 * testsuite.c
 *
 *  Created on: 05-Oct-2023
 *      Author: Mahesh Murty
 */

#include "testsuite.h"
#include "FreeRTOS.h"
#include "task.h"
#include "app_hal/app_hal_delay.h"
#include "app/diag_svc.h"
#include "../app_utils/assert/app_assert.h"
#include "../app_utils/trice/trice.h"

#if (RUN_DISPLAY_TEXT_TEST == 1) || (RUN_DISPLAY_BUTTONS_TEST == 1)
#define TEST_TASK_STACK_SIZE		GUI_MGR_STACK_SIZE
#else
#define TEST_TASK_STACK_SIZE		DIAG_SVC_STACK_SIZE
#endif

static inline void StartTestTask(TaskFunction_t taskFn, const char *taskName)
{
	int8_t retVal;
	BaseType_t status;

	/* Required to push logs on UART using trice. */
	retVal = DiagSvcInit();
	APP_ASSERT(retVal == APP_ERR_NONE);

	/* Create test thread task. */
	status = xTaskCreate(taskFn, taskName,
			TEST_TASK_STACK_SIZE, NULL,
			DIAG_SVC_PRIORITY, NULL);
	APP_ASSERT(status == pdPASS);

	/* Start scheduler */
	vTaskStartScheduler();
	APP_ASSERT(0);
}

#if(RUN_VACUUM_MOTOR_TEST == 1)

	static void TestThread(void *args)
	{
		uint8_t duty = 0;

		Board_EnableBatVDiv(1);
		trice0(iD(4744), "dbg: Battery Divider Enabled\n");

		Board_EnableBoostConv(1);
		trice0(iD(4424), "dbg: Boost Converter Enabled\n");

		Board_EnableVacuumMot(1);
		trice0(iD(1887), "dbg: Vacuum Motor Enabled\n");

		Board_CtrlVacuumMot(duty);
		trice8(iD(3327), "dbg: Vacuum Motor Duty Cycle: %d\n", duty);

		while(1)
		{
			duty += 10;
			if(duty > 100)
			{
				duty = 0;
			}

			Board_CtrlVacuumMot(duty);
			trice8(iD(6338), "dbg: Vacuum Motor Duty Cycle: %d\n", duty);

			APPHAL_Delay(5000);
		}
	}

	static void Test_VacuumMotor(void)
	{
		StartTestTask(TestThread, "TEST-VACUMOTOR");
	}

#endif

#if(RUN_SENSOR_TEST == 1)

	static void TestThread(void *args)
	{
		float batV = 0.0f;
		float vacuumPres = 0.0f;

		APPHAL_Delay(1000);

		Board_EnableBatVDiv(1);
		trice0(iD(2058), "dbg: Battery Divider Enabled\n");

		Board_EnableBoostConv(1);
		trice0(iD(3426), "dbg: Boost Converter Enabled\n");

		while(1)
		{
			if(Board_GetBatV(&batV) == APP_ERR_NONE)
			{
				trice32(iD(5104), "dbg: Battery Voltage = %.3f V\n", aFloat(batV));
			}
			else
			{
				trice0(iD(5105), "err: Failed to read Battery Voltage\n");
			}

			if(Board_GetVacuumPres(&vacuumPres) == APP_ERR_NONE)
			{
				trice32(iD(5017), "dbg: Vacuum Pressure = %.2f mmHg\n", aFloat(vacuumPres));
			}
			else
			{
				trice0(iD(5018), "err: Failed to read Vacuum Pressure\n");
			}

			APPHAL_Delay(2000);
		}
	}

	static void Test_Sensor(void)
	{
		StartTestTask(TestThread, "TEST-SENSOR");
	}

#endif

#if(RUN_SWITCHES_TEST == 1)

	static void TestThread(void *args)
	{
		bool swUp, swEnter, swPlus, swDown, swMinus;

		while(1)
		{
			swUp    = Board_ReadSwUP();
			swEnter = Board_ReadSwENTER();
			swPlus  = Board_ReadSwPLUS();
			swDown  = Board_ReadSwDOWN();
			swMinus = Board_ReadSwMINUS();

			trice8(iD(3712), "dbg: Switch UP State: %d\n", swUp);
			trice8(iD(4811), "dbg: Switch ENTER State: %d\n", swEnter);
			trice8(iD(1439), "dbg: Switch PLUS State: %d\n", swPlus);
			trice8(iD(3761), "dbg: Switch DOWN State: %d\n", swDown);
			trice8(iD(6904), "dbg: Switch MINUS State: %d\n", swMinus);

			APPHAL_Delay(3000);
		}
	}

	static void Test_Switches(void)
	{
		StartTestTask(TestThread, "TEST-SWITCHES");
	}

#endif

#if(RUN_GPIO_OUTPUT_TEST == 1)

	static void SetEnablePins(bool en)
	{
		Board_EnableBatVDiv(en);
		Board_EnableVacuumMot(en);
		Board_EnableBoostConv(en);
		Board_EnableDisplayPwr(en);
		Board_CtrlDisplayBacklight(en);
		Board_CtrlValve(en);
		Board_LedPwrOnCtrl(en);
		Board_CtrlBuzzerPWM(en);
	}

	static void TestThread(void *args)
	{
		while(1)
		{
			SetEnablePins(true);
			trice0(iD(7870), "dbg: Enable pins ON (BatVDiv, VacMot, Boost, DispPwr, Backlight, Valve, LedPwrOn)\n");
			APPHAL_Delay(10000);

			SetEnablePins(false);
			trice0(iD(1950), "dbg: Enable pins OFF (BatVDiv, VacMot, Boost, DispPwr, Backlight, Valve, LedPwrOn)\n");
			APPHAL_Delay(10000);
		}
	}

	static void Test_GpioOutput(void)
	{
		StartTestTask(TestThread, "TEST-GPIO-OUTPUT");
	}

#endif

#if(RUN_GPIO_INPUT_TEST == 1)

	static void TestThread(void *args)
	{
		bool di1, di2, di3, di4, di5;
		bool chrgSts, doneSts;

		while(1)
		{
			di1 = Board_ReadSwUP();
			di2 = Board_ReadSwENTER();
			di3 = Board_ReadSwPLUS();
			di4 = Board_ReadSwDOWN();
			di5 = Board_ReadSwMINUS();
			chrgSts = Board_GetBatChrgSts();
			doneSts = Board_GetBatDoneSts();

			trice8(iD(7541), "dbg: Digital Input 1 State: %d\n", di1);
			trice8(iD(2916), "dbg: Digital Input 2 State: %d\n", di2);
			trice8(iD(6213), "dbg: Digital Input 3 State: %d\n", di3);
			trice8(iD(4000), "dbg: Digital Input 4 State: %d\n", di4);
			trice8(iD(7147), "dbg: Digital Input 5 State: %d\n", di5);
			trice8(iD(2986), "dbg: Battery Charge Status: %d\n", chrgSts);
			trice8(iD(2987), "dbg: Battery Done Status: %d\n", doneSts);

			APPHAL_Delay(2000);
		}
	}

	static void Test_GpioInput(void)
	{
		StartTestTask(TestThread, "TEST-GPIO-INPUT");
	}

#endif

#if(RUN_PRESS_REGULATOR_TEST == 1)

#include "app/press_regulator.h"
#include "app/snsr_mgr.h"

#define PRESS_REGULATOR_SETPOINT		-125.0f

	static plantData_t snsrData;

	static void TestThread(void *args)
	{
		float setpoint = PRESS_REGULATOR_SETPOINT;
		trice32(iD(3620), "dbg: Pressure SP = %.2f mmHg\n", aFloat(setpoint));

		Board_EnableBatVDiv(1);
		trice0(iD(6320), "dbg: Battery Divider Enabled...\n");

		Board_EnableBoostConv(1);
		trice0(iD(5846), "dbg: Boost Converter Enabled\n");

		Board_EnableVacuumMot(1);
		trice0(iD(1246), "dbg: Vacuum Motor Enabled\n");

		PressRegEnable(1);
		trice0(iD(1766), "dbg : Pressure Regulator Enabled...\n");

		while(1)
		{
			SnsrMgrReadPlantData(&snsrData);
			trice32(iD(3120), "dbg: Vac Pressure = %0.2f mmHg\n", aFloat(snsrData.vacuumPressure));
			trice32(iD(1106), "dbg: BatV = %0.2f V\n", aFloat(snsrData.batV));
			PressRegRunCtrlLoop(&snsrData, setpoint);
			APPHAL_Delay(100);
		}
	}

	static void Test_PressRegulator(void)
	{
		StartTestTask(TestThread, "TEST-PRESS-REGULATOR");
	}

#endif

#if(RUN_PRESSURE_PER_VOLTAGE_TEST == 1)

#define VACUUM_MOTOR_SPEED				100

	static void TestThread(void *args)
	{
		uint8_t isMotorOn = 1;
		uint8_t vacMotSpeed = VACUUM_MOTOR_SPEED;
		float vacuumPres = 0.0f;

		APPHAL_Delay(1000);

		Board_CtrlValve(0);
		Board_EnableVacuumMot(1);
		trice0(iD(5694), "dbg: Vacuum Motor Enabled \n");
		Board_CtrlVacuumMot(vacMotSpeed);
		trice8(iD(4099), "dbg: Vacuum Motor Duty: %d\n", vacMotSpeed);

		while(1)
		{
			Board_GetVacuumPres(&vacuumPres);
			trice32(iD(4066), "dbg: Vacuum Motor Pressure = %.2f mmHg\n", aFloat(vacuumPres));

			APPHAL_Delay(5000);
			if(isMotorOn)
			{
				Board_CtrlVacuumMot(0);
				trice0(iD(6568), "dbg: Vacuum Motor Stopped\n");

				Board_EnableVacuumMot(0);
				isMotorOn = 0;
			}
		}
	}

	static void Test_PressPerVoltage(void)
	{
		StartTestTask(TestThread, "TEST-PRESS-PER-VOLTAGE");
	}

#endif

#if (RUN_FLASH_WRITE_TEST == 1)

#include "utilities/eeprom_emulation/core/eeprom_emul_core.h"
#include "generated/utilities/mx_eeprom_emulation_app.h"

#define FLASH_VAR_ADDRESS			0x0001
#define FLASH_VAR_VALUE				1

	static uint16_t VarAddress = FLASH_VAR_ADDRESS;
	static uint32_t VarValue = FLASH_VAR_VALUE, readValue;
	static ee_object_t testEeObj;

	static void TestThread(void *args)
	{
		ee_status eeStatus = EE_OK;

		testEeObj.crc_object = EEPROM_EMULATION_CRC_HANDLE();
		testEeObj.f_object = EEPROM_EMULATION_FLASH_HANDLE();
		testEeObj.time_object = NULL;

		/* Unlock the Flash Program Erase controller */
		if(HAL_FLASH_ITF_Unlock(HAL_FLASH) != HAL_OK)
		{
			APP_ASSERT(0);
		}

		trice(iD(2036), "dbg: Flash Unlock\n");

		eeStatus = EE_Init(&testEeObj, EE_FORCED_ERASE);
		if(eeStatus != EE_OK)
		{
			(void)HAL_FLASH_ITF_Lock(HAL_FLASH);
			APP_ASSERT(0);
		}

		trice(iD(3089), "dbg: EE Init\n");

		eeStatus = EE_WriteVariable32bits(VarAddress, VarValue);
		if(eeStatus == EE_OK)
		{
			eeStatus = EE_ReadVariable32bits(VarAddress, &readValue);
		}

		/* Lock the Flash Program Erase controller */
		(void)HAL_FLASH_ITF_Lock(HAL_FLASH);

		if((eeStatus != EE_OK) || (VarValue != readValue))
		{
			APP_ASSERT(0);
		}

		while(1)
		{
			trice32(iD(7204), "dbg: Value Written to Flash : %X\n", VarValue);
			trice32(iD(3835), "dbg: Value Read from Flash : %X\n", readValue);
			APPHAL_Delay(2000);
		}
	}

	static void Test_FlashWrite(void)
	{
		StartTestTask(TestThread, "TEST-FLASH-WRITE");
	}

#endif

#if (RUN_FLASH_READ_TEST == 1)

#include "utilities/eeprom_emulation/core/eeprom_emul_core.h"
#include "generated/utilities/mx_eeprom_emulation_app.h"

#define FLASH_VAR_ADDRESS			0x0001

	static uint16_t VarAddress = FLASH_VAR_ADDRESS;
	static ee_object_t testEeObj;

	static void TestThread(void *args)
	{
		uint32_t readValue = 0;
		ee_status eeStatus = EE_OK;

		testEeObj.crc_object = EEPROM_EMULATION_CRC_HANDLE();
		testEeObj.f_object = EEPROM_EMULATION_FLASH_HANDLE();
		testEeObj.time_object = NULL;

		/* Unlock the Flash Program Erase controller */
		if(HAL_FLASH_ITF_Unlock(HAL_FLASH) != HAL_OK)
		{
			APP_ASSERT(0);
		}

		eeStatus = EE_Init(&testEeObj, EE_FORCED_ERASE);
		if(eeStatus != EE_OK)
		{
			(void)HAL_FLASH_ITF_Lock(HAL_FLASH);
			APP_ASSERT(0);
		}

		trice(iD(1487), "dbg: EE Initialized...\n");

		eeStatus = EE_ReadVariable32bits(VarAddress, &readValue);

		/* Lock the Flash Program Erase controller */
		(void)HAL_FLASH_ITF_Lock(HAL_FLASH);

		if(eeStatus != EE_OK)
		{
			APP_ASSERT(0);
		}

		while(1)
		{
			trice32(iD(4120), "dbg: Value Read from Flash : %X\n", readValue);
			APPHAL_Delay(2000);
		}
	}

	static void Test_FlashRead(void)
	{
		StartTestTask(TestThread, "TEST-FLASH-READ");
	}

#endif

#if(RUN_BATTERY_CHARGING_TEST == 1)

#include "app/snsr_mgr.h"

	static void RunChargerDecodeSelfTest(void)
	{
		typedef struct
		{
			bool chrgPin;
			bool donePin;
			bat_chrg_state_t expectedState;
			bool expectedAdapterConn;
		} chrg_test_vec_t;

		static const chrg_test_vec_t vectors[] = {
			{ true,  true,  BAT_CHRG_DISCONNECTED, false },
			{ false, true,  BAT_CHRG_CHARGING,     true  },
			{ true,  false, BAT_CHRG_DONE,         true  },
			{ false, false, BAT_CHRG_FAULT,        true  },
		};

		for(uint32_t i = 0U; i < ARRAY_SIZE(vectors); i++)
		{
			bat_chrg_state_t actual = SnsrMgrDecodeBatChrgState(vectors[i].chrgPin,
			                                                    vectors[i].donePin);
			bool actualConn = (actual != BAT_CHRG_DISCONNECTED);

			APP_ASSERT(actual == vectors[i].expectedState);
			APP_ASSERT(actualConn == vectors[i].expectedAdapterConn);
		}

		trice(iD(4631), "dbg: BAT-TEST : Decoder truth-table self-test PASSED\n");
	}

	static void TestThread(void *args)
	{
		(void)args;
		float batV = 0.0f;
		bool chrgSts = false;
		bool doneSts = false;
		uint8_t isCharging = 0U;
		bat_chrg_state_t chrgDetail = BAT_CHRG_DISCONNECTED;

		RunChargerDecodeSelfTest();

		Board_EnableBatVDiv(1);
		trice(iD(7339), "dbg: Battery Divider Enable\n");

		while(1)
		{
			chrgSts = Board_GetBatChrgSts();
			doneSts = Board_GetBatDoneSts();
			SnsrMgrGetBatChrgDetail(&chrgDetail);
			SnsrMgrGetBatChrgSts(&isCharging);
			Board_GetBatV(&batV);

			trice32(iD(3843), "Battery voltage : %.3f V\n", aFloat(batV));
			trice8(iD(2256), "dbg: BAT-TEST : CHRG_STS=%d DONE_STS=%d\n", chrgSts, doneSts);
			trice8(iD(4252), "dbg: BAT-TEST : State=%d AdapterConnected=%d\n",
			       (uint8_t)chrgDetail, isCharging);

			APPHAL_Delay(3000);
		}
	}

	static void Test_BatteryCharging(void)
	{
		StartTestTask(TestThread, "TEST-BAT-CHARGING");
	}

#endif

#if (RUN_DISPLAY_TEXT_TEST == 1) || (RUN_DISPLAY_BUTTONS_TEST == 1)

#include "app_middlewares/lvgl/lvgl.h"
#include "app_drivers/lv_port_st7789.h"

#define DISP_TEST_LOOP_MS			20U

	static void InitDisplayForTest(void)
	{
		Board_EnableDisplayPwr(1);
		Board_CtrlDisplayBacklight(1);
		lv_init();
		APP_ASSERT(lv_disp_st7789_init() == APP_ERR_NONE);
	}

#endif

#if (RUN_DISPLAY_TEXT_TEST == 1)

	static void TestThread(void *args)
	{
		(void)args;
		InitDisplayForTest();

		lv_obj_t *label = lv_label_create(lv_screen_active());
		lv_label_set_text(label, "NPWT_TEST_DISPLAY");
		lv_obj_center(label);

		while(1)
		{
			lv_timer_handler();
			APPHAL_Delay(DISP_TEST_LOOP_MS);
			lv_tick_inc(DISP_TEST_LOOP_MS);
		}
	}

	static void Test_DisplayText(void)
	{
		StartTestTask(TestThread, "TEST-DISP-TEXT");
	}

#endif

#if (RUN_DISPLAY_BUTTONS_TEST == 1)

/* Adjust if switches are active-high on hardware */
#define DISP_BTN_ACTIVE_STATE		false

	typedef struct
	{
		const char *name;
		bool (*readFn)(void);
		lv_obj_t *label;
		bool prevPressed;
	} disp_btn_state_t;

	static void TestThread(void *args)
	{
		(void)args;
		InitDisplayForTest();

		disp_btn_state_t buttons[] = {
			{ "UP",    Board_ReadSwUP,    NULL, false },
			{ "DOWN",  Board_ReadSwDOWN,  NULL, false },
			{ "ENTER", Board_ReadSwENTER, NULL, false },
			{ "MINUS", Board_ReadSwMINUS, NULL, false },
			{ "PLUS",  Board_ReadSwPLUS,  NULL, false },
		};
		const size_t btnCount = sizeof(buttons) / sizeof(buttons[0]);

		lv_obj_t *cont = lv_obj_create(lv_screen_active());
		lv_obj_set_size(cont, LV_PCT(90), LV_PCT(90));
		lv_obj_set_flex_flow(cont, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_flex_align(cont, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		lv_obj_center(cont);

		for(size_t i = 0U; i < btnCount; i++)
		{
			buttons[i].label = lv_label_create(cont);
			buttons[i].prevPressed = (buttons[i].readFn() == DISP_BTN_ACTIVE_STATE);
			lv_label_set_text_fmt(buttons[i].label, "%s : %s",
			                      buttons[i].name,
			                      buttons[i].prevPressed ? "PRESSED" : "RELEASED");
		}

		while(1)
		{
			for(size_t i = 0U; i < btnCount; i++)
			{
				bool pressed = (buttons[i].readFn() == DISP_BTN_ACTIVE_STATE);
				if(pressed != buttons[i].prevPressed)
				{
					buttons[i].prevPressed = pressed;
					lv_label_set_text_fmt(buttons[i].label, "%s : %s",
					                      buttons[i].name,
					                      pressed ? "PRESSED" : "RELEASED");
				}
			}

			lv_timer_handler();
			APPHAL_Delay(DISP_TEST_LOOP_MS);
			lv_tick_inc(DISP_TEST_LOOP_MS);
		}
	}

	static void Test_DisplayButtons(void)
	{
		StartTestTask(TestThread, "TEST-DISP-BTNS");
	}

#endif

#if (RUN_CAN_FULL_DET_TEST == 1)

#include <math.h>
#include "app/snsr_mgr.h"

/* Pressure regulation tolerances (matching press_regulator.c) */
#define PRESSURE_MIN_TOLERANCE			0.0f
#define PRESSURE_MAX_TOLERANCE			10.0f
#define REG_LOOP_PERIOD_MS				100U

/* Change the therapy setpoint here (mmHg) */
#define TEST_THERAPY_SETPOINT_MMHG		(-60.0f)

/* Overshoot past setpoint that triggers canister-full verification (mmHg) */
#define CANN_OVERSHOOT_TRIG_MMHG		20.0f
/* Max safe vacuum limit during verification probe (mmHg) */
#define CANN_MAX_VACUUM_MMHG			(-220.0f)
/* Minimum rapid pressure rise rate indicating blocked/full canister (mmHg/s) */
#define CANN_FULL_RATE_THRESH_MMHG_S	80.0f
/* Debounce window duration to confirm block and filter partial/transient blocks (ms) */
#define CANN_VERIFY_WINDOW_MS			3000U
/* Number of consecutive 100ms polls required within the debounce window */
#define CANN_DEBOUNCE_SAMPLES			(CANN_VERIFY_WINDOW_MS / REG_LOOP_PERIOD_MS)

typedef enum
{
	CANN_DET_IDLE = 0,
	CANN_DET_VERIFYING,
	CANN_DET_FULL,
} cann_det_state_t;

static bool regEn = false;
static bool holdPress = false;
static cann_det_state_t cannDetState = CANN_DET_IDLE;
static TickType_t verifyStartTick = 0;
static float verifyStartPresMmHg = 0.0f;
static float prevVacPresMmHg = 0.0f;
static uint8_t cannDebounceCnt = 0;

static uint8_t GetMotorSpeed(float setPressure)
{
	return (setPressure > -75.0f) ? 75U : 100U;
}

static void StopMotorAndVent(bool openValve)
{
	Board_EnableVacuumMot(0);
	Board_CtrlVacuumMot(0);
	Board_CtrlValve(openValve ? 1 : 0);
}

static int8_t RegulationLoop(plantData_t *snsrData, float setPressure)
{
	if(snsrData == NULL)
	{
		return APP_ERR_INV_ARG;
	}

	if(!regEn)
	{
		return APP_ERR_NONE;
	}

	float vacPres = snsrData->vacuumPressure;
	/* Positive err means vacuum is stronger (more negative) than setpoint */
	float err = setPressure - vacPres;
	float rateMmHgPerSec = ((prevVacPresMmHg - vacPres) * 1000.0f) / (float)REG_LOOP_PERIOD_MS;
	prevVacPresMmHg = vacPres;

	trice32(iD(7556), "dbg: CAN-TEST: SP=%.2f Vac=%.2f Err=%.2f dP/dt=%.2f mmHg/s\n",
			aFloat(setPressure), aFloat(vacPres), aFloat(err), aFloat(rateMmHgPerSec));

	if(!holdPress)
	{
		if(err >= CANN_OVERSHOOT_TRIG_MMHG)
		{
			/* Large overshoot may indicate reduced volume (full/blocked canister);
			 * enter bounded verification instead of venting immediately. */
			trice32(iD(4261), "dbg: CAN-TEST: Overshoot threshold hit (Err=%.2f >= %.2f), starting verify\n",
					aFloat(err), aFloat(CANN_OVERSHOOT_TRIG_MMHG));
			cannDetState = CANN_DET_VERIFYING;
			verifyStartTick = xTaskGetTickCount();
			verifyStartPresMmHg = vacPres;
			cannDebounceCnt = 0;
			return APP_ERR_NONE;
		}
		else if(err >= (PRESSURE_MAX_TOLERANCE + 5.0f))
		{
			/* Normal overshoot: stop motor and vent */
			StopMotorAndVent(true);
		}
		else if(err <= PRESSURE_MAX_TOLERANCE)
		{
			uint8_t speed = GetMotorSpeed(setPressure);
			Board_EnableVacuumMot(1);
			Board_CtrlVacuumMot(speed);
			Board_CtrlValve(0);
		}
		else
		{
			holdPress = true;
			StopMotorAndVent(false);
		}
	}
	else
	{
		if((err >= (PRESSURE_MIN_TOLERANCE - 15.0f)) && (err <= (PRESSURE_MAX_TOLERANCE + 5.0f)))
		{
			StopMotorAndVent(false);
		}
		else if(err < (PRESSURE_MIN_TOLERANCE - 15.0f))
		{
			holdPress = false;
		}
	}

	return APP_ERR_NONE;
}

static void RunCanisterVerify(plantData_t *snsrData, float setPressure)
{
	uint32_t elapsedMs = (uint32_t)((xTaskGetTickCount() - verifyStartTick) * portTICK_PERIOD_MS);
	float vacPres = snsrData->vacuumPressure;
	float err = setPressure - vacPres;
	float deltaPres = verifyStartPresMmHg - vacPres;
	float avgRateMmHgPerSec = (elapsedMs > 0U) ? ((deltaPres * 1000.0f) / (float)elapsedMs) : 0.0f;
	uint8_t speed = GetMotorSpeed(setPressure);

	/* Keep motor running with valve closed during 1000ms debounce window */
	Board_EnableVacuumMot(1);
	Board_CtrlVacuumMot(speed);
	Board_CtrlValve(0);

	if((vacPres <= CANN_MAX_VACUUM_MMHG) || (err >= CANN_OVERSHOOT_TRIG_MMHG))
	{
		cannDebounceCnt++;
	}
	else
	{
		/* Partial/transient block cleared before debounce window completed */
		cannDebounceCnt = 0;
		cannDetState = CANN_DET_IDLE;
		StopMotorAndVent(true);
		trice32(iD(4566), "dbg: CAN-VERIFY: Partial block cleared at t=%d ms (Vac=%.2f), resuming reg\n",
				elapsedMs, aFloat(vacPres));
		return;
	}

	trice32(iD(6538), "dbg: CAN-VERIFY: t=%d ms cnt=%d/%d Vac=%.2f dP=%.2f rate=%.2f mmHg/s\n",
			elapsedMs, cannDebounceCnt, CANN_DEBOUNCE_SAMPLES,
			aFloat(vacPres), aFloat(deltaPres), aFloat(avgRateMmHgPerSec));

	if((elapsedMs >= CANN_VERIFY_WINDOW_MS) && (cannDebounceCnt >= CANN_DEBOUNCE_SAMPLES))
	{
		if((vacPres <= CANN_MAX_VACUUM_MMHG) || (avgRateMmHgPerSec >= CANN_FULL_RATE_THRESH_MMHG_S))
		{
			cannDetState = CANN_DET_FULL;
			StopMotorAndVent(true);
			trice32(iD(5142), "err: CAN-FULL DETECTED! Vac=%.2f mmHg Rate=%.2f mmHg/s t=%d ms\n",
					aFloat(vacPres), aFloat(avgRateMmHgPerSec), elapsedMs);
		}
		else
		{
			/* Pressure held high without rapid build or max suction; resume regulation */
			cannDetState = CANN_DET_IDLE;
			StopMotorAndVent(true);
			trice32(iD(6958), "dbg: CAN-VERIFY: Normal volume (Rate=%.2f mmHg/s), resuming reg\n",
					aFloat(avgRateMmHgPerSec));
		}
	}
}

static void TestThread(void *args)
{
	(void)args;
	plantData_t snsrData = {0};
	float setPressure = TEST_THERAPY_SETPOINT_MMHG;

	Board_EnableBatVDiv(1);
	trice0(iD(1254), "dbg: CAN-TEST: Battery Divider Enabled\n");

	Board_EnableBoostConv(1);
	trice0(iD(3993), "dbg: CAN-TEST: Boost Converter Enabled\n");

	Board_EnableVacuumMot(1);
	Board_CtrlValve(0);
	regEn = true;
	cannDetState = CANN_DET_IDLE;

	trice32(iD(7580), "dbg: CAN-TEST: Started SP=%.2f mmHg OvershootTrig=%.2f MaxVac=%.2f\n",
			aFloat(setPressure), aFloat(CANN_OVERSHOOT_TRIG_MMHG), aFloat(CANN_MAX_VACUUM_MMHG));

	while(1)
	{
		if(SnsrMgrReadPlantData(&snsrData) != APP_ERR_NONE)
		{
			trice0(iD(7294), "err: CAN-TEST: Failed to read plant sensor data\n");
			StopMotorAndVent(false);
			APPHAL_Delay(REG_LOOP_PERIOD_MS);
			continue;
		}

		switch(cannDetState)
		{
			case CANN_DET_IDLE:
				RegulationLoop(&snsrData, setPressure);
				break;

			case CANN_DET_VERIFYING:
				RunCanisterVerify(&snsrData, setPressure);
				break;

			case CANN_DET_FULL:
				/* Latch motor off and keep valve open until test reset */
				StopMotorAndVent(true);
				trice32(iD(2643), "dbg: CAN-TEST: Latched CANN_DET_FULL Vac=%.2f mmHg\n",
						aFloat(snsrData.vacuumPressure));
				break;

			default:
				cannDetState = CANN_DET_IDLE;
				break;
		}

		APPHAL_Delay(REG_LOOP_PERIOD_MS);
	}
}

static void Test_CannFullDetection(void)
{
	StartTestTask(TestThread, "TEST-CANN-FULL-DET");
}

#endif

void ManualTestRunner(void)
{
	#if (RUN_VACUUM_MOTOR_TEST == 1)
		Test_VacuumMotor();
	#endif

	#if (RUN_SENSOR_TEST == 1)
		Test_Sensor();
	#endif

	#if (RUN_SWITCHES_TEST == 1)
		Test_Switches();
	#endif

	#if (RUN_GPIO_OUTPUT_TEST == 1)
		Test_GpioOutput();
	#endif

	#if (RUN_GPIO_INPUT_TEST == 1)
		Test_GpioInput();
	#endif

	#if (RUN_PRESS_REGULATOR_TEST == 1)
		Test_PressRegulator();
	#endif

	#if (RUN_PRESSURE_PER_VOLTAGE_TEST == 1)
		Test_PressPerVoltage();
	#endif

	#if (RUN_FLASH_WRITE_TEST == 1)
		Test_FlashWrite();
	#endif

	#if (RUN_FLASH_READ_TEST == 1)
		Test_FlashRead();
	#endif

	#if (RUN_BATTERY_CHARGING_TEST == 1)
		Test_BatteryCharging();
	#endif

	#if (RUN_DISPLAY_TEXT_TEST == 1)
		Test_DisplayText();
	#endif

	#if (RUN_DISPLAY_BUTTONS_TEST == 1)
		Test_DisplayButtons();
	#endif

	#if (RUN_CAN_FULL_DET_TEST == 1)
		Test_CannFullDetection();
	#endif
}
