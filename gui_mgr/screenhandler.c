/*
 * screenhandler.c
 *
 * Manages active screen lifecycle and transitions across the 4 NPWT screens:
 * boot, thpy_select, thpy_config, and thpy_run.
 */

#include "screenhandler.h"
#include "app/gui_mgr.h"
#include "app_utils/assert/app_assert.h"
#include "app_utils/trice/trice.h"
#include "screens/boot_screen.h"
#include "screens/thpy_select_screen.h"
#include "screens/thpy_config_screen.h"
#include "screens/thpy_run_screen.h"
#include <stddef.h>
#include <string.h>

LV_FONT_DECLARE(mono_16);
LV_FONT_DECLARE(mono_24);

#define BAT_BAR_COUNT               4U
#define BAT_BODY_X_PX               266
#define BAT_BODY_Y_PX               10
#define BAT_BODY_W_PX               36
#define BAT_BODY_H_PX               18
#define BAT_CAP_W_PX                3
#define BAT_CAP_H_PX                8
#define BAT_BAR_W_PX                5
#define BAT_BAR_H_PX                10
#define BAT_BAR_GAP_PX              2
#define BAT_BAR_PAD_X_PX            3
#define BAT_BAR_PAD_Y_PX            2
#define BAT_LOW_LBL_X_PX            228
#define BAT_LOW_LBL_Y_PX            11
#define BAT_CHRG_LBL_X_PX           248
#define BAT_CHRG_LBL_Y_PX           11

#define BAT_MIN_VOLTAGE_V           9.2f
#define BAT_MAX_VOLTAGE_V           12.0f
#define BAT_DEFAULT_VOLTAGE_V       12.0f

typedef struct
{
    lv_obj_t *titleLabel;
    lv_obj_t *dividerLine;
    lv_obj_t *batBody;
    lv_obj_t *batCap;
    lv_obj_t *batBars[BAT_BAR_COUNT];
    lv_obj_t *batLowLabel;
    lv_obj_t *batChrgLabel;
} ui_header_t;

static screen_handle_t activeScreenHandles = { 0 };
static ui_screens_t activeScreen = UI_NO_SCREEN;
static lv_style_t styleScreen;
static ui_header_t activeHeader = { 0 };
static float cachedBatVoltageV = BAT_DEFAULT_VOLTAGE_V;
static bool cachedBatCharging = false;

static void DeleteActiveScreen(void);
static void ApplyBatteryToHeader(float batVoltageV, bool isCharging);

static void DeleteActiveScreen(void)
{
    if(activeScreenHandles.screenHandle != NULL)
    {
        /* Delete asynchronously so transitions triggered inside button
         * callbacks do not free the active object mid-event. */
        lv_obj_delete_async(activeScreenHandles.screenHandle);
        activeScreenHandles.screenHandle = NULL;
    }
    memset(&activeHeader, 0, sizeof(activeHeader));
}

static void ApplyBatteryToHeader(float batVoltageV, bool isCharging)
{
    if(activeHeader.batBody == NULL)
    {
        return;
    }

    uint8_t activeBars = 0U;
    lv_color_t barColor = lv_color_hex(0x1E8E3E);
    lv_color_t frameColor = lv_color_hex(0x005A9C);
    bool isCriticalLow = (batVoltageV <= BAT_MIN_VOLTAGE_V);
    float pct = ((batVoltageV - BAT_MIN_VOLTAGE_V) /
                 (BAT_MAX_VOLTAGE_V - BAT_MIN_VOLTAGE_V)) * 100.0f;

    if(isCharging)
    {
        frameColor = lv_color_hex(0x1E8E3E);
        if(pct >= 75.0f)
        {
            activeBars = 4U;
        }
        else if(pct >= 50.0f)
        {
            activeBars = 3U;
        }
        else if(pct >= 25.0f)
        {
            activeBars = 2U;
        }
        else
        {
            activeBars = 1U;
        }

        lv_obj_set_hidden(activeHeader.batLowLabel, true);
        lv_obj_set_hidden(activeHeader.batChrgLabel, false);
    }
    else if(isCriticalLow)
    {
        activeBars = 1U;
        barColor   = lv_color_hex(0xC62828);
        frameColor = lv_color_hex(0xC62828);
        lv_obj_set_hidden(activeHeader.batLowLabel, false);
        lv_obj_set_hidden(activeHeader.batChrgLabel, true);
    }
    else
    {
        if(pct >= 75.0f)
        {
            activeBars = 4U;
        }
        else if(pct >= 50.0f)
        {
            activeBars = 3U;
        }
        else if(pct >= 25.0f)
        {
            activeBars = 2U;
        }
        else
        {
            activeBars = 1U;
            barColor   = lv_color_hex(0xE37400);
            frameColor = lv_color_hex(0xE37400);
        }

        lv_obj_set_hidden(activeHeader.batLowLabel, true);
        lv_obj_set_hidden(activeHeader.batChrgLabel, true);
    }

    lv_obj_set_style_border_color(activeHeader.batBody, frameColor, LV_PART_MAIN);
    lv_obj_set_style_bg_color(activeHeader.batCap, frameColor, LV_PART_MAIN);

    for(uint8_t i = 0U; i < BAT_BAR_COUNT; i++)
    {
        if(i < activeBars)
        {
            lv_obj_set_style_bg_color(activeHeader.batBars[i], barColor, LV_PART_MAIN);
            lv_obj_set_hidden(activeHeader.batBars[i], false);
        }
        else
        {
            lv_obj_set_hidden(activeHeader.batBars[i], true);
        }
    }
}

