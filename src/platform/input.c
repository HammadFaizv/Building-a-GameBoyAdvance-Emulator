#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "input.h"
#include "../io/keypad.h"

#define MAX_BINDINGS  64

typedef struct {
    SDL_Keycode key;
    uint16_t    button;
    bool        held;
} binding_t;

typedef struct {
    const char *name;
    uint16_t    button;
    const char *default_key;
} button_def_t;

static const button_def_t buttons[] = {
    { "A",      BTN_A,   "A"      },
    { "B",      BTN_B,   "S"      },
    { "SELECT", BTN_SEL, "Tab"    },
    { "START",  BTN_STA, "Return" },
    { "RIGHT",  BTN_R,   "Right"  },
    { "LEFT",   BTN_L,   "Left"   },
    { "UP",     BTN_U,   "Up"     },
    { "DOWN",   BTN_D,   "Down"   },
    { "R",      BTN_RT,  "W"      },
    { "L",      BTN_LT,  "Q"      },
};

#define BUTTON_COUNT  (sizeof(buttons) / sizeof(buttons[0]))

static binding_t bindings[MAX_BINDINGS];
static int       binding_count;

static char *trim(char *s) {
    char *end;

    while (isspace((unsigned char)*s)) s++;

    end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) *--end = '\0';

    return s;
}

static const button_def_t *find_button(const char *name) {
    size_t i;

    for (i = 0; i < BUTTON_COUNT; i++) {
        if (!SDL_strcasecmp(name, buttons[i].name)) return &buttons[i];
    }

    return NULL;
}

static bool add_binding(SDL_Keycode key, uint16_t button) {
    if (binding_count == MAX_BINDINGS) return false;

    binding_t b = { key, button, false };
    bindings[binding_count++] = b;

    return true;
}

// Line format:  BUTTON = Key [, Key ...]   (key names as SDL_GetKeyFromName accepts them)
static uint16_t parse_file(FILE *f, const char *path) {
    char line[256];
    int n = 0;
    uint16_t bound = 0;

    while (fgets(line, sizeof(line), f)) {
        char *l = trim(line);
        char *eq, *key_name;

        n++;

        if (!*l || *l == '#') continue;

        if (!(eq = strchr(l, '='))) {
            printf("%s:%d: expected 'BUTTON = Key', ignoring line\n", path, n);
            continue;
        }

        *eq = '\0';

        const button_def_t *btn = find_button(trim(l));

        if (!btn) {
            printf("%s:%d: unknown button '%s' (A B SELECT START RIGHT LEFT UP DOWN R L)\n", path, n, trim(l));
            continue;
        }

        for (key_name = strtok(eq + 1, ","); key_name; key_name = strtok(NULL, ",")) {
            char *name = trim(key_name);
            SDL_Keycode key;

            if (!*name) continue;

            if ((key = SDL_GetKeyFromName(name)) == SDLK_UNKNOWN) {
                printf("%s:%d: unknown key '%s'\n", path, n, name);
                continue;
            }

            if (!add_binding(key, btn->button)) {
                printf("%s:%d: too many bindings (max %d)\n", path, n, MAX_BINDINGS);
                return bound;
            }

            bound |= btn->button;
        }
    }

    return bound;
}

bool input_load_bindings(const char *path) {
    FILE *f = fopen(path, "r");
    uint16_t bound = 0;
    size_t i;

    binding_count = 0;

    if (f) {
        bound = parse_file(f, path);
        fclose(f);
    } else {
        printf("%s not found, using default key bindings\n", path);
    }

    // Defaults are applied last and never take a key the file already uses.
    for (i = 0; i < BUTTON_COUNT; i++) {
        SDL_Keycode key = SDL_GetKeyFromName(buttons[i].default_key);
        int j;

        if (bound & buttons[i].button) continue;

        for (j = 0; j < binding_count && bindings[j].key != key; j++);

        if (j < binding_count) {
            printf("%s: %s has no key and its default '%s' is taken; it is unbound\n",
                path, buttons[i].name, buttons[i].default_key);
            continue;
        }

        if (f) printf("%s: %s has no key, using default '%s'\n", path, buttons[i].name, buttons[i].default_key);

        add_binding(key, buttons[i].button);
    }

    return f != NULL;
}

// A button stays pressed while any key bound to it is held.
bool input_handle_event(const SDL_Event *event) {
    if (event->type != SDL_KEYDOWN && event->type != SDL_KEYUP) return false;

    bool     pressed  = event->type == SDL_KEYDOWN;
    uint16_t affected = 0;
    int i, j;

    for (i = 0; i < binding_count; i++) {
        if (bindings[i].key == event->key.keysym.sym) {
            bindings[i].held = pressed;
            affected |= bindings[i].button;
        }
    }

    bool bound = affected != 0;

    for (i = 0; i < binding_count; i++) {
        uint16_t button = bindings[i].button;
        bool held = false;

        if (!(affected & button)) continue;

        for (j = 0; j < binding_count; j++) {
            if (bindings[j].button == button && bindings[j].held) held = true;
        }

        keypad_set_button(button, held);
        affected &= ~button;
    }

    return bound;
}
