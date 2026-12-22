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

/*!< Regulation loop timing and widened bands (err = setPressure - effVac; + = overshoot) */
#define REG_LOOP_PERIOD_MS				100U
#define REG_START_ERR_MMHG				(-20.0f)
#define REG_HOLD_ENTER_ERR_MMHG			15.0f
#define REG_OVERSHOOT_VENT_MMHG			25.0f
#define REG_HOLD_MAX_ERR_MMHG			25.0f

/* Piecewise motor-ON filter drop offset (calibrated from bench logs):
 *   -40 to -125 mmHg  : 50 mmHg
 *   -130 to -225 mmHg : 30 mmHg
 *   -230 to -300 mmHg : 20 mmHg
 * Applied only while motor is ON; zero-flow states (holdPress / STATIC_CHECK / VERIFY) use raw. */
#define FILTER_OFFSET_LOW_SP_MMHG		50.0f
#define FILTER_OFFSET_MID_SP_MMHG		30.0f
#define FILTER_OFFSET_HIGH_SP_MMHG		20.0f
#define STATIC_SETTLE_MS				200U
#define STATIC_SETTLE_SAMPLES			(STATIC_SETTLE_MS / REG_LOOP_PERIOD_MS)

/* Canister-full / blockage detection thresholds (percentage of setpoint + physical guards) */
#define CANN_OVERSHOOT_TRIG_PCT			15.0f
#define CANN_CONFIRM_OVERSHOOT_PCT		40.0f
#define CANN_MIN_DELTA_PCT				15.0f
#define CANN_FULL_RATE_PCT_PER_S		2.0f
#define CANN_TRIG_DEBOUNCE_MS			300U
#define CANN_TRIG_DEBOUNCE_SAMPLES		(CANN_TRIG_DEBOUNCE_MS / REG_LOOP_PERIOD_MS)
/* Configurable canister-full verification window (ms).
 * Adjust this value (e.g. 4000U - 10000U) to balance alarm speed vs. false-trigger immunity. */
#define CANN_VERIFY_WINDOW_MS			5000U
#define CANN_VERIFY_DEBOUNCE_SAMPLES	(CANN_VERIFY_WINDOW_MS / REG_LOOP_PERIOD_MS)

/* Physical floor guards to prevent open-pipe filter baseline from triggering verification,
 * plus dead-head suction confirm threshold (pump maxes out around -376 to -380 mmHg). */
#define CANN_FILTER_FLOOR_75_MMHG		(-65.0f)
#define CANN_FILTER_FLOOR_100_MMHG		(-80.0f)
#define CANN_MAX_SUCTION_CONFIRM_MMHG	(-355.0f)
#define OPEN_PIPE_SUPPRESS_SAMPLES		5U

typedef enum
{
	CANN_DET_IDLE = 0,
	CANN_DET_STATIC_CHECK,
	CANN_DET_VERIFYING,
	CANN_DET_FULL,
} cann_det_state_t;

static bool regEn = false;
static bool holdPress = false;
static bool waitForDecay = false;
static cann_det_state_t cannDetState = CANN_DET_IDLE;
static TickType_t verifyStartTick = 0;
static float verifyStartPresMmHg = 0.0f;
static uint16_t cannTrigDebounceCnt = 0;
static uint16_t cannVerifyDebounceCnt = 0;
static uint8_t staticSettleCnt = 0;
static uint8_t openPipeCnt = 0;
static bool lastMotorOn = false;
static uint8_t lastMotorSpeed = 0;
static bool lastValveOpen = false;
static uint32_t lastVerifyElapsedMs = 0;
static float lastDeltaPct = 0.0f;
static float lastAvgRatePctPerSec = 0.0f;
static float lastEffVac = 0.0f;

/* Kept here for debugging. */
float setPoint = 0;
float err = 0, vacPres = 0, overshootPct = 0;

static uint8_t GetMotorSpeed(float setPressure)
{
	return (setPressure > -75.0f) ? 75U : 100U;
}

