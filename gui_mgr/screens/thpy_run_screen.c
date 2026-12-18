/*
 * thpy_run_screen.c
 *
 * Therapy running screen using simple LVGL button widgets for PAUSE/RESUME and STOP.
 * UP/DOWN moves focus between PAUSE/RESUME and STOP, ENTER executes.
 */

#include "thpy_run_screen.h"
#include "thpy_config_screen.h"
#include "screenhandler.h"
#include "app/app_mgr.h"
#include "app/gui_mgr.h"
#include "config/appconfig.h"
#include "app_utils/trice/trice.h"
#include "app_middlewares/lvgl/lvgl.h"
#include <stdio.h>
#include <string.h>

LV_FONT_DECLARE(mono_16);
LV_FONT_DECLARE(mono_24);

#define RUN_TIMER_PERIOD_MS         1000U
#define RUN_BTN_W_PX                116
#define RUN_BTN_H_PX                38
#define RUN_ACTION_Y_PX             186
#define RUN_PAUSE_X_PX              28
#define RUN_STOP_X_PX               176

typedef struct
{
    lv_obj_t *screenHandle;
    lv_obj_t *setPressLabel;
    lv_obj_t *setPressRow;
    lv_obj_t *setPressMaxLabel;
    lv_obj_t *setPressMinLabel;
    lv_obj_t *achPressRow;
    lv_obj_t *achPressValLabel;
    lv_obj_t *elapsedRow;
    lv_obj_t *elapsedPrefixLabel;
    lv_obj_t *elapsedValLabel;
    lv_obj_t *faultRow;
    lv_obj_t *faultLabel;
    lv_obj_t *faultValLabel;
    lv_obj_t *pauseBtn;
    lv_obj_t *pauseLabel;
    lv_obj_t *stopBtn;
    lv_timer_t *elapsedTimer;
    bool isOnPhase;
    bool isPaused;
    uint32_t elapsedSec;
    int16_t activeSetpointMmHg;
    int16_t achievedPressureMmHg;
    thpy_fault_t fault;
    float leakPercent;
} thpy_run_components_t;

static thpy_run_components_t runUi = { 0 };

static const char *ModeName(thpy_sel_mode_t mode)
{
    switch(mode)
    {
        case THPY_SEL_CONTINUOUS: return "CONTINUOUS";
        case THPY_SEL_CYCLIC:     return "CYCLIC";
        case THPY_SEL_VARIABLE:   return "VARIABLE";
        default:                  return "THERAPY";
    }
}

static void FormatFaultText(thpy_fault_t fault, float leakPct,
                            char *labelBuf, size_t labelLen,
                            char *valBuf, size_t valLen)
{
    switch(fault)
    {
        case THPY_FAULT_PIPE_LEAKING:
            if(leakPct > 100.0f)
            {
                leakPct = 100.0f;
            }
            else if(leakPct < 0.0f)
            {
                leakPct = 0.0f;
            }

            snprintf(labelBuf, labelLen, "FAULT: PIPE LEAK : ");
            snprintf(valBuf, valLen, "%d%%", (int)leakPct);
            break;
        case THPY_FAULT_PIPE_BLOCKING:
            snprintf(labelBuf, labelLen, "FAULT: PIPE BLOCK");
            valBuf[0] = '\0';
            break;
        case THPY_FAULT_CANISTER_FULL:
            snprintf(labelBuf, labelLen, "FAULT: CANISTER FULL");
            valBuf[0] = '\0';
            break;
        default:
            labelBuf[0] = '\0';
            valBuf[0] = '\0';
            break;
    }
}

static int16_t DisplayVacuumMmHg(float pressureMmHg)
{
    return (pressureMmHg >= 0.0f) ? 0 : (int16_t)(-pressureMmHg);
}

static void ApplySetPressLabelStyle(lv_obj_t *lbl, bool isActive)
{
    lv_obj_set_style_text_font(lbl, isActive ? &mono_24 : &mono_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl,
                                lv_color_hex(isActive ? 0x005A9C : 0x1A1A1A),
                                LV_PART_MAIN);
}

static bool IsPressureAchieved(int16_t achievedMmHg, int16_t setpointMmHg)
{
    int32_t diff = (int32_t)achievedMmHg - (int32_t)setpointMmHg;
    if(diff < 0)
    {
        diff = -diff;
    }

    int32_t tol = (int32_t)setpointMmHg / 10;
    return (diff <= tol);
}

static lv_obj_t *CreateMetricRow(lv_obj_t *parent, int32_t yPos)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, HORIZONTAL_RES - 32, LV_SIZE_CONTENT);
    lv_obj_set_pos(row, 16, yPos);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 2, LV_PART_MAIN);
    return row;
}

