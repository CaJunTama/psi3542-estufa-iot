#include "lcd_panel.h"
#include <stdio.h>

void lcd_panel_format(const alarm_state_t *a, float t, float h, char l1[17], char l2[17])
{
    const alarm_mode_t mode=alarm_mode(a);
    if (!a->sensor_ok) {
        snprintf(l1,17,"T:--C UR:--%%");
        snprintf(l2,17,"%s", mode==ALARM_ACTIVE ? "ERRO SENSOR ALRM" :
                             mode==ALARM_SILENCED ? "ERRO SENSOR SIL" : "ERRO NO SENSOR");
        return;
    }
    snprintf(l1,17,"T:%dC UR:%d%%",(int)t,(int)h);
    const char *status="ESTADO: NORMAL";
    if (mode==ALARM_SILENCED) status="ALARME SILENC.";
    else if (mode==ALARM_ACTIVE) {
        unsigned n=a->temp_low+a->temp_high+a->humidity_low+a->humidity_high;
        if (n>1) status="ALARME T/UR";
        else if (a->temp_low) status="ALARME: T BAIXA";
        else if (a->temp_high) status="ALARME: T ALTA";
        else if (a->humidity_low) status="ALARME: UR BAIXA";
        else if (a->humidity_high) status="ALARME: UR ALTA";
    }
    snprintf(l2,17,"%s",status);
}
