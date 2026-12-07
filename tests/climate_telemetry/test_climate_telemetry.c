#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "telemetry.h"
#include "api_logic.h"
static void emit(unsigned seq, bool valid, alarm_mode_t mode, uint64_t attempt, uint64_t last, uint64_t update){
    device_snapshot_t s; device_state_copy(&s);
    telemetry_data_t d;
    char json[TELEMETRY_JSON_CAPACITY], api[TELEMETRY_JSON_CAPACITY];
    assert(telemetry_from_snapshot(&s,&d));
    assert(d.seq==seq && d.valid==valid && alarm_mode(&d.alarm)==mode);
    assert(d.sample_uptime_ms==attempt && d.last_valid_uptime_ms==last && d.state_uptime_ms==update);
    assert(telemetry_encode_json(&d,json,sizeof(json))==ESP_OK);
    assert(api_build_telemetry_response(&s,api,sizeof(api))==API_STATUS_OK && !strcmp(json,api));
    assert(telemetry_encode_json(&d,api,10)==ESP_ERR_NO_MEM);
    puts(json);
}
int main(void){
    alarm_state_t a; alarm_limits_t l={20,30,40,80,1,2};
    assert(alarm_init(&a,&l));
    device_state_init("psi3542-estufa");
    device_snapshot_t s; device_state_copy(&s); telemetry_data_t d;
    assert(!telemetry_from_snapshot(&s,&d));
    char json[768]; assert(api_build_telemetry_response(&s,json,sizeof(json))==API_STATUS_UNAVAILABLE);
    alarm_sample(&a,false,0,0); device_state_update_climate(&a,true,0,0,100,110); emit(1,false,ALARM_NORMAL,100,0,110);
    alarm_sample(&a,true,25,75); device_state_update_climate(&a,true,25,75,3100,3110); emit(2,true,ALARM_NORMAL,3100,3100,3110);
    alarm_sample(&a,true,25,84); device_state_update_climate(&a,true,25,84,6100,6110); emit(3,true,ALARM_ACTIVE,6100,6100,6110);
    alarm_silence(&a); device_state_update_climate(&a,false,0,0,0,6500); emit(4,true,ALARM_SILENCED,6100,6100,6500);
    alarm_sample(&a,false,0,0); device_state_update_climate(&a,true,0,0,9100,9110); emit(5,false,ALARM_SILENCED,9100,6100,9110);
    device_state_copy(&s); assert(s.sample_valid && s.temperature_c==25 && s.humidity_pct==84);
    alarm_sample(&a,true,25,78); device_state_update_climate(&a,true,25,78,12100,12110); emit(6,true,ALARM_NORMAL,12100,12100,12110);
    alarm_sample(&a,true,31,84); device_state_update_climate(&a,true,31,84,15100,15110); emit(7,true,ALARM_ACTIVE,15100,15100,15110);
    device_state_copy(&s); assert(api_build_status_response(&s,CONNECTIVITY_LOCAL_ONLY,json,sizeof(json))==API_STATUS_OK); assert(strstr(json,"\"alarm_state\":\"ACTIVE\""));
    return 0;
}
