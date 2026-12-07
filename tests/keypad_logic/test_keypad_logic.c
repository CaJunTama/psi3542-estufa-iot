#include <assert.h>
#include <stdio.h>
#include "keypad_logic.h"
#include "alarm_logic.h"
static int samples(keypad_logic_t *s,int raw,int n){int count=0;while(n--)count+=keypad_step(s,true,raw);return count;}
int main(void){
 keypad_logic_t k={0};
 assert(samples(&k,2833,10)==0); /* boot held */
 assert(samples(&k,4095,4)==0);
 assert(samples(&k,2800,3)==0); assert(samples(&k,4095,4)==0); /* bounce */
 assert(samples(&k,2866,4)==1);assert(samples(&k,2833,100)==0);
 assert(samples(&k,4095,3)==0);assert(samples(&k,2833,4)==0); /* no confirmed release */
 int other[]={0,383,438,1102,1198,1790,1889,2400,3300};
 for(unsigned i=0;i<sizeof(other)/sizeof(other[0]);i++){
   assert(samples(&k,4095,4)==0);assert(samples(&k,other[i],5)==0);assert(samples(&k,2833,5)==0);
 }
 assert(samples(&k,4095,4)==0);assert(!keypad_step(&k,false,0));assert(samples(&k,2833,5)==0);
 alarm_state_t a;alarm_limits_t l={20,30,40,80,1,2};assert(alarm_init(&a,&l));
 alarm_sample(&a,true,25,75);assert(samples(&k,4095,4)==0);if(samples(&k,2833,4))alarm_silence(&a);assert(alarm_mode(&a)==ALARM_NORMAL);
 alarm_sample(&a,true,25,83);assert(alarm_buzzer_requested(&a));assert(samples(&k,2833,20)==0);
 assert(samples(&k,4095,4)==0);if(samples(&k,2833,4))alarm_silence(&a);assert(alarm_mode(&a)==ALARM_SILENCED);assert(!alarm_buzzer_requested(&a));
 alarm_sample(&a,true,25,79);assert(alarm_mode(&a)==ALARM_SILENCED);
 alarm_sample(&a,false,0,0);assert(alarm_mode(&a)==ALARM_SILENCED);
 alarm_sample(&a,true,25,78);assert(alarm_mode(&a)==ALARM_NORMAL);
 alarm_sample(&a,true,25,81);assert(alarm_mode(&a)==ALARM_ACTIVE);assert(samples(&k,2833,20)==0);
 puts("PASS: keypad debounce, edges, other keys, fault, alarm silence and rearm");return 0;
}
