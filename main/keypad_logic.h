#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef enum { KEY_UNKNOWN, KEY_RELEASED, KEY_SELECT, KEY_OTHER } key_class_t;
typedef struct { key_class_t candidate; uint8_t count; bool armed; } keypad_logic_t;
/* One call per 20 ms; four identical samples span at least 60 ms. */
bool keypad_step(keypad_logic_t *s, bool valid, int raw);
