#include "cloud_command.h"
#include <string.h>
#include <math.h>
#include "cJSON.h"
#include "esp_log.h"
#include "sdkconfig.h"
#ifndef CONFIG_A10_COMMAND_MAX_PAYLOAD
#define CONFIG_A10_COMMAND_MAX_PAYLOAD 128
#endif
static const char *TAG = "CLOUD_COMMAND";

static bool read_integer(const cJSON *root, const char *key, float *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (!cJSON_IsNumber(item)) return false;
    double value = cJSON_GetNumberValue(item);
    if (!isfinite(value) || value < 0 || value > 100 || value != trunc(value)) return false;
    *out = (float)value;
    return true;
}

esp_err_t cloud_command_decode(const char *expected_topic,
                               const char *topic, size_t topic_len,
                               const char *payload, size_t payload_len,
                               cloud_command_t *out)
{
    if (expected_topic == NULL || topic == NULL || payload == NULL || out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    size_t expected_len = strlen(expected_topic);
    if (topic_len != expected_len || memcmp(topic, expected_topic, expected_len) != 0) {
        return ESP_ERR_NOT_FOUND;
    }
    if (payload_len == 0 || payload_len > CONFIG_A10_COMMAND_MAX_PAYLOAD || memchr(payload, 0, payload_len) != NULL) {
        ESP_LOGW(TAG, "[COMMAND] rejected: invalid payload length=%u", (unsigned)payload_len);
        return ESP_ERR_INVALID_SIZE;
    }
    char json_buf[CONFIG_A10_COMMAND_MAX_PAYLOAD + 1];
    memcpy(json_buf, payload, payload_len);
    json_buf[payload_len] = '\0';
    /* cJSON stores keys as NUL-terminated strings; reject escaped NUL too. */
    if (strstr(json_buf, "\\u0000") != NULL) return ESP_ERR_INVALID_ARG;
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithOpts(json_buf, &end, true);
    if (root == NULL || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        ESP_LOGW(TAG, "[COMMAND] rejected: malformed JSON");
        return ESP_ERR_INVALID_ARG;
    }
    cloud_command_t decoded = {0};
    cJSON *led = cJSON_GetObjectItemCaseSensitive(root, "led");
    if (cJSON_IsBool(led) && cJSON_GetArraySize(root) == 1) {
        decoded.type = CLOUD_COMMAND_LED_SET;
        decoded.data.led_set.on = cJSON_IsTrue(led);
    } else {
        alarm_limits_t limits = {.temp_hysteresis = 1, .humidity_hysteresis = 2};
        if (cJSON_GetArraySize(root) != 4 ||
            !read_integer(root, "temp_min", &limits.temp_min) ||
            !read_integer(root, "temp_max", &limits.temp_max) ||
            !read_integer(root, "humidity_min", &limits.humidity_min) ||
            !read_integer(root, "humidity_max", &limits.humidity_max) ||
            !alarm_remote_limits_valid(&limits)) {
            cJSON_Delete(root);
            ESP_LOGW(TAG, "[COMMAND] rejected: invalid climate limits");
            return ESP_ERR_INVALID_ARG;
        }
        decoded.type = CLOUD_COMMAND_LIMITS_SET;
        decoded.data.limits = limits;
    }
    cJSON_Delete(root);
    *out = decoded;
    return ESP_OK;
}
