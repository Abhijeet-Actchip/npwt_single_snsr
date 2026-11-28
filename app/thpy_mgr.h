/*
 * thpy_mgr.h
 *
 *  Created on: Feb 17, 2025
 *      Author: Mahesh Murty
 */

#ifndef __THPY_MGR_H__
#define __THPY_MGR_H__				1

#include <stdint.h>
#include "thpy_common.h"

/*
 * Initialises the ThpyMgr: creates mutexes, periodic timer, and task.
 * Must be called once at startup, before any other ThpyMgr API.
 */
int8_t ThpyMgrInit(void);

/*
 * Starts therapy with the given request parameters.
 * Acquires stateLock, stops any running therapy, inits algo, sets SP.
 * Returns APP_ERR_NONE on success, or a negative error code.
 */
int8_t ThpyMgrRunTherapy(const thpy_req_t *req);

/*
 * Stops any running therapy. Returns APP_ERR_NONE.
 */
int8_t ThpyMgrStopTherapy(void);

/*
 * Pauses a running therapy. Returns APP_ERR_NONE or APP_ERR_INV_STATE.
 */
int8_t ThpyMgrPauseTherapy(void);

/*
 * Resumes a paused therapy. Returns APP_ERR_NONE or APP_ERR_INV_STATE.
 */
int8_t ThpyMgrResumeTherapy(void);

/*
 * Copies the latest therapy status into *out under statusLock.
 * Returns APP_ERR_NONE, or APP_ERR_INV_ARG if out == NULL.
 */
int8_t ThpyMgrGetTherapyStatus(thpy_status_t *out);

void ThpyMgrPrintDiags(void);

#endif /* __THPY_MGR_H__ */
