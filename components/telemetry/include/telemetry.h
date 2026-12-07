#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "device_state.h"
#define TELEMETRY_JSON_CAPACITY 768
typedef struct {
    const char *device_id;
    uint32_t seq;
    float temperature_c;
    float humidity_pct;
    bool valid;
    uint64_t sample_uptime_ms; /* Ultima tentativa, mesmo se invalida. */
    uint64_t state_uptime_ms;
    bool last_valid_available;
    uint64_t last_valid_uptime_ms;
    alarm_state_t alarm;
} telemetry_data_t;
/* device_id aponta para o snapshot: copiar/substituir antes de enfileirar. */
bool telemetry_from_snapshot(const device_snapshot_t *snapshot, telemetry_data_t *out);
esp_err_t telemetry_encode_json(const telemetry_data_t *data, char *buffer, size_t buffer_len);
