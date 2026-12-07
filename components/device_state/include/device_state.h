#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "alarm_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char device_id[33];

    /* Ultima amostra VALIDA disponivel. */
    float temperature_c;
    float humidity_pct;
    bool sample_valid;
    uint64_t sample_uptime_ms;

    /* Estado climatico e ultima tentativa, publicados atomicamente. */
    alarm_state_t climate;
    bool climate_ready;
    uint32_t climate_seq;
    uint64_t attempt_uptime_ms;
    uint64_t climate_update_uptime_ms;

    /* Campos legados, mantidos para compatibilidade de codigo. */
    bool door_open;
    bool led_on;
    uint32_t open_event_count;
    uint32_t raw_isr_count;

    /* Instante, em uptime do ESP32, da ultima atualizacao do snapshot por qualquer subsistema. */
    uint64_t last_update_uptime_ms;
} device_snapshot_t;

void device_state_init(const char *device_id);

/*
 * Registra uma tentativa de aquisicao. Se valid=false, a ultima amostra valida
 * permanece disponivel; apenas last_update_uptime_ms e atualizado.
 * API legada; a aplicacao de estufa usa device_state_update_climate.
 */
void device_state_update_telemetry(
    float temperature_c,
    float humidity_pct,
    bool valid,
    uint64_t update_uptime_ms);

/* Somente sensor_task escreve; new_sample=false para SELECT. */
void device_state_update_climate(const alarm_state_t *alarm, bool new_sample,
    float temperature_c, float humidity_pct, uint64_t sample_ms, uint64_t update_ms);

void device_state_update_local(
    bool door_open,
    bool led_on,
    uint32_t open_event_count,
    uint32_t raw_isr_count,
    uint64_t update_uptime_ms);

void device_state_update_led(bool led_on, uint64_t update_uptime_ms);

void device_state_copy(device_snapshot_t *out);

#ifdef __cplusplus
}
#endif
