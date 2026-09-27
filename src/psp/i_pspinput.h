// psp/i_pspinput.h
#ifndef __I_PSPINPUT__
#define __I_PSPINPUT__

/// Read the PSP buttons and post a key event for each one that changed.
/// Called once per frame from I_GetJoystickEvents.
void I_PSPPollInput(void);

#endif
