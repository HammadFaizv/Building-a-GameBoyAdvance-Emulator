#ifndef GBA_IO_KEYPAD_H
#define GBA_IO_KEYPAD_H

/*
 * Keypad input register (KEYINPUT) and optional keypad IRQ condition.
 *
 * main.c (key_input handling), io.c
 *
 * TEMPLATE ONLY: structure and public API surface, no logic ported yet.
 */

#include <stdint.h>
#include <stdbool.h>

//Reset the keypad register to all-buttons-released.
void keypad_init(void);

//Update the raw pressed/released state for all buttons.
void keypad_set_state(uint16_t buttons_mask);

//Return the current KEYINPUT register value.
uint16_t keypad_read(void);

#endif
