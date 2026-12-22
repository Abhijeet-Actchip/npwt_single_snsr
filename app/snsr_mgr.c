/*
 * snsr_mgr.c
 *
 *  Created on: Mar 10, 2025
 *      Author: Mahesh Murty
 */

#include "snsr_mgr.h"
#include "bsp/board.h"

static float batV;

/* \brief: Starts ADC conversion stores the converted result into arg.
 *
 * NOTE: This function should be called periodically so that all the
 * analog measurements are updated in RAM.
 */
int8_t SnsrMgrReadPlantData(plantData_t *snsrData)
{
	Board_GetBatV(&snsrData->batV);
	/* Store battery voltage value for future use. */
	batV = snsrData->batV;
	Board_GetVacuumPres(&snsrData->vacuumPressure);
	if(snsrData->vacuumPressure > 0.0f)
	{
		snsrData->vacuumPressure = 0.0f;
	}
	return APP_ERR_NONE;
}

int8_t SnsrMgrGetBatV(float *ptrBatV)
{
	if(ptrBatV == NULL)
	{
		return APP_ERR_INV_ARG;
	}

	*ptrBatV = batV;

	return APP_ERR_NONE;
}

bat_chrg_state_t SnsrMgrDecodeBatChrgState(bool chrgStsPin, bool doneStsPin)
{
	if(chrgStsPin && doneStsPin)
	{
		return BAT_CHRG_DISCONNECTED;
	}
	else if((!chrgStsPin) && doneStsPin)
	{
		return BAT_CHRG_CHARGING;
	}
	else if(chrgStsPin && (!doneStsPin))
	{
		return BAT_CHRG_DONE;
	}
	else
	{
		return BAT_CHRG_FAULT;
	}
}

int8_t SnsrMgrGetBatChrgDetail(bat_chrg_state_t *ptrState)
{
	if(ptrState == NULL)
	{
		return APP_ERR_INV_ARG;
	}

	bool chrgSts = Board_GetBatChrgSts();
	bool doneSts = Board_GetBatDoneSts();

	*ptrState = SnsrMgrDecodeBatChrgState(chrgSts, doneSts);

	return APP_ERR_NONE;
}

int8_t SnsrMgrGetBatChrgSts(uint8_t *ptrBatSts)
{
	if(ptrBatSts == NULL)
	{
		return APP_ERR_INV_ARG;
	}

	/* Adapter is connected as long as either open-drain status pin is LOW. */
	bat_chrg_state_t chrgState = BAT_CHRG_DISCONNECTED;
	SnsrMgrGetBatChrgDetail(&chrgState);

	*ptrBatSts = (chrgState != BAT_CHRG_DISCONNECTED) ? 1U : 0U;

	return APP_ERR_NONE;
}
