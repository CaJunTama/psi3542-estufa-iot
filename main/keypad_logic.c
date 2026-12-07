#include "keypad_logic.h"
bool keypad_step(keypad_logic_t *s, bool valid, int raw)
{
    if (!valid || raw<0 || raw>4095) { *s=(keypad_logic_t){0}; return false; }
    key_class_t k = raw>=3800 ? KEY_RELEASED :
        (raw>=2500 && raw<=3200 ? KEY_SELECT : KEY_OTHER);
    if(k!=s->candidate){s->candidate=k;s->count=1;}
    else if(s->count<4) ++s->count;
    if(s->count!=4) return false;
    if(k==KEY_RELEASED){s->armed=true;return false;}
    bool emit=k==KEY_SELECT && s->armed;
    s->armed=false;
    return emit;
}