static void RefreshDynamicLabels(void)
{
    const thpy_config_t *cfg = ThpyConfigGet();
    char buf[48];

    if(cfg->mode == THPY_SEL_CONTINUOUS)
    {
        snprintf(buf, sizeof(buf), "%d",
                 (int)DisplayVacuumMmHg((float)cfg->pressureMmHg));
        lv_label_set_text(runUi.setPressLabel, buf);
        ApplySetPressLabelStyle(runUi.setPressLabel, true);
    }
    else
    {
        int16_t maxPress = DisplayVacuumMmHg((float)cfg->maxPressureMmHg);
        int16_t minPress = (cfg->mode == THPY_SEL_CYCLIC)
                           ? 0
                           : DisplayVacuumMmHg((float)cfg->minPressureMmHg);

        snprintf(buf, sizeof(buf), "%d", (int)maxPress);
        lv_label_set_text(runUi.setPressMaxLabel, buf);
        ApplySetPressLabelStyle(runUi.setPressMaxLabel, runUi.isOnPhase);

        snprintf(buf, sizeof(buf), "%d", (int)minPress);
        lv_label_set_text(runUi.setPressMinLabel, buf);
        ApplySetPressLabelStyle(runUi.setPressMinLabel, !runUi.isOnPhase);
    }

    snprintf(buf, sizeof(buf), "%d", (int)runUi.achievedPressureMmHg);
    lv_label_set_text(runUi.achPressValLabel, buf);
    lv_obj_set_style_text_font(runUi.achPressValLabel, &mono_24, LV_PART_MAIN);
    bool isAchieved = IsPressureAchieved(runUi.achievedPressureMmHg, runUi.activeSetpointMmHg);
    lv_obj_set_style_text_color(runUi.achPressValLabel,
                                lv_color_hex(isAchieved ? 0x1E8E3E : 0x005A9C),
                                LV_PART_MAIN);

    uint32_t days = runUi.elapsedSec / 86400U;
    lv_label_set_text(runUi.elapsedPrefixLabel, "Time : ");
    if(days > 0U)
    {
        uint32_t hours = (runUi.elapsedSec % 86400U) / 3600U;
        uint32_t mins  = (runUi.elapsedSec % 3600U) / 60U;
        snprintf(buf, sizeof(buf), "%02ud:%02uh:%02um",
                 (unsigned)days, (unsigned)hours, (unsigned)mins);
    }
    else
    {
        uint32_t hours = runUi.elapsedSec / 3600U;
        uint32_t mins  = (runUi.elapsedSec % 3600U) / 60U;
        uint32_t secs  = runUi.elapsedSec % 60U;
        snprintf(buf, sizeof(buf), "%02u:%02u:%02u",
                 (unsigned)hours, (unsigned)mins, (unsigned)secs);
    }
    lv_label_set_text(runUi.elapsedValLabel, buf);

    char valBuf[16];
    FormatFaultText(runUi.fault, runUi.leakPercent, buf, sizeof(buf), valBuf, sizeof(valBuf));
    lv_label_set_text(runUi.faultLabel, buf);
    lv_label_set_text(runUi.faultValLabel, valBuf);
    lv_label_set_text(runUi.pauseLabel, runUi.isPaused ? "RESUME" : "PAUSE");
}

static void ElapsedTimerCb(lv_timer_t *timer)
{
    (void)timer;
    if(!runUi.isPaused)
    {
        runUi.elapsedSec++;
        RefreshDynamicLabels();
    }
}

static void PauseBtnClickCb(lv_event_t *e)
{
    (void)e;
    int8_t ret;

    if(runUi.isPaused)
    {
        ret = AppMgrResumeTherapy();
        if(ret == APP_ERR_NONE)
        {
            runUi.isPaused = false;
            RefreshDynamicLabels();
        }
        else
        {
            trice32(iD(5202), "dbg: UI : AppMgrResumeTherapy failed: %d\n", ret);
        }
    }
    else
    {
        ret = AppMgrPauseTherapy();
        if(ret == APP_ERR_NONE)
        {
            runUi.isPaused = true;
            RefreshDynamicLabels();
        }
        else
        {
            trice32(iD(5203), "dbg: UI : AppMgrPauseTherapy failed: %d\n", ret);
        }
    }
}

static void StopBtnClickCb(lv_event_t *e)
{
    (void)e;
    int8_t ret = AppMgrStopTherapy();
    if(ret == APP_ERR_NONE)
    {
        UISelectScreen(UI_THPY_CONFIG_SCREEN);
    }
    else
    {
        trice32(iD(5204), "dbg: UI : AppMgrStopTherapy failed: %d\n", ret);
    }
}

