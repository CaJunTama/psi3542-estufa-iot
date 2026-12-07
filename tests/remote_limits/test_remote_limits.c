#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "alarm_logic.h"
#include "cloud_command.h"
static const char *topic="psi3542/psi3542-monitor-estufa/command";
static esp_err_t decode(const char *s, cloud_command_t *out) {
    return cloud_command_decode(topic,topic,strlen(topic),s,strlen(s),out);
}
int main(void) {
    const alarm_limits_t defaults={20,30,40,80,1,2};
    alarm_state_t a; cloud_command_t cmd;
    assert(alarm_init(&a,&defaults));
    alarm_sample(&a,true,26,72);
    assert(decode("{\"temp_min\":20,\"temp_max\":30,\"humidity_min\":40,\"humidity_max\":70}",&cmd)==ESP_OK);
    assert(cmd.type==CLOUD_COMMAND_LIMITS_SET);
    assert(alarm_apply_remote_limits(&a,&cmd.data.limits,true,26,72));
    assert(a.humidity_high && alarm_buzzer_requested(&a));
    alarm_silence(&a);
    assert(alarm_apply_remote_limits(&a,&cmd.data.limits,true,26,69));
    assert(a.humidity_high && alarm_mode(&a)==ALARM_SILENCED);
    assert(!alarm_apply_remote_limits(&a,&defaults,false,0,0));
    assert(a.limits.humidity_max==70 && alarm_mode(&a)==ALARM_SILENCED);
    assert(alarm_apply_remote_limits(&a,&defaults,true,26,72));
    assert(alarm_mode(&a)==ALARM_NORMAL && !a.silenced);
    assert(alarm_apply_remote_limits(&a,&cmd.data.limits,true,26,72));
    assert(alarm_buzzer_requested(&a));
    alarm_silence(&a);
    alarm_limits_t changed=cmd.data.limits; changed.temp_max=24;
    assert(alarm_apply_remote_limits(&a,&changed,true,26,72));
    assert(a.temp_high && a.humidity_high && alarm_mode(&a)==ALARM_SILENCED);
    alarm_limits_t invalid=defaults; invalid.temp_max=22;
    assert(!alarm_apply_remote_limits(&a,&invalid,true,26,72));
    assert(a.limits.temp_max==24);
    assert(decode("{\"led\":true}",&cmd)==ESP_OK && cmd.type==CLOUD_COMMAND_LED_SET);
    const char *bad[]={"{}", "[]", "{\"temp_min\":20,\"temp_max\":30,\"humidity_min\":40}",
      "{\"temp_min\":20,\"temp_max\":30,\"humidity_min\":40,\"humidity_max\":70,\"extra\":1}",
      "{\"temp_min\":20,\"temp_min\":30,\"humidity_min\":40,\"humidity_max\":70}",
      "{\"temp_min\":20,\"temp_max\":22,\"humidity_min\":40,\"humidity_max\":70}",
      "{\"temp_min\":20,\"temp_max\":30,\"humidity_min\":66,\"humidity_max\":70}",
      "{\"temp_min\":-1,\"temp_max\":30,\"humidity_min\":40,\"humidity_max\":70}",
      "{\"temp_min\":20,\"temp_max\":51,\"humidity_min\":40,\"humidity_max\":70}",
      "{\"temp_min\":20,\"temp_max\":30,\"humidity_min\":40,\"humidity_max\":101}",
      "{\"temp_min\":20,\"temp_max\":30.5,\"humidity_min\":40,\"humidity_max\":70}",
      "{\"temp_min\":20,\"temp_max\":true,\"humidity_min\":40,\"humidity_max\":70}",
      "{\"temp_min\":20,\"temp_max\":\"30\",\"humidity_min\":40,\"humidity_max\":70}",
      "{\"temp_min\":20,\"temp_max\":1e999,\"humidity_min\":40,\"humidity_max\":70}",
      "{\"led\":true} trailing", "{\"led\\u0000x\":true}"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++) assert(decode(bad[i],&cmd)!=ESP_OK);
    assert(cloud_command_decode(topic,"wrong",5,"{}",2,&cmd)==ESP_ERR_NOT_FOUND);
    assert(cloud_command_decode(topic,topic,strlen(topic),"{}\0x",4,&cmd)!=ESP_OK);
    puts("PASS: remote limits, hysteresis, silence, invalid sample, decoder, legacy, malformed inputs");
}
