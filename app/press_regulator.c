/*
 * press_regulator.c
 *
 *  Created on: Feb 17, 2025
 *      Author: Mahesh Murty
 */

#include "press_regulator.h"
#include "bsp/board.h"
#include "FreeRTOS.h"
#include "task.h"

#include "../app_utils/assert/app_assert.h"
#include "../app_utils/trice/trice.h"

/* Enable this to view pressure regulation logs */
#define ENABLE_DBG_LOGS				0

/*!< Acceptable +/- error in Regulation */
#define PRESSURE_TOLERANCE			5
#define PRESSURE_MIN_TOLERANCE		0
#define PRESSURE_MAX_TOLERANCE		10
#define REG_LOOP_PERIOD_MS			100U

/* Canister-full / blockage detection thresholds */
#define CANN_OVERSHOOT_TRIG_MMHG		20.0f
#define CANN_MAX_VACUUM_MMHG			(-220.0f)
#define CANN_FULL_RATE_THRESH_MMHG_S	80.0f
#define CANN_VERIFY_WINDOW_MS			1000U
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
static uint8_t cannDebounceCnt = 0;

/* Kept here for debugging. */
float setPoint = 0;
float err = 0, vacPres = 0, overshootPct = 0;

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

static void RunCanisterVerify(plantData_t *snsrData, float setPressure)
{
	uint32_t elapsedMs = (uint32_t)((xTaskGetTickCount() - verifyStartTick) * portTICK_PERIOD_MS);
	float curVacPres = snsrData->vacuumPressure;
	float curErr = setPressure - curVacPres;
	float deltaPres = verifyStartPresMmHg - curVacPres;
	float avgRateMmHgPerSec = (elapsedMs > 0U) ? ((deltaPres * 1000.0f) / (float)elapsedMs) : 0.0f;
	uint8_t speed = GetMotorSpeed(setPressure);

	/* Keep motor running with valve closed during 1000ms debounce window */
	Board_EnableVacuumMot(1);
	Board_CtrlVacuumMot(speed);
	Board_CtrlValve(0);

	if((curVacPres <= CANN_MAX_VACUUM_MMHG) || (curErr >= CANN_OVERSHOOT_TRIG_MMHG))
	{
		cannDebounceCnt++;
	}
	else
	{
		/* Partial/transient block cleared before debounce window completed */
		cannDebounceCnt = 0;
		cannDetState = CANN_DET_IDLE;
		StopMotorAndVent(true);
		return;
	}

	if((elapsedMs >= CANN_VERIFY_WINDOW_MS) && (cannDebounceCnt >= CANN_DEBOUNCE_SAMPLES))
	{
		if((curVacPres <= CANN_MAX_VACUUM_MMHG) || (avgRateMmHgPerSec >= CANN_FULL_RATE_THRESH_MMHG_S))
		{
			cannDetState = CANN_DET_FULL;
			StopMotorAndVent(true);
			trice32(iD(6271), "err: PRESS-REG: Canister full detected! Vac=%.2f mmHg Rate=%.2f mmHg/s\n",
					aFloat(curVacPres), aFloat(avgRateMmHgPerSec));
		}
		else
		{
			/* Pressure held high without rapid build or max suction; resume regulation */
			cannDetState = CANN_DET_IDLE;
			StopMotorAndVent(true);
		}
	}
}

int8_t PressRegEnable(bool en)
{
	/* Do not repeat this logic if this function is called multiple times. */
	if(regEn == en)
	{
		return APP_ERR_NONE;
	}

	if(!en)
	{
		StopMotorAndVent(false);
	}
	else
	{
		Board_EnableVacuumMot(1);
		holdPress = false;
		cannDetState = CANN_DET_IDLE;
		cannDebounceCnt = 0;
	}
	regEn = en;

	return APP_ERR_NONE;
}

bool PressRegIsCanisterFull(void)
{
	return (cannDetState == CANN_DET_FULL);
}

int8_t PressRegRunCtrlLoop(plantData_t *snsrData, float setPressure)
{
	int8_t retVal = APP_ERR_INV_ARG;

	if(snsrData == NULL)
	{
		return retVal;
	}

	setPoint = setPressure;
	retVal = APP_ERR_NONE;

	if(!regEn)
	{
		return retVal;
	}

	if(cannDetState == CANN_DET_FULL)
	{
		StopMotorAndVent(true);
		return retVal;
	}

	if(cannDetState == CANN_DET_VERIFYING)
	{
		RunCanisterVerify(snsrData, setPressure);
		return retVal;
	}

	/* Calculate error. */
	err = setPressure - snsrData->vacuumPressure;
	/* Update dbg global variable */
	vacPres = snsrData->vacuumPressure;

#if (ENABLE_DBG_LOGS == 1)
	trice32(iD(3963), "dbg: PRESSURE-REG:Set Pressure = %0.2f mmHg\n\t Vac Pressure = %0.2f mmHg\n\t Error = %0.2f\n",
			aFloat(setPressure), aFloat(snsrData->vacuumPressure), aFloat(err));
#endif

	if(!holdPress)
	{
		if(err >= CANN_OVERSHOOT_TRIG_MMHG)
		{
			/* Large overshoot may indicate reduced volume (full/blocked canister);
			 * enter bounded 1000ms verification instead of venting immediately. */
			overshootPct = setPressure - vacPres;
			cannDetState = CANN_DET_VERIFYING;
			verifyStartTick = xTaskGetTickCount();
			verifyStartPresMmHg = vacPres;
			cannDebounceCnt = 0;
		}
		else if(err >= PRESSURE_MAX_TOLERANCE + 5)
		{
			overshootPct = setPressure - vacPres;
			/* Normal overshoot */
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
		if((err >= PRESSURE_MIN_TOLERANCE - 15) && (err <= PRESSURE_MAX_TOLERANCE + 5))
		{
			/* Hold pressure */
			StopMotorAndVent(false);
		}
		else if(err < (PRESSURE_MIN_TOLERANCE - 15))
		{
			holdPress = false;
		}
	}

	return retVal;
}
