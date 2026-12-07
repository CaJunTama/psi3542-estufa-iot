#include "keypad_probe.h"
#include "keypad_logic.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void keypad_probe_task(void *arg)
{
    TaskHandle_t owner=(TaskHandle_t)arg;
    static const char *TAG="KEYPAD";
    adc_oneshot_unit_handle_t adc=NULL;
    const adc_oneshot_unit_init_cfg_t unit_cfg={.unit_id=ADC_UNIT_1};
    const adc_oneshot_chan_cfg_t channel_cfg={.atten=ADC_ATTEN_DB_12,.bitwidth=ADC_BITWIDTH_12};
    esp_err_t ret=adc_oneshot_new_unit(&unit_cfg,&adc);
    if(ret==ESP_OK) ret=adc_oneshot_config_channel(adc,ADC_CHANNEL_6,&channel_cfg);
    if(ret!=ESP_OK){
        ESP_LOGE(TAG,"init=%s; silence disabled",esp_err_to_name(ret));
        if(adc!=NULL) (void)adc_oneshot_del_unit(adc);
        vTaskDelete(NULL); return;
    }
    ESP_LOGI(TAG,"GPIO34 ADC1_CH6 12-bit; SELECT=[2500,3200] release>=3800 debounce=4 samples");
    keypad_logic_t logic={0};
    TickType_t interval=pdMS_TO_TICKS(20);
    if(interval==0) interval=1;
    for(;;){
        int raw=0;
        ret=adc_oneshot_read(adc,ADC_CHANNEL_6,&raw);
        if(keypad_step(&logic,ret==ESP_OK,raw)){
            ESP_LOGI(TAG,"SELECT press raw=%d",raw);
            xTaskNotifyGive(owner);
        }
        /* Delay between actual samples; no catch-up burst after scheduling delays. */
        vTaskDelay(interval);
    }
}
