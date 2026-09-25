#include "keypad.h"

io_reg key_input;
io_reg key_cnt;

void keypad_init(void) {
    key_input.w = BTN_ALL;
    key_cnt.w   = 0;
}

static void keypad_check_irq(void) {
    if (!(key_cnt.w & KEYCNT_IRQ)) return;

    uint16_t held     = ~key_input.w & BTN_ALL;
    uint16_t selected = key_cnt.w & BTN_ALL;
    bool     hit;

    if (key_cnt.w & KEYCNT_AND)
        hit = selected && (held & selected) == selected;
    else
        hit = (held & selected) != 0;

    if (hit) trigger_irq(KEYPAD_FLAG);
}

void keypad_set_button(uint16_t button, bool pressed) {
    uint32_t old = key_input.w;

    if (pressed)
        key_input.w &= ~button;
    else
        key_input.w |= button;

    if (key_input.w != old) keypad_check_irq();
}

uint8_t keypad_read(uint32_t address) {
    switch (address & 3) {
        case 0:  return key_input.b.b0;
        case 1:  return key_input.b.b1 & 0x03;
        case 2:  return key_cnt.b.b0;
        default: return key_cnt.b.b1 & 0xc3;
    }
}

// KEYINPUT is read-only.
void keypad_write(uint32_t address, uint8_t value) {
    switch (address & 3) {
        case 2: key_cnt.b.b0 = value;        break;
        case 3: key_cnt.b.b1 = value & 0xc3; break;
        default: return;
    }

    keypad_check_irq();
}