void UIInit(void)
{
    GuiAcquireLock();

    lv_style_init(&styleScreen);
    lv_style_set_radius(&styleScreen, 0);
    lv_style_set_border_width(&styleScreen, 0);
    lv_style_set_bg_color(&styleScreen, lv_color_white());
    lv_style_set_bg_opa(&styleScreen, LV_OPA_COVER);

    GuiReleaseLock();
}

void UISelectScreen(ui_screens_t screenId)
{
    if((activeScreen == screenId) || (screenId == UI_NO_SCREEN) || (screenId >= UI_MAX_SCREENS))
    {
        return;
    }

    GuiAcquireLock();

    if(activeScreen != UI_NO_SCREEN)
    {
        DeleteActiveScreen();

        switch(activeScreen)
        {
            case UI_BOOT_SCREEN:
                ClearBootStateVar();
                break;

            case UI_THPY_SELECT_SCREEN:
                ClearThpySelectStateVar();
                break;

            case UI_THPY_CONFIG_SCREEN:
                ClearThpyConfigStateVar();
                break;

            case UI_THPY_RUN_SCREEN:
                ClearThpyRunStateVar();
                break;

            default:
                APP_ASSERT(0);
                break;
        }
    }

    switch(screenId)
    {
        case UI_BOOT_SCREEN:
            trice0(iD(1311), "dbg: UI : Screen -> BOOT\n");
            ShowBootScreen();
            activeScreen = UI_BOOT_SCREEN;
            break;

        case UI_THPY_SELECT_SCREEN:
            trice0(iD(1609), "dbg: UI : Screen -> THPY_SELECT\n");
            ShowThpySelectScreen();
            activeScreen = UI_THPY_SELECT_SCREEN;
            break;

        case UI_THPY_CONFIG_SCREEN:
            trice0(iD(2654), "dbg: UI : Screen -> THPY_CONFIG\n");
            ShowThpyConfigScreen();
            activeScreen = UI_THPY_CONFIG_SCREEN;
            break;

        case UI_THPY_RUN_SCREEN:
            trice0(iD(3936), "dbg: UI : Screen -> THPY_RUN\n");
            ShowThpyRunScreen();
            activeScreen = UI_THPY_RUN_SCREEN;
            break;

        default:
            APP_ASSERT(0);
            break;
    }

    GuiReleaseLock();
}

lv_obj_t *GetActiveScreenHandle(void)
{
    return activeScreenHandles.screenHandle;
}

ui_screens_t GetActiveScreenId(void)
{
    ui_screens_t screenId;

    GuiAcquireLock();
    screenId = activeScreen;
    GuiReleaseLock();

    return screenId;
}

void CreateScreen(void)
{
    activeScreenHandles.screenHandle = lv_obj_create(NULL);
    APP_ASSERT(activeScreenHandles.screenHandle != NULL);

    lv_obj_add_style(activeScreenHandles.screenHandle, &styleScreen, LV_PART_MAIN);
    lv_obj_set_size(activeScreenHandles.screenHandle, HORIZONTAL_RES, VERTICAL_RES);
    lv_screen_load(activeScreenHandles.screenHandle);
}

