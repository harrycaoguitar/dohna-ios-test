/* Supply the real engine globals without a second executable entry point. */
#define SDL_MAIN_HANDLED
#define main xsystem4_unused_entry
#include "../src/system4.c"
