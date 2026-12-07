#include "api_logic.h"
#include "telemetry.h"

#include <stdio.h>

static bool buffer_is_usable(char *buffer, size_t size)
{
    return buffer != NULL && size > 0;
}

static api_status_t write_checked(char *buffer, size_t size, int n)
{
    if (!buffer_is_usable(buffer, size) || n < 0 || (size_t)n >= size) {
        return API_STATUS_BUFFER_TOO_SMALL;
    }
    return API_STATUS_OK;
}

api_status_t api_build_health_response(char *buffer, size_t size)
{
    if (!buffer_is_usable(buffer, size)) {
        return API_STATUS_BUFFER_TOO_SMALL;
    }

    return write_checked(
        buffer,
        size,
        snprintf(buffer, size, "{\"status\":\"ok\"}"));
}

api_status_t api_build_status_response(
    const device_snapshot_t *s,
    connectivity_state_t c,
    char *buffer,
    size_t size)
{
    if (s == NULL) {
        return API_STATUS_UNAVAILABLE;
    }
    if (!buffer_is_usable(buffer, size)) {
        return API_STATUS_BUFFER_TOO_SMALL;
    }

    return write_checked(buffer,size,snprintf(buffer,size,
        "{\"device_id\":\"%s\",\"connectivity\":\"%s\",\"sensor_ok\":%s,"
        "\"telemetry_available\":%s,\"last_valid_available\":%s,\"alarm_state\":\"%s\",\"buzzer_requested\":%s}",
        s->device_id,connectivity_state_name(c),s->climate.sensor_ok?"true":"false",
        s->climate_ready?"true":"false",s->sample_valid?"true":"false",
        alarm_mode_name(alarm_mode(&s->climate)),alarm_buzzer_requested(&s->climate)?"true":"false"));
}

api_status_t api_build_telemetry_response(const device_snapshot_t *s, char *buffer,size_t size)
{
    if (!buffer_is_usable(buffer,size)) return API_STATUS_BUFFER_TOO_SMALL;
    telemetry_data_t d;
    if (!telemetry_from_snapshot(s,&d)) {
        int n=snprintf(buffer,size,"{\"error\":\"telemetry_not_available\"}");
        return write_checked(buffer,size,n)==API_STATUS_OK ? API_STATUS_UNAVAILABLE : API_STATUS_BUFFER_TOO_SMALL;
    }
    return telemetry_encode_json(&d,buffer,size)==ESP_OK ? API_STATUS_OK : API_STATUS_BUFFER_TOO_SMALL;
}

const char *api_status_name(api_status_t status)
{
    switch (status) {
    case API_STATUS_OK:
        return "OK";
    case API_STATUS_UNAVAILABLE:
        return "UNAVAILABLE";
    case API_STATUS_BUFFER_TOO_SMALL:
        return "BUFFER_TOO_SMALL";
    default:
        return "UNKNOWN";
    }
}
