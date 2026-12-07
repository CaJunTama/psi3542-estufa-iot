#include "lcd_panel.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void){
 alarm_state_t a; alarm_limits_t l={20,30,40,80,1,2}; char x[17],y[17];
 assert(alarm_init(&a,&l));
 lcd_panel_format(&a,0,0,x,y); assert(!strcmp(y,"ERRO NO SENSOR"));
 alarm_sample(&a,true,25,78);lcd_panel_format(&a,25,78,x,y);assert(!strcmp(x,"T:25C UR:78%")&&!strcmp(y,"ESTADO: NORMAL"));
 alarm_sample(&a,true,25,84);lcd_panel_format(&a,25,84,x,y);assert(!strcmp(y,"ALARME: UR ALTA"));
 alarm_silence(&a);lcd_panel_format(&a,25,84,x,y);assert(!strcmp(y,"ALARME SILENC."));
 alarm_sample(&a,false,0,0);lcd_panel_format(&a,0,0,x,y);assert(!strcmp(y,"ERRO SENSOR SIL"));
 alarm_sample(&a,true,25,78);lcd_panel_format(&a,25,78,x,y);assert(!strcmp(y,"ESTADO: NORMAL"));
 alarm_sample(&a,true,32,84);lcd_panel_format(&a,32,84,x,y);assert(!strcmp(y,"ALARME T/UR"));
 alarm_sample(&a,false,0,0);lcd_panel_format(&a,0,0,x,y);assert(!strcmp(y,"ERRO SENSOR ALRM"));
 assert(strlen(x)<=16&&strlen(y)<=16); puts("lcd_panel: OK");
}
