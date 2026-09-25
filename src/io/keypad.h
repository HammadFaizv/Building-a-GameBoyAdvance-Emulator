#ifndef GBA_IO_KEYPAD_H
#define GBA_IO_KEYPAD_H

/*
 * Keypad registers (0x04000130-0x04000133): KEYINPUT, the button state the
 * game reads, and KEYCNT, the keypad interrupt condition. Platform code reports
 * button changes through keypad_set_button; which host key maps to which
 * button is decided in platform/input.c.
 */

#include <stdint.h>
#include <stdbool.h>

#include "io_regs.h"

// KEYINPUT bits. The register is active low: a cleared bit means pressed.
#define BTN_A    (1 << 0)
#define BTN_B    (1 << 1)
#define BTN_SEL  (1 << 2)
#define BTN_STA  (1 << 3)
#define BTN_R    (1 << 4)
#define BTN_L    (1 << 5)
#define BTN_U    (1 << 6)
#define BTN_D    (1 << 7)
#define BTN_RT   (1 << 8)
#define BTN_LT   (1 << 9)

#define BTN_ALL  0x3ff

// KEYCNT: bits 0-9 select buttons, then:
#define KEYCNT_IRQ  (1 << 14)
#define KEYCNT_AND  (1 << 15) // IRQ when all selected buttons are held (else any)

extern io_reg key_input;
extern io_reg key_cnt;

void keypad_init(void);

void keypad_set_button(uint16_t button, bool pressed);

uint8_t keypad_read(uint32_t address);
void keypad_write(uint32_t address, uint8_t value);

#endif
