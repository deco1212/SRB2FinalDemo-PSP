// psp/i_pspinput.c
// PSP buttons -> standard SRB2 input events.
//
// Events are posted only when a button changes state, exactly like a
// keyboard or joystick, so the menus and G_BuildTiccmd work unmodified.
//   D-pad, analog stick  -> arrow keys  (menu navigation; default move/turn)
//   Cross/Circle/Square/Triangle/L/R/Select -> KEY_JOY1+n, in the button
//                           order of the PSP SDL joystick driver, so the menu's
//                           own JOY mapping applies (Cross = confirm, Circle = back)
//   Start                -> Escape (opens/closes the menu)
// Gameplay bindings for the JOY buttons are in G_Controldefault (g_input.c).
#include <pspctrl.h>

#include "../doomdef.h"
#include "../d_event.h"
#include "../d_main.h"
#include "../keys.h"
#include "../g_input.h"
#include "i_pspinput.h"

#define ANALOG_DEADZONE 48 // stick reads 0..255, centre 128

typedef struct
{
	unsigned int button; // PSP_CTRL_* mask
	int key;             // SRB2 key sent for it
} pspkey_t;

static const pspkey_t pspkeys[] =
{
	{PSP_CTRL_TRIANGLE, KEY_JOY1 + 0},
	{PSP_CTRL_CIRCLE,   KEY_JOY1 + 1},
	{PSP_CTRL_CROSS,    KEY_JOY1 + 2},
	{PSP_CTRL_SQUARE,   KEY_JOY1 + 3},
	{PSP_CTRL_LTRIGGER, KEY_JOY1 + 4},
	{PSP_CTRL_RTRIGGER, KEY_JOY1 + 5},
	{PSP_CTRL_SELECT,   KEY_JOY1 + 10},
	{PSP_CTRL_START,    KEY_ESCAPE},
	{PSP_CTRL_UP,       KEY_UPARROW},
	{PSP_CTRL_DOWN,     KEY_DOWNARROW},
	{PSP_CTRL_LEFT,     KEY_LEFTARROW},
	{PSP_CTRL_RIGHT,    KEY_RIGHTARROW},
};

static unsigned int lastbuttons = 0;
static boolean initialized = false;

// The analog stick acts as a second D-pad
static unsigned int AnalogAsDpad(const SceCtrlData *pad)
{
	unsigned int b = 0;
	if (pad->Lx < 128 - ANALOG_DEADZONE) b |= PSP_CTRL_LEFT;
	if (pad->Lx > 128 + ANALOG_DEADZONE) b |= PSP_CTRL_RIGHT;
	if (pad->Ly < 128 - ANALOG_DEADZONE) b |= PSP_CTRL_UP;
	if (pad->Ly > 128 + ANALOG_DEADZONE) b |= PSP_CTRL_DOWN;
	return b;
}

void I_PSPPollInput(void)
{
	SceCtrlData pad;
	unsigned int buttons, changed;
	size_t i;

	if (!initialized)
	{
		sceCtrlSetSamplingCycle(0);
		sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
		initialized = true;
	}

	if (sceCtrlPeekBufferPositive(&pad, 1) < 1)
		return;

	buttons = pad.Buttons | AnalogAsDpad(&pad);
	changed = buttons ^ lastbuttons;
	lastbuttons = buttons;

	for (i = 0; i < sizeof(pspkeys) / sizeof(pspkeys[0]); i++)
	{
		event_t event;
		if (!(changed & pspkeys[i].button))
			continue;
		event.type = (buttons & pspkeys[i].button) ? ev_keydown : ev_keyup;
		event.data1 = pspkeys[i].key;
		event.data2 = event.data3 = 0;
		D_PostEvent(&event);
	}
}