void UICreateHeader(lv_obj_t *scr, const char *title)
{
    memset(&activeHeader, 0, sizeof(activeHeader));

    activeHeader.titleLabel = lv_label_create(scr);
    lv_label_set_text(activeHeader.titleLabel, title);
    lv_obj_set_style_text_font(activeHeader.titleLabel, &mono_24, LV_PART_MAIN);
    lv_obj_set_style_text_color(activeHeader.titleLabel, lv_color_hex(0x005A9C), LV_PART_MAIN);
    lv_obj_set_pos(activeHeader.titleLabel, 14, 6);

    activeHeader.dividerLine = lv_obj_create(scr);
    lv_obj_set_size(activeHeader.dividerLine, HORIZONTAL_RES - 28, 2);
    lv_obj_set_pos(activeHeader.dividerLine, 14, 38);
    lv_obj_set_style_bg_color(activeHeader.dividerLine, lv_color_hex(0x005A9C), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(activeHeader.dividerLine, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(activeHeader.dividerLine, 0, LV_PART_MAIN);

    activeHeader.batLowLabel = lv_label_create(scr);
    lv_label_set_text(activeHeader.batLowLabel, "LOW");
    lv_obj_set_style_text_font(activeHeader.batLowLabel, &mono_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(activeHeader.batLowLabel, lv_color_hex(0xC62828), LV_PART_MAIN);
    lv_obj_set_pos(activeHeader.batLowLabel, BAT_LOW_LBL_X_PX, BAT_LOW_LBL_Y_PX);
    lv_obj_set_hidden(activeHeader.batLowLabel, true);

    activeHeader.batChrgLabel = lv_label_create(scr);
    lv_label_set_text(activeHeader.batChrgLabel, LV_SYMBOL_CHARGE);
    lv_obj_set_style_text_font(activeHeader.batChrgLabel, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(activeHeader.batChrgLabel, lv_color_hex(0x1E8E3E), LV_PART_MAIN);
    lv_obj_set_pos(activeHeader.batChrgLabel, BAT_CHRG_LBL_X_PX, BAT_CHRG_LBL_Y_PX);
    lv_obj_set_hidden(activeHeader.batChrgLabel, true);

    activeHeader.batBody = lv_obj_create(scr);
    lv_obj_set_size(activeHeader.batBody, BAT_BODY_W_PX, BAT_BODY_H_PX);
    lv_obj_set_pos(activeHeader.batBody, BAT_BODY_X_PX, BAT_BODY_Y_PX);
    lv_obj_set_style_radius(activeHeader.batBody, 2, LV_PART_MAIN);
    lv_obj_set_style_border_width(activeHeader.batBody, 2, LV_PART_MAIN);
    lv_obj_set_style_border_color(activeHeader.batBody, lv_color_hex(0x005A9C), LV_PART_MAIN);
    lv_obj_set_style_bg_color(activeHeader.batBody, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(activeHeader.batBody, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_pad_all(activeHeader.batBody, 0, LV_PART_MAIN);
    lv_obj_set_scrollable(activeHeader.batBody, false);

    activeHeader.batCap = lv_obj_create(scr);
    lv_obj_set_size(activeHeader.batCap, BAT_CAP_W_PX, BAT_CAP_H_PX);
    lv_obj_set_pos(activeHeader.batCap,
                   BAT_BODY_X_PX + BAT_BODY_W_PX,
                   BAT_BODY_Y_PX + ((BAT_BODY_H_PX - BAT_CAP_H_PX) / 2));
    lv_obj_set_style_radius(activeHeader.batCap, 1, LV_PART_MAIN);
    lv_obj_set_style_border_width(activeHeader.batCap, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(activeHeader.batCap, lv_color_hex(0x005A9C), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(activeHeader.batCap, LV_OPA_COVER, LV_PART_MAIN);

    for(uint8_t i = 0U; i < BAT_BAR_COUNT; i++)
    {
        int32_t barX = BAT_BAR_PAD_X_PX + ((int32_t)i * (BAT_BAR_W_PX + BAT_BAR_GAP_PX));
        lv_obj_t *bar = lv_obj_create(activeHeader.batBody);

        lv_obj_set_size(bar, BAT_BAR_W_PX, BAT_BAR_H_PX);
        lv_obj_set_pos(bar, barX, BAT_BAR_PAD_Y_PX);
        lv_obj_set_style_radius(bar, 1, LV_PART_MAIN);
        lv_obj_set_style_border_width(bar, 0, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_scrollable(bar, false);

        activeHeader.batBars[i] = bar;
    }

    ApplyBatteryToHeader(cachedBatVoltageV, cachedBatCharging);
}

void UIUpdateBattery(float batVoltageV, bool isCharging)
{
    GuiAcquireLock();
    cachedBatVoltageV = batVoltageV;
    cachedBatCharging = isCharging;
    ApplyBatteryToHeader(cachedBatVoltageV, cachedBatCharging);
    GuiReleaseLock();
}
