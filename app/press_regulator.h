/*
 * press_regulator.h
 *
 *  Created on: Feb 17, 2025
 *      Author: Mahesh Murty
 */

#ifndef __PRESS_REGULATOR_H__
#define __PRESS_REGULATOR_H__				1

#include <stdint.h>
#include <stdbool.h>
#include "snsr_mgr.h"

typedef struct
{
	uint8_t  detState;          /* 0=IDLE, 1=STATIC_CHECK, 2=VERIFYING, 3=FULL */
	bool     holdPress;
	bool     motorOn;
	uint8_t  motorSpeed;
	bool     valveOpen;
	uint16_t trigDebounceCnt;
	uint16_t verifyDebounceCnt;
	uint32_t verifyElapsedMs;
	float    errMmHg;
	float    errPct;
	float    deltaPct;
	float    avgRatePctPerSec;
	float    effVac;
} press_reg_diag_t;

int8_t PressRegEnable(bool en);
int8_t PressRegRunCtrlLoop(plantData_t *snsrData, float setPressure);
bool PressRegIsCanisterFull(void);
bool PressRegIsWaitingForDecay(void);
float PressRegGetEffectivePressure(void);
void PressRegGetDiag(press_reg_diag_t *out);

#endif /* __PRESS_REGULATOR_H__ */
