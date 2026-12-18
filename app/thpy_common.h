/*
 * thpy_common.h
 *
 *  Created on: Mar 17, 2025
 *      Author: Mahesh Murty
 */

#ifndef __THPY_COMMON_H__
#define __THPY_COMMON_H__				1

#include <stdint.h>
#include <stdbool.h>

/* ---------------------------------------------------------------------------
 * Therapy type
 * All three UI modes (CONTINUOUS, CYCLIC, VARIABLE) are routed through
 * THPY_TYPE_CONTINUOUS in thpy_algo_cont. AppMgr handles ON/OFF phase
 * switching for CYCLIC and VARIABLE.
 * --------------------------------------------------------------------------- */
typedef enum
{
    THPY_TYPE_NONE       = 0,
    THPY_TYPE_CONTINUOUS = 1,
    THPY_TYPE_CYCLIC     = 2,
    THPY_TYPE_VARIABLE   = 3,
} thpy_type_t;

typedef thpy_type_t therapy_t;

/* ---------------------------------------------------------------------------
 * Therapy command (reflects current algo state)
 * --------------------------------------------------------------------------- */
typedef enum
{
    THPY_CMD_STOP   = 0,
    THPY_CMD_START  = 1,
    THPY_CMD_PAUSE  = 2,
    THPY_CMD_RESUME = 3,
} thpy_cmd_t;

/* ---------------------------------------------------------------------------
 * Therapy faults
 * NOTE: THPY_FAULT_PIPE_BLOCKING detection is NOT implemented in this
 *       application. The enum value is reserved for future use.
 * --------------------------------------------------------------------------- */
typedef enum
{
    THPY_FAULT_NONE          = 0,
    THPY_FAULT_PIPE_LEAKING  = 1,
    THPY_FAULT_PIPE_BLOCKING = 2, /* Reserved — detection commented out */
    THPY_FAULT_CANISTER_FULL = 3,
} thpy_fault_t;

/* ---------------------------------------------------------------------------
 * Therapy request (AppMgr -> ThpyMgr)
 * --------------------------------------------------------------------------- */
typedef struct
{
    thpy_type_t type;           /* Always THPY_TYPE_CONTINUOUS at algo level  */
    float       targetPressure; /* Target vacuum pressure in mmHg (negative)  */
    bool        hasTherapyTime; /* true when therapyTimeS is valid             */
    int32_t     therapyTimeS;   /* ON-phase duration in seconds; -1 = infinite */
} thpy_req_t;

/* ---------------------------------------------------------------------------
 * Therapy status (ThpyMgr -> AppMgr / UIMgr, polled every 100 ms)
 * --------------------------------------------------------------------------- */
typedef struct
{
    thpy_type_t  type;
    thpy_cmd_t   cmd;
    float        targetPressure;  /* Setpoint in mmHg                         */
    int32_t      remTimeS;        /* Remaining phase time; -1 = infinite       */
    thpy_fault_t fault;
    float        leakPercent;
    float        vacuumPressure;  /* Measured vacuum pressure in mmHg          */
    float        batteryV;
    uint8_t      batteryChrgSts;
} thpy_status_t;

/* Legacy COMM_* enum values mapped to local constants */
#define COMM_THERAPY_TYPE_THPY_NONE     THPY_TYPE_NONE
#define COMM_THERAPY_TYPE_CONTINUOUS    THPY_TYPE_CONTINUOUS
#define COMM_THERAPY_TYPE_DYNAMIC       THPY_TYPE_CYCLIC
#define COMM_THERAPY_TYPE_INTERMITTENT  THPY_TYPE_VARIABLE

#define COMM_THERAPY_CMD_STOP           THPY_CMD_STOP
#define COMM_THERAPY_CMD_START          THPY_CMD_START
#define COMM_THERAPY_CMD_PAUSE          THPY_CMD_PAUSE

#define COMM_THERAPY_FAULT_NONE         THPY_FAULT_NONE
#define COMM_THERAPY_FAULT_PIPE_LEAKED  THPY_FAULT_PIPE_LEAKING
/* NOTE: PIPE_BLOCKED detection is not implemented; reserved for future use. */
#define COMM_THERAPY_FAULT_PIPE_BLOCKED THPY_FAULT_PIPE_BLOCKING

#ifndef LV_SIM_BUILD

#include "snsr_mgr.h"
#include "FreeRTOS.h"
#include "semphr.h"

typedef struct thpy_class_t
{
	therapy_t type;
	int32_t thpyDurationS;

	int8_t (*RunCtrlLoop)(struct thpy_class_t *this, plantData_t *snsrData);
	int8_t (*EnableThpy)(struct thpy_class_t *this);
	int8_t (*DisableThpy)(struct thpy_class_t *this);
	int8_t (*PauseThpy)(struct thpy_class_t *this);
	int8_t (*ResumeThpy)(struct thpy_class_t *this);
	int8_t (*SetPressureSp)(struct thpy_class_t *this, float sp);
	thpy_fault_t (*GetFaults)(struct thpy_class_t *this);
	bool (*IsThpyRunning)(struct thpy_class_t *this);
	int32_t (*GetRemTime)(struct thpy_class_t *this);
	int32_t (*GetDutyTime)(struct thpy_class_t *this);
	float (*GetPressureSp)(struct thpy_class_t *this);
	thpy_cmd_t (*GetThpyCmd)(struct thpy_class_t *this);
	float (*GetLeakPercent)(struct thpy_class_t *this);
	int8_t (*DeInit)(struct thpy_class_t *this);

	/* Private variables. */
	bool isInit;
	void *thpyData;
	SemaphoreHandle_t lock;
}thpy_class_t;

#endif /* LV_SIM_BUILD */

#endif /* __THPY_COMMON_H__ */
