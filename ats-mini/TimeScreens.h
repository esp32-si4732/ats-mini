#ifndef TIME_SCREENS_H
#define TIME_SCREENS_H

#include <cstdint>

// Start receiving time signals and show their map, or a status message on failure.
void timeScreensOpen();
// While open, Time Signals has the receiver chip and nothing else may use it.
bool timeScreensOpened();
// Return to the radio. Does nothing when the screens are not open.
void timeScreensClose();
// Called from loop() to receive and animate. Return whether the display needs updating.
bool timeScreensTick();
void timeScreensTurn(int16_t enc);
void timeScreensClick();
// Draw the current screen into the display sprite.
void drawTimeScreens();

#endif // TIME_SCREENS_H