static float GetFilterOffsetMmHg(float setPressure)
{
	if(setPressure >= -125.0f)
	{
		return FILTER_OFFSET_LOW_SP_MMHG;
	}
	else if(setPressure >= -225.0f)
	{
		return FILTER_OFFSET_MID_SP_MMHG;
	}

	return FILTER_OFFSET_HIGH_SP_MMHG;
}

static float ApplyOffsetIfActive(float rawVac, float setPressure)
{
	if(lastMotorOn)
	{
		float adj = rawVac + GetFilterOffsetMmHg(setPressure);
		return (adj > 0.0f) ? 0.0f : adj;
	}

	return rawVac;
}

static float GetFilterFloorMmHg(float setPressure)
{
	return (setPressure > -75.0f) ? CANN_FILTER_FLOOR_75_MMHG : CANN_FILTER_FLOOR_100_MMHG;
}

static float CalcSetpointMag(float setPressure)
{
	return (setPressure < 0.0f) ? -setPressure : 0.0f;
}

static float CalcErrPct(float setPressure, float curVacPres)
{
	float spMag = CalcSetpointMag(setPressure);
	if(spMag <= 0.0f)
	{
		return 0.0f;
	}

	return ((setPressure - curVacPres) / spMag) * 100.0f;
}

static void StopMotorAndVent(bool openValve)
{
	Board_EnableVacuumMot(0);
	Board_CtrlVacuumMot(0);
	Board_CtrlValve(openValve ? 1 : 0);
	lastMotorOn = false;
	lastMotorSpeed = 0;
	lastValveOpen = openValve;
}

static void RunMotorClosedValve(uint8_t speed)
{
	Board_EnableVacuumMot(1);
	Board_CtrlVacuumMot(speed);
	Board_CtrlValve(0);
	lastMotorOn = true;
	lastMotorSpeed = speed;
	lastValveOpen = false;
}

static void ResetCanisterDet(void)
{
	cannDetState = CANN_DET_IDLE;
	cannTrigDebounceCnt = 0;
	cannVerifyDebounceCnt = 0;
	staticSettleCnt = 0;
	verifyStartTick = 0;
	verifyStartPresMmHg = 0.0f;
	lastVerifyElapsedMs = 0;
	lastDeltaPct = 0.0f;
	lastAvgRatePctPerSec = 0.0f;
}

static bool IsCanisterOvershoot(float setPressure, float curVacPres, float curErr, float curErrPct)
{
	return (curErr >= REG_OVERSHOOT_VENT_MMHG) &&
		   (curErrPct >= CANN_OVERSHOOT_TRIG_PCT) &&
		   (curVacPres <= GetFilterFloorMmHg(setPressure));
}

static bool IsCanisterFullConfirmed(float curVacPres, float curErrPct, float deltaPct, float avgRatePctPerSec)
{
	/* Pump maxes out near -376..-380 mmHg, so at SP = -300 errPct cannot reach 40%;
	 * CANN_MAX_SUCTION_CONFIRM_MMHG covers high setpoints cleanly. */
	return (curVacPres <= CANN_MAX_SUCTION_CONFIRM_MMHG) ||
		   (curErrPct >= CANN_CONFIRM_OVERSHOOT_PCT) ||
		   ((deltaPct >= CANN_MIN_DELTA_PCT) && (avgRatePctPerSec >= CANN_FULL_RATE_PCT_PER_S));
}

#if (ENABLE_DBG_LOGS == 1)
static void LogRegTick(uint32_t tMs, float setPressure, float rawVac, float rawErr, float rawErrPct)
{
	trice32(iD(4477), "dbg: PR t=%u sp=%.1f raw=%.2f eff=%.2f errP=%.1f st=%u h=%u tc=%u vc=%u mot=%u spd=%u vlv=%u\n",
			tMs, aFloat(setPressure), aFloat(rawVac), aFloat(lastEffVac), aFloat(rawErrPct),
			(uint32_t)cannDetState, (uint32_t)(holdPress ? 1U : 0U),
			(uint32_t)cannTrigDebounceCnt, (uint32_t)cannVerifyDebounceCnt,
			(uint32_t)(lastMotorOn ? 1U : 0U), (uint32_t)lastMotorSpeed,
			(uint32_t)(lastValveOpen ? 1U : 0U));

	if((cannDetState == CANN_DET_STATIC_CHECK) || (cannDetState == CANN_DET_VERIFYING) ||
	   (cannTrigDebounceCnt > 0U))
	{
		trice32(iD(5376), "dbg: PC verMs=%u dP=%.1f rP=%.2f vStart=%.2f sc=%u hitM=%u ceil=%u err=%.1f errP=%.1f\n",
				lastVerifyElapsedMs, aFloat(lastDeltaPct), aFloat(lastAvgRatePctPerSec),
				aFloat(verifyStartPresMmHg), (uint32_t)staticSettleCnt,
				0U, 0U,
				aFloat(rawErr), aFloat(rawErrPct));
	}
}
#endif

