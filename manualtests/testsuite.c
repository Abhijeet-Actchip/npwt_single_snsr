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

#include "app/press_regulator.h"
#include "app/snsr_mgr.h"

#define REG_LOOP_PERIOD_MS				100U

/* Change the therapy setpoint here (-40 to -300 mmHg, 5 mmHg step) */
#define TEST_THERAPY_SETPOINT_MMHG		(-60.0f)

static void TestThread(void *args)
{
	(void)args;
	plantData_t snsrData = {0};
	float setPressure = TEST_THERAPY_SETPOINT_MMHG;

	Board_EnableBatVDiv(1);
	trice0(iD(1254), "dbg: CAN-TEST: Battery Divider Enabled\n");

	Board_EnableBoostConv(1);
	trice0(iD(3993), "dbg: CAN-TEST: Boost Converter Enabled\n");

	PressRegEnable(true);
	trice32(iD(1658), "dbg: CAN-TEST: Started SP=%.2f mmHg\n", aFloat(setPressure));

	while(1)
	{
		if(SnsrMgrReadPlantData(&snsrData) != APP_ERR_NONE)
		{
			trice0(iD(7294), "err: CAN-TEST: Failed to read plant sensor data\n");
			Board_EnableVacuumMot(0);
			Board_CtrlVacuumMot(0);
			Board_CtrlValve(0);
			APPHAL_Delay(REG_LOOP_PERIOD_MS);
			continue;
		}

		PressRegRunCtrlLoop(&snsrData, setPressure);

		if(PressRegIsCanisterFull())
		{
			trice32(iD(2643), "dbg: CAN-TEST: Latched CANN_DET_FULL Vac=%.2f mmHg\n",
					aFloat(snsrData.vacuumPressure));
		}

		APPHAL_Delay(REG_LOOP_PERIOD_MS);
	}
}

static void Test_CannFullDetection(void)
{
	StartTestTask(TestThread, "TEST-CANN-FULL-DET");
}

#endif

#if (RUN_CAN_FULL_LOG_TEST == 1)

#include "app/press_regulator.h"
#include "app/snsr_mgr.h"

/* Set one target pressure per build (-40 to -300 mmHg, 5 mmHg step) */
#define LOG_TEST_SETPOINT_MMHG		(-300.0f)
#define LOG_LOOP_PERIOD_MS			100U
#define LOG_OPEN_PIPE_DURATION_MS	10000U
#define LOG_OPEN_DECAY_MS			1000U
#define LOG_CONNECT_DELAY_SEC		10U
#define LOG_VERIFY_SUMMARY_MS		500U

static uint8_t GetLogTestMotorSpeed(float setPressure)
{
	return (setPressure > -75.0f) ? 75U : 100U;
}

static uint32_t GetLogTimeMs(TickType_t startTick)
{
	return (uint32_t)((xTaskGetTickCount() - startTick) * portTICK_PERIOD_MS);
}

static void CaptureOpenPipeBaseline(TickType_t startTick, float setPressure)
{
	plantData_t snsrData = {0};
	uint8_t speed = GetLogTestMotorSpeed(setPressure);
	uint32_t samples = LOG_OPEN_PIPE_DURATION_MS / LOG_LOOP_PERIOD_MS;
	uint32_t validCnt = 0U;
	float sumVac = 0.0f;
	float minVac = 0.0f;
	float maxVac = 0.0f;
	float lastBatV = 0.0f;

	Board_EnableVacuumMot(1);
	Board_CtrlVacuumMot(speed);
	Board_CtrlValve(0);
	trice32(iD(4056), "dbg: CAN-LOG: OPEN_PIPE start SP=%.1f spd=%u dur=%u ms\n",
			aFloat(setPressure), (uint32_t)speed, (uint32_t)LOG_OPEN_PIPE_DURATION_MS);

	for(uint32_t i = 0U; i < samples; i++)
	{
		if(SnsrMgrReadPlantData(&snsrData) == APP_ERR_NONE)
		{
			float vac = snsrData.vacuumPressure;
			lastBatV = snsrData.batV;
			sumVac += vac;
			if(validCnt == 0U)
			{
				minVac = vac;
				maxVac = vac;
			}
			else
			{
				if(vac < minVac) { minVac = vac; }
				if(vac > maxVac) { maxVac = vac; }
			}
			validCnt++;

			trice32(iD(1116), "dbg: OPEN t=%u sp=%.1f vac=%.2f spd=%u bat=%.2f\n",
					GetLogTimeMs(startTick), aFloat(setPressure), aFloat(vac),
					(uint32_t)speed, aFloat(snsrData.batV));
		}
		else
		{
			trice0(iD(2490), "err: CAN-LOG: OPEN_PIPE sensor read failed\n");
		}
		APPHAL_Delay(LOG_LOOP_PERIOD_MS);
	}

	if(validCnt > 0U)
	{
		float avgVac = sumVac / (float)validCnt;
		trice32(iD(4567), "dbg: OPEN_SUM sp=%.1f avg=%.2f min=%.2f max=%.2f spd=%u bat=%.2f\n",
				aFloat(setPressure), aFloat(avgVac), aFloat(minVac), aFloat(maxVac),
				(uint32_t)speed, aFloat(lastBatV));
	}
}