static void ActionBtnKeyCb(lv_event_t *e)
{
    uint32_t key = lv_event_get_key(e);
    lv_group_t *grp = lv_group_get_default();

    if(grp == NULL)
    {
        return;
    }

    if(key == LV_KEY_DOWN)
    {
        lv_group_focus_next(grp);
    }
    else if(key == LV_KEY_UP)
    {
        lv_group_focus_prev(grp);
    }
}

static void StyleActionButton(lv_obj_t *btn, uint32_t focusColorHex)
{
    lv_obj_set_style_bg_color(btn, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_border_color(btn, lv_color_hex(focusColorHex), LV_PART_MAIN);
    lv_obj_set_style_border_width(btn, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 6, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN);
    lv_obj_set_style_text_color(btn, lv_color_hex(0x1A1A1A), LV_PART_MAIN);

    lv_obj_set_style_bg_color(btn, lv_color_hex(focusColorHex), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_set_style_text_color(btn, lv_color_white(), LV_PART_MAIN | LV_STATE_FOCUSED);
}

void ShowThpyRunScreen(void)
{
    CreateScreen();
    lv_obj_t *scr = GetActiveScreenHandle();
    lv_group_t *grp = lv_group_get_default();

    runUi.screenHandle         = scr;
    runUi.isOnPhase            = true;
    runUi.isPaused             = false;
    runUi.elapsedSec           = 0U;
    runUi.achievedPressureMmHg = 0;
    runUi.fault                = THPY_FAULT_NONE;
    runUi.leakPercent          = 0.0f;

    const thpy_config_t *cfg = ThpyConfigGet();
    runUi.activeSetpointMmHg = (cfg->mode == THPY_SEL_CONTINUOUS)
                               ? DisplayVacuumMmHg((float)cfg->pressureMmHg)
                               : DisplayVacuumMmHg((float)cfg->maxPressureMmHg);
    UICreateHeader(scr, ModeName(cfg->mode));

    runUi.setPressRow = CreateMetricRow(scr, 48);
    lv_obj_set_pos(runUi.setPressRow, 12, 48);

    lv_obj_t *prefixLbl = lv_label_create(runUi.setPressRow);
    lv_label_set_text(prefixLbl, "Set Press (mmHg) : ");
    lv_obj_set_style_text_font(prefixLbl, &mono_16, LV_PART_MAIN);

    if(cfg->mode == THPY_SEL_CONTINUOUS)
    {
        runUi.setPressLabel = lv_label_create(runUi.setPressRow);
    }
    else
    {
        runUi.setPressMaxLabel = lv_label_create(runUi.setPressRow);

        lv_obj_t *sepLbl = lv_label_create(runUi.setPressRow);
        lv_label_set_text(sepLbl, " / ");
        lv_obj_set_style_text_font(sepLbl, &mono_16, LV_PART_MAIN);

        runUi.setPressMinLabel = lv_label_create(runUi.setPressRow);
    }

    runUi.achPressRow = CreateMetricRow(scr, 78);
    lv_obj_set_pos(runUi.achPressRow, 12, 78);

    lv_obj_t *achPrefixLbl = lv_label_create(runUi.achPressRow);
    lv_label_set_text(achPrefixLbl, "Achieved (mmHg)  : ");
    lv_obj_set_style_text_font(achPrefixLbl, &mono_16, LV_PART_MAIN);

    runUi.achPressValLabel = lv_label_create(runUi.achPressRow);

    runUi.elapsedRow = CreateMetricRow(scr, 108);
    lv_obj_set_width(runUi.elapsedRow, LV_SIZE_CONTENT);
    lv_obj_align(runUi.elapsedRow, LV_ALIGN_TOP_MID, 0, 108);

    runUi.elapsedPrefixLabel = lv_label_create(runUi.elapsedRow);
    lv_obj_set_style_text_font(runUi.elapsedPrefixLabel, &mono_16, LV_PART_MAIN);

    runUi.elapsedValLabel = lv_label_create(runUi.elapsedRow);
    lv_obj_set_style_text_font(runUi.elapsedValLabel, &mono_24, LV_PART_MAIN);
    lv_obj_set_style_text_color(runUi.elapsedValLabel, lv_color_hex(0xD93025), LV_PART_MAIN);

    runUi.faultRow = CreateMetricRow(scr, 138);
    lv_obj_set_pos(runUi.faultRow, 12, 138);

    runUi.faultLabel = lv_label_create(runUi.faultRow);
    lv_obj_set_style_text_font(runUi.faultLabel, &mono_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(runUi.faultLabel, lv_color_hex(0xD93025), LV_PART_MAIN);

    runUi.faultValLabel = lv_label_create(runUi.faultRow);
    lv_obj_set_style_text_font(runUi.faultValLabel, &mono_24, LV_PART_MAIN);
    lv_obj_set_style_text_color(runUi.faultValLabel, lv_color_hex(0xD93025), LV_PART_MAIN);

    runUi.pauseBtn = lv_button_create(scr);
    lv_obj_set_size(runUi.pauseBtn, RUN_BTN_W_PX, RUN_BTN_H_PX);
    lv_obj_set_pos(runUi.pauseBtn, RUN_PAUSE_X_PX, RUN_ACTION_Y_PX);
    StyleActionButton(runUi.pauseBtn, 0x005A9C);
    lv_obj_add_event_cb(runUi.pauseBtn, PauseBtnClickCb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(runUi.pauseBtn, ActionBtnKeyCb, LV_EVENT_KEY, NULL);

    runUi.pauseLabel = lv_label_create(runUi.pauseBtn);
    lv_obj_set_style_text_font(runUi.pauseLabel, &mono_16, LV_PART_MAIN);
    lv_obj_center(runUi.pauseLabel);

    runUi.stopBtn = lv_button_create(scr);
    lv_obj_set_size(runUi.stopBtn, RUN_BTN_W_PX, RUN_BTN_H_PX);
    lv_obj_set_pos(runUi.stopBtn, RUN_STOP_X_PX, RUN_ACTION_Y_PX);
    StyleActionButton(runUi.stopBtn, 0xD93025);
    lv_obj_add_event_cb(runUi.stopBtn, StopBtnClickCb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(runUi.stopBtn, ActionBtnKeyCb, LV_EVENT_KEY, NULL);

    lv_obj_t *stopLbl = lv_label_create(runUi.stopBtn);
    lv_label_set_text(stopLbl, "STOP");
    lv_obj_set_style_text_font(stopLbl, &mono_16, LV_PART_MAIN);
    lv_obj_center(stopLbl);

    RefreshDynamicLabels();

    runUi.elapsedTimer = lv_timer_create(ElapsedTimerCb, RUN_TIMER_PERIOD_MS, NULL);

    if(grp != NULL)
    {
        lv_group_add_obj(grp, runUi.pauseBtn);
        lv_group_add_obj(grp, runUi.stopBtn);
        lv_group_focus_obj(runUi.pauseBtn);
    }
}

void ClearThpyRunStateVar(void)
{
    if(runUi.elapsedTimer != NULL)
    {
        lv_timer_delete(runUi.elapsedTimer);
        runUi.elapsedTimer = NULL;
    }

    lv_group_t *grp = lv_group_get_default();
    if(grp != NULL)
    {
        lv_group_remove_all_objs(grp);
    }

    memset(&runUi, 0, sizeof(thpy_run_components_t));
}

void ThpyRunUpdateStatus(const thpy_status_t *status)
{
    if(status == NULL)
    {
        return;
    }

    GuiAcquireLock();
    if(GetActiveScreenId() == UI_THPY_RUN_SCREEN)
    {
        const thpy_config_t *cfg = ThpyConfigGet();
        int16_t achieved = DisplayVacuumMmHg(status->vacuumPressure);
        int16_t setpoint = DisplayVacuumMmHg(status->targetPressure);
        if((setpoint > 0) && (achieved > setpoint))
        {
            achieved = setpoint;
        }

        /* Reset per-phase elapsed timer when CYCLIC / VARIABLE switches ON <-> OFF. */
        if(status->type != THPY_TYPE_NONE)
        {
            runUi.activeSetpointMmHg = setpoint;

            if(cfg->mode != THPY_SEL_CONTINUOUS)
            {
                bool onPhaseNow = (setpoint == DisplayVacuumMmHg((float)cfg->maxPressureMmHg));
                if(onPhaseNow != runUi.isOnPhase)
                {
                    runUi.isOnPhase  = onPhaseNow;
                    runUi.elapsedSec = 0U;
                    if(runUi.elapsedTimer != NULL)
                    {
                        lv_timer_reset(runUi.elapsedTimer);
                    }
                }
            }
        }

        runUi.achievedPressureMmHg = achieved;
        runUi.isPaused             = (status->cmd == THPY_CMD_PAUSE);
        runUi.fault                = status->fault;
        runUi.leakPercent          = status->leakPercent;
        RefreshDynamicLabels();
    }
    GuiReleaseLock();
}
