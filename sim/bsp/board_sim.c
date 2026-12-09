/*
 * board_sim.c
 *
 * Simulator BSP implementation.
 *
 * Keypad reads poll SDL2 keyboard state so gui_mgr.c's KeypadReadCb
 * behaves identically to hardware (arrow keys + Enter map 1:1 to the
 * 5-way switch).
 *
 * Note: KEYPAD_SW_ACTIVE_STATE in gui_mgr.c follows SW_POL_ACTIVE_HIGH in
 * config/appconfig.h, so Board_ReadSwXX adapts to that polarity.
 */

#include "board_sim.h"
#include "config/appconfig.h"
#include <SDL2/SDL.h>
#include <stdint.h>

/* --------------------------------------------------------------------------
 * Internal helper
 * -------------------------------------------------------------------------- */

static bool IsKeyDown(SDL_Scancode sc)
{
    const uint8_t *state = SDL_GetKeyboardState(NULL);
    return (state != NULL) && (state[sc] != 0U);
}

static bool ReadSw(SDL_Scancode sc)
{
    bool pressed = IsKeyDown(sc);
    return (SW_POL_ACTIVE_HIGH == 1) ? pressed : !pressed;
}

/* --------------------------------------------------------------------------
 * Keypad (follows SW_POL_ACTIVE_HIGH)
 * -------------------------------------------------------------------------- */

bool Board_ReadSwUP(void)
{
    return ReadSw(SDL_SCANCODE_UP);
}

bool Board_ReadSwDOWN(void)
{
    return ReadSw(SDL_SCANCODE_DOWN);
}

bool Board_ReadSwENTER(void)
{
    return ReadSw(SDL_SCANCODE_RETURN);
}

bool Board_ReadSwPLUS(void)
{
    return ReadSw(SDL_SCANCODE_RIGHT);
}

bool Board_ReadSwMINUS(void)
{
    return ReadSw(SDL_SCANCODE_LEFT);
}

/* --------------------------------------------------------------------------
 * No-op hardware control stubs
 * -------------------------------------------------------------------------- */

int8_t Board_InitPeripherals(void)
{
    return 0; /* APP_ERR_NONE */
}

int8_t Board_EnableDisplayCS(bool en)
{
    (void)en;
    return 0;
}

int8_t Board_CtrlDisplayReset(bool en)
{
    (void)en;
    return 0;
}

int8_t Board_CtrlDisplayRS(bool en)
{
    (void)en;
    return 0;
}

int8_t Board_CtrlDisplayBacklight(bool en)
{
    (void)en;
    return 0;
}