static void StartStaticCheck(void)
{
	cannDetState = CANN_DET_STATIC_CHECK;
	cannTrigDebounceCnt = 0;
	staticSettleCnt = 0;
	StopMotorAndVent(false);
#if (ENABLE_DBG_LOGS == 1)
	trice32(iD(3300), "dbg: PR-EV: IDLE->STATIC sp=%.1f raw=%.2f eff=%.2f errP=%.1f\n",
			aFloat(setPoint), aFloat(vacPres), aFloat(lastEffVac), aFloat(overshootPct));
#endif
}

static void StartCanisterVerify(float setPressure, float staticVacPres, float staticErrPct)
{
	overshootPct = staticErrPct;
	lastEffVac = staticVacPres;
	cannDetState = CANN_DET_VERIFYING;
	verifyStartTick = xTaskGetTickCount();
	verifyStartPresMmHg = staticVacPres;
	cannTrigDebounceCnt = 0;
	cannVerifyDebounceCnt = 0;
	staticSettleCnt = 0;
	lastVerifyElapsedMs = 0;
	lastDeltaPct = 0.0f;
	lastAvgRatePctPerSec = 0.0f;
	RunMotorClosedValve(GetMotorSpeed(setPressure));
#if (ENABLE_DBG_LOGS == 1)
	trice32(iD(3236), "dbg: PR-EV: ->VERIFY sp=%.1f startVac=%.2f errP=%.1f startMot=%u\n",
			aFloat(setPressure), aFloat(staticVacPres), aFloat(staticErrPct), 1U);
#endif
}

static void LatchCanisterFull(float curVacPres, float avgRatePctPerSec)
{
	cannDetState = CANN_DET_FULL;
	cannTrigDebounceCnt = 0;
	cannVerifyDebounceCnt = 0;
	staticSettleCnt = 0;
	lastEffVac = curVacPres;
	StopMotorAndVent(true);
	trice32(iD(2360), "err: PRESS-REG: Canister full detected! Vac=%.2f mmHg Rate=%.2f pct/s\n",
			aFloat(curVacPres), aFloat(avgRatePctPerSec));
}

static void RunStaticCheck(float curVacPres, float curErr, float curErrPct, float setPressure)
{
	/* Wait for dynamic filter drop to dissipate with motor OFF and valve closed. */
	staticSettleCnt++;
	if(staticSettleCnt < STATIC_SETTLE_SAMPLES)
	{
		lastEffVac = curVacPres;
		StopMotorAndVent(false);
		return;
	}

	/* True zero-flow reading: confirm blockage persists before running continuous verify. */
	lastEffVac = curVacPres;

	if(IsCanisterOvershoot(setPressure, curVacPres, curErr, curErrPct))
	{
		StartCanisterVerify(setPressure, curVacPres, curErrPct);
		return;
	}

	ResetCanisterDet();
	/* Only enter holdPress once setpoint has actually been reached (curErr >= 0). */
	if((curErr >= 0.0f) && (curErr <= REG_HOLD_MAX_ERR_MMHG))
	{
		holdPress = true;
		StopMotorAndVent(false);
	}
	else if(curErr > REG_OVERSHOOT_VENT_MMHG)
	{
		StopMotorAndVent(true);
	}
	else
	{
		/* Open pipe or still under setpoint: resume pumping immediately. */
		RunMotorClosedValve(GetMotorSpeed(setPressure));
	}
#if (ENABLE_DBG_LOGS == 1)
	trice32(iD(4274), "dbg: PR-EV: STATIC->IDLE vac=%.2f err=%.1f hold=%u\n",
			aFloat(curVacPres), aFloat(curErr), (uint32_t)(holdPress ? 1U : 0U));
#endif
}

