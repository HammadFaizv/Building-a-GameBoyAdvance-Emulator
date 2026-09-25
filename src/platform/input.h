#ifndef GBA_PLATFORM_INPUT_H
#define GBA_PLATFORM_INPUT_H

/*
 * Keyboard -> GBA button mapping. Bindings come from a keybinds.cfg file
 * (see roms/keybinds.cfg); key presses are forwarded to io/keypad.
 */

#include <stdbool.h>

#include <SDL2/SDL.h>

#define INPUT_CONFIG_NAME  "keybinds.cfg"

// Load bindings from `path`. Any button the file leaves unbound (or a missing
// file) falls back to the built-in default. Returns false if the file could
// not be opened.
bool input_load_bindings(const char *path);

// Apply a key event to the keypad. Returns true if the key is bound.
bool input_handle_event(const SDL_Event *event);

#endif
