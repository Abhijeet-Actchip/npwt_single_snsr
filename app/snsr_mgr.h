/*
 * snsr_mgr.h
 *
 *  Created on: Mar 10, 2025
 *      Author: Mahesh Murty
 */

#ifndef __SNSR_MGR_H__
#define __SNSR_MGR_H__				1

#include <stdint.h>
#include <stdbool.h>

typedef enum
{
	BAT_CHRG_DISCONNECTED = 0,	/* ChrgSts=1, DoneSt=1: External adapter not connected */
	BAT_CHRG_CHARGING,			/* ChrgSts=0, DoneSt=1: Actively charging */
	BAT_CHRG_DONE,				/* ChrgSts=1, DoneSt=0: Charging complete, adapter connected */
	BAT_CHRG_FAULT,				/* ChrgSts=0, DoneSt=0: Both open-drain pins low */
} bat_chrg_state_t;

typedef struct _plantData_t
{
	float batV;
	float vacuumPressure;
	float vaccumMotFb;
} plantData_t;

/* \brief: Starts ADC conversion stores the converted result into arg.
 *
 * NOTE: This function should be called periodically so that all the
 * analog measurements are updated in RAM.
 */
int8_t SnsrMgrReadPlantData(plantData_t *snsrData);
int8_t SnsrMgrGetBatV(float *ptrBatV);
int8_t SnsrMgrGetBatChrgSts(uint8_t *ptrBatSts);
int8_t SnsrMgrGetBatChrgDetail(bat_chrg_state_t *ptrState);
bat_chrg_state_t SnsrMgrDecodeBatChrgState(bool chrgStsPin, bool doneStsPin);

#endif /* __SNSR_MGR_H__ */