static void RunCanisterVerify(float curVacPres, float curErr, float curErrPct, float setPressure)
{
	uint32_t elapsedMs = (uint32_t)((xTaskGetTickCount() - verifyStartTick) * portTICK_PERIOD_MS);
	float spMag = CalcSetpointMag(setPressure);
	float deltaPct = (spMag > 0.0f) ? (((verifyStartPresMmHg - curVacPres) / spMag) * 100.0f) : 0.0f;
	float avgRatePctPerSec = (elapsedMs > 0U) ? ((deltaPct * 1000.0f) / (float)elapsedMs) : 0.0f;

	lastVerifyElapsedMs = elapsedMs;
	lastDeltaPct = deltaPct;
	lastAvgRatePctPerSec = avgRatePctPerSec;
	lastEffVac = curVacPres;

	/* Keep motor running continuously (no pulsing) for CANN_VERIFY_WINDOW_MS. */
	RunMotorClosedValve(GetMotorSpeed(setPressure));

	/* Abort and vent immediately if the blockage clears before the window completes. */
	if(IsCanisterOvershoot(setPressure, curVacPres, curErr, curErrPct))
	{
		cannVerifyDebounceCnt++;
	}
	else
	{
#if (ENABLE_DBG_LOGS == 1)
		trice32(iD(6439), "dbg: PR-EV: VERIFY->IDLE(abort) verMs=%u vc=%u vac=%.2f errP=%.1f dP=%.1f rP=%.2f\n",
				elapsedMs, (uint32_t)cannVerifyDebounceCnt, aFloat(curVacPres),
				aFloat(curErrPct), aFloat(deltaPct), aFloat(avgRatePctPerSec));
#endif
		ResetCanisterDet();
		StopMotorAndVent(true);
		return;
	}

	/* Confirm canister full once the full configurable window elapses. */
	if((elapsedMs >= CANN_VERIFY_WINDOW_MS) && (cannVerifyDebounceCnt >= CANN_VERIFY_DEBOUNCE_SAMPLES))
	{
		if(IsCanisterFullConfirmed(curVacPres, curErrPct, deltaPct, avgRatePctPerSec))
		{
			LatchCanisterFull(curVacPres, avgRatePctPerSec);
		}
		else
		{
#if (ENABLE_DBG_LOGS == 1)
			trice32(iD(4493), "dbg: PR-EV: VERIFY->IDLE(nocfm) verMs=%u vc=%u vac=%.2f errP=%.1f dP=%.1f rP=%.2f\n",
					elapsedMs, (uint32_t)cannVerifyDebounceCnt, aFloat(curVacPres),
					aFloat(curErrPct), aFloat(deltaPct), aFloat(avgRatePctPerSec));
#endif
			ResetCanisterDet();
			StopMotorAndVent(true);
		}
	}
}

static void RunRegIdle(float rawVac, float setPressure)
{
	/* Perform regulation and canister-full trigger checks on the offset-adjusted achieved value. */
	float effVac = ApplyOffsetIfActive(rawVac, setPressure);
	float effErr = setPressure - effVac;
	float effErrPct = CalcErrPct(setPressure, effVac);
	lastEffVac = effVac;

	if(IsCanisterOvershoot(setPressure, effVac, effErr, effErrPct))
	{
		/* Keep motor ON while debouncing trigger; once debounced, STATIC_CHECK verifies with zero flow. */
		cannTrigDebounceCnt++;
		if(cannTrigDebounceCnt >= CANN_TRIG_DEBOUNCE_SAMPLES)
		{
			StartStaticCheck();
			return;
		}
		RunMotorClosedValve(GetMotorSpeed(setPressure));
		return;
	}

	cannTrigDebounceCnt = 0;

	if(effErr >= REG_OVERSHOOT_VENT_MMHG)
	{
		/* Settle 1 tick with valve closed when transitioning from motor-ON; only vent if static is high. */
		StopMotorAndVent(!lastMotorOn);
	}
	else if(effErr >= REG_HOLD_ENTER_ERR_MMHG)
	{
		holdPress = true;
		StopMotorAndVent(false);
	}
	else
	{
		RunMotorClosedValve(GetMotorSpeed(setPressure));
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
		waitForDecay = true;
		openPipeCnt = 0;
		lastEffVac = 0.0f;
		ResetCanisterDet();
	}
	regEn = en;

	return APP_ERR_NONE;
}