static void CaptureOpenPipeDecay(TickType_t startTick)
{
	plantData_t snsrData = {0};
	uint32_t samples = LOG_OPEN_DECAY_MS / LOG_LOOP_PERIOD_MS;

	Board_EnableVacuumMot(0);
	Board_CtrlVacuumMot(0);
	Board_CtrlValve(0);
	trice32(iD(5548), "dbg: CAN-LOG: OPEN_DECAY start dur=%u ms\n", (uint32_t)LOG_OPEN_DECAY_MS);

	for(uint32_t i = 0U; i < samples; i++)
	{
		if(SnsrMgrReadPlantData(&snsrData) == APP_ERR_NONE)
		{
			trice32(iD(3840), "dbg: DECAY t=%u vac=%.2f bat=%.2f\n",
					GetLogTimeMs(startTick), aFloat(snsrData.vacuumPressure), aFloat(snsrData.batV));
		}
		APPHAL_Delay(LOG_LOOP_PERIOD_MS);
	}
}

static void WaitForFoamConnect(void)
{
	Board_EnableVacuumMot(0);
	Board_CtrlVacuumMot(0);
	Board_CtrlValve(1);
	trice32(iD(5005), "dbg: CAN-LOG: Connect pipe to foam now (%u s delay, valve OPEN)\n",
			(uint32_t)LOG_CONNECT_DELAY_SEC);

	for(uint32_t rem = LOG_CONNECT_DELAY_SEC; rem > 0U; rem--)
	{
		trice32(iD(4031), "dbg: CAN-LOG: WAIT %u s remaining\n", rem);
		APPHAL_Delay(1000U);
	}

	trice0(iD(2937), "dbg: CAN-LOG: Starting closed-loop regulation log\n");
}

static void LogCanisterStateEvents(uint32_t tMs, float vac, uint8_t prevState,
								   const press_reg_diag_t *diag, uint32_t *lastVerifyPrintMs)
{
	if(diag->detState != prevState)
	{
		trice32(iD(2074), "dbg: CAN-EV t=%u %u->%u vac=%.2f errP=%.1f verMs=%u dP=%.1f rP=%.2f\n",
				tMs, (uint32_t)prevState, (uint32_t)diag->detState,
				aFloat(vac), aFloat(diag->errPct), diag->verifyElapsedMs,
				aFloat(diag->deltaPct), aFloat(diag->avgRatePctPerSec));
		*lastVerifyPrintMs = tMs;
	}
	else if((diag->detState == 2U) && ((tMs - *lastVerifyPrintMs) >= LOG_VERIFY_SUMMARY_MS))
	{
		trice32(iD(2910), "dbg: CAN-VER t=%u verMs=%u vc=%u vac=%.2f errP=%.1f dP=%.1f rP=%.2f\n",
				tMs, diag->verifyElapsedMs, (uint32_t)diag->verifyDebounceCnt,
				aFloat(vac), aFloat(diag->errPct), aFloat(diag->deltaPct),
				aFloat(diag->avgRatePctPerSec));
		*lastVerifyPrintMs = tMs;
	}
}

static void TestLogThread(void *args)
{
	(void)args;
	plantData_t snsrData = {0};
	press_reg_diag_t diag = {0};
	float setPressure = LOG_TEST_SETPOINT_MMHG;
	uint8_t prevState = 0U;
	uint32_t lastVerifyPrintMs = 0U;

	Board_EnableBatVDiv(1);
	Board_EnableBoostConv(1);
	TickType_t startTick = xTaskGetTickCount();

	trice32(iD(2001), "dbg: CAN-LOG: Start SP=%.1f mmHg\n", aFloat(setPressure));

	CaptureOpenPipeBaseline(startTick, setPressure);
	CaptureOpenPipeDecay(startTick);
	WaitForFoamConnect();

	PressRegEnable(true);

	while(1)
	{
		if(SnsrMgrReadPlantData(&snsrData) != APP_ERR_NONE)
		{
			trice0(iD(1651), "err: CAN-LOG: Sensor read failed\n");
			APPHAL_Delay(LOG_LOOP_PERIOD_MS);
			continue;
		}

		PressRegRunCtrlLoop(&snsrData, setPressure);
		PressRegGetDiag(&diag);

		uint32_t tMs = GetLogTimeMs(startTick);
		trice32(iD(1858), "dbg: REG t=%u sp=%.1f vac=%.2f errP=%.1f st=%u h=%u tc=%u vc=%u mot=%u spd=%u vlv=%u bat=%.2f\n",
				tMs, aFloat(setPressure), aFloat(snsrData.vacuumPressure), aFloat(diag.errPct),
				(uint32_t)diag.detState, (uint32_t)(diag.holdPress ? 1U : 0U),
				(uint32_t)diag.trigDebounceCnt, (uint32_t)diag.verifyDebounceCnt,
				(uint32_t)(diag.motorOn ? 1U : 0U), (uint32_t)diag.motorSpeed,
				(uint32_t)(diag.valveOpen ? 1U : 0U), aFloat(snsrData.batV));

		LogCanisterStateEvents(tMs, snsrData.vacuumPressure, prevState, &diag, &lastVerifyPrintMs);
		prevState = diag.detState;

		APPHAL_Delay(LOG_LOOP_PERIOD_MS);
	}
}

static void Test_CannFullLog(void)
{
	StartTestTask(TestLogThread, "TEST-CANN-FULL-LOG");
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

	#if (RUN_CAN_FULL_LOG_TEST == 1)
		Test_CannFullLog();
	#endif
}
