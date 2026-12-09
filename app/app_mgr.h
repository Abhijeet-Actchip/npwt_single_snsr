/*
 * app_mgr.h
 *
 *  Created on: Feb 17, 2025
 *      Author: Mahesh Murty
 */

#ifndef __APP_MGR_H__
#define __APP_MGR_H__				1

#include <stdint.h>
#include "thpy_common.h"
#include "gui_mgr/screens/thpy_config_screen.h"

int8_t AppMgrInit(void);

/*
 * Starts therapy from the UI config.
 * Builds thpy_req_t from cfg, calls ThpyMgrRunTherapy().
 * Returns APP_ERR_NONE on success, APP_ERR_LOW_BAT if battery voltage is
 * at or below threshold, or another negative error code.
 */
int8_t AppMgrStartTherapy(const thpy_config_t *cfg);

/*
 * Pauses / resumes / stops therapy. All proxy directly to ThpyMgr.
 */
int8_t AppMgrPauseTherapy(void);
int8_t AppMgrResumeTherapy(void);
int8_t AppMgrStopTherapy(void);

void AppMgrPrintDiags(void);

#endif /* __APP_MGR_H__ */