bool PressRegIsCanisterFull(void)
{
	return (cannDetState == CANN_DET_FULL);
}

bool PressRegIsWaitingForDecay(void)
{
	return waitForDecay;
}

float PressRegGetEffectivePressure(void)
{
	/* Report 0 mmHg uniformly to UI and leak detection while steady in the open-pipe band */
	if(openPipeCnt >= OPEN_PIPE_SUPPRESS_SAMPLES)
	{
		return 0.0f;
	}

	return lastEffVac;
}

void PressRegGetDiag(press_reg_diag_t *out)
{
	if(out == NULL)
	{
		return;
	}

	out->detState = (uint8_t)cannDetState;
	out->holdPress = holdPress;
	out->motorOn = lastMotorOn;
	out->motorSpeed = lastMotorSpeed;
	out->valveOpen = lastValveOpen;
	out->trigDebounceCnt = cannTrigDebounceCnt;
	out->verifyDebounceCnt = cannVerifyDebounceCnt;
	out->verifyElapsedMs = lastVerifyElapsedMs;
	out->errMmHg = err;
	out->errPct = overshootPct;
	out->deltaPct = lastDeltaPct;
	out->avgRatePctPerSec = lastAvgRatePctPerSec;
	out->effVac = lastEffVac;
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

	/* Update common diagnostic/control values every tick (raw pressure) */
	vacPres = snsrData->vacuumPressure;
	err = setPressure - vacPres;
	float errPct = CalcErrPct(setPressure, vacPres);
	overshootPct = errPct;

	if(cannDetState == CANN_DET_FULL)
	{
		lastEffVac = vacPres;
		StopMotorAndVent(true);
		goto log_exit;
	}

	if(cannDetState == CANN_DET_STATIC_CHECK)
	{
		RunStaticCheck(vacPres, err, errPct, setPressure);
		goto log_exit;
	}

	if(cannDetState == CANN_DET_VERIFYING)
	{
		RunCanisterVerify(vacPres, err, errPct, setPressure);
		goto log_exit;
	}

	/* On phase switch (e.g. MAX -> MIN) or resume with residual vacuum stronger than setpoint,
	 * keep motor OFF and valve OPEN until pressure drops back to/above setPressure. */
	if(waitForDecay)
	{
		if(vacPres < setPressure)
		{
			lastEffVac = vacPres;
			openPipeCnt = 0;
			StopMotorAndVent(true);
			goto log_exit;
		}
		waitForDecay = false;
	}

	if(holdPress)
	{
		/* Motor is OFF with valve closed: vacPres is true static pressure. */
		lastEffVac = vacPres;
		if((err >= REG_START_ERR_MMHG) && (err <= REG_HOLD_MAX_ERR_MMHG))
		{
			StopMotorAndVent(false);
			goto log_exit;
		}
		holdPress = false;
	}

	RunRegIdle(vacPres, setPressure);

log_exit:
	/* Track steady open-pipe filter baseline (motor ON, weaker than PWM floor) for UI/leak reporting.
	 * Does not affect regulation or canister-full detection. */
	if((cannDetState == CANN_DET_IDLE) && !holdPress && lastMotorOn &&
	   (vacPres > GetFilterFloorMmHg(setPressure)))
	{
		if(openPipeCnt < OPEN_PIPE_SUPPRESS_SAMPLES)
		{
			openPipeCnt++;
		}
	}
	else
	{
		openPipeCnt = 0;
	}

#if (ENABLE_DBG_LOGS == 1)
	LogRegTick((uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS), setPressure, vacPres, err, errPct);
#endif
	return retVal;
}
