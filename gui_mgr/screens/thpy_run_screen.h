/*
 * thpy_run_screen.h
 */

#ifndef __THPY_RUN_SCREEN_H__
#define __THPY_RUN_SCREEN_H__		1

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "app/thpy_common.h"

void ShowThpyRunScreen(void);
void ClearThpyRunStateVar(void);
void ThpyRunUpdateStatus(const thpy_status_t *status, uint32_t thpyRunTimeS);

#ifdef __cplusplus
}
#endif

#endif /* __THPY_RUN_SCREEN_H__ */
