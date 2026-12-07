#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "aws_iot_credentials.h"
#include "cloud_command.h"
#include "connectivity.h"
#include "device_state.h"
#include "dht11.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "alarm_logic.h"
#include "lcd1602.h"
#include "lcd_panel.h"
#include "keypad_probe.h"
#include "health.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "freertos/portmacro.h"
#include "http_service.h"
#include "mqtt_service.h"
#include "telemetry.h"
#include "time_sync.h"

static const char *TAG = "A10_APP";
typedef enum { PUBLISH_ITEM_TELEMETRY=0, PUBLISH_ITEM_EVENT } publish_item_type_t;
typedef struct { publish_item_type_t type; telemetry_data_t telemetry; char event_name[32]; } publish_item_t;
static QueueHandle_t s_publish_queue=NULL;
static QueueHandle_t s_command_queue=NULL;
static bool s_mqtt_enabled=false;
static alarm_state_t s_alarm;
static TaskHandle_t s_sensor_task_handle = NULL;
static bool s_lcd_ready;
/* Shield D8=RS, D9=EN, D4..D7=DB4..DB7; verify physical board. */
static const lcd1602_pins_t s_lcd_pins={.rs=23,.en=22,.d4=21,.d5=19,.d6=25,.d7=26};
static portMUX_TYPE s_health_lock=portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_sensor_error_count;
static uint32_t s_publish_drop_count;
static uint32_t s_command_drop_count;
static bool s_last_sensor_ok;
static bool s_sensor_fault_active;
static uint64_t s_last_sensor_ok_ms;
static esp_reset_reason_t s_boot_reset_reason;

static bool gpio_is_reserved_for_flash(int gpio){return gpio>=6&&gpio<=11;}
static uint64_t now_ms(void){return (uint64_t)(esp_timer_get_time()/1000ULL);}

static const char *reset_reason_name(esp_reset_reason_t reason)
{
    switch(reason){
    case ESP_RST_POWERON:return "POWERON";
    case ESP_RST_EXT:return "EXT";
    case ESP_RST_SW:return "SW";
    case ESP_RST_PANIC:return "PANIC";
    case ESP_RST_INT_WDT:return "INT_WDT";
    case ESP_RST_TASK_WDT:return "TASK_WDT";
    case ESP_RST_WDT:return "WDT";
    case ESP_RST_DEEPSLEEP:return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:return "BROWNOUT";
    default:return "OTHER";
    }
}

static void health_record_sensor_result(bool ok,uint64_t t_ms)
{
    portENTER_CRITICAL(&s_health_lock);
    s_last_sensor_ok=ok;
    if(ok)s_last_sensor_ok_ms=t_ms;else s_sensor_error_count++;
    portEXIT_CRITICAL(&s_health_lock);
}

static void health_record_publish_drop(void)
{
    portENTER_CRITICAL(&s_health_lock);s_publish_drop_count++;portEXIT_CRITICAL(&s_health_lock);
}

static void health_record_command_drop(void)
{
    portENTER_CRITICAL(&s_health_lock);s_command_drop_count++;portEXIT_CRITICAL(&s_health_lock);
}

static void build_health_snapshot(health_data_t *out)
{
    if(out==NULL)return;
    uint32_t sensor_errors,publish_drops,command_drops;bool sensor_ok;uint64_t last_sensor_ok;
    portENTER_CRITICAL(&s_health_lock);
    sensor_errors=s_sensor_error_count;publish_drops=s_publish_drop_count;command_drops=s_command_drop_count;
    sensor_ok=s_last_sensor_ok;last_sensor_ok=s_last_sensor_ok_ms;
    portEXIT_CRITICAL(&s_health_lock);
    *out=(health_data_t){
        .device_id=CONFIG_A10_THING_NAME,
        .firmware_version="estufa-p7.1",
        .uptime_ms=now_ms(),
        .connectivity=connectivity_state_name(connectivity_get_state()),
        .time_synced=time_sync_is_ready(),
        .mqtt_connected=mqtt_service_get_state()==MQTT_SERVICE_ONLINE,
        .command_subscribed=mqtt_service_is_command_subscribed(),
        .sensor_ok=sensor_ok,
        .last_sensor_ok_ms=last_sensor_ok,
        .sensor_error_count=sensor_errors,
        .publish_drop_count=publish_drops,
        .command_drop_count=command_drops,
        .free_heap_bytes=(uint32_t)esp_get_free_heap_size(),
        .reset_reason=reset_reason_name(s_boot_reset_reason),
    };
}

static void validate_gpio_configuration(void)
{
    const int gpios[]={CONFIG_A10_DHT11_GPIO,CONFIG_BUZZER_GPIO,
        s_lcd_pins.rs,s_lcd_pins.en,s_lcd_pins.d4,s_lcd_pins.d5,s_lcd_pins.d6,s_lcd_pins.d7};
    for(unsigned i=0;i<sizeof(gpios)/sizeof(gpios[0]);i++){
        if(gpios[i]<0||gpios[i]>33||gpio_is_reserved_for_flash(gpios[i])){
            ESP_LOGE(TAG,"GPIO invalido: %d",gpios[i]); ESP_ERROR_CHECK(ESP_ERR_INVALID_ARG);
        }
        for(unsigned j=0;j<i;j++) if(gpios[i]==gpios[j]){
            ESP_LOGE(TAG,"GPIO duplicado: %d",gpios[i]); ESP_ERROR_CHECK(ESP_ERR_INVALID_ARG);
        }
    }
}

static void enqueue_publish_item(const publish_item_t *item)
{
    if(s_publish_queue==NULL||item==NULL)return;
    if(xQueueSend(s_publish_queue,item,0)!=pdTRUE){health_record_publish_drop();ESP_LOGW(TAG,"publish_queue full: drop_new policy applied");}
}

static esp_err_t enqueue_cloud_command(const cloud_command_t *command, void *ctx)
{
    (void)ctx;if(command==NULL||s_command_queue==NULL)return ESP_ERR_INVALID_STATE;
    if(xQueueSend(s_command_queue,command,0)!=pdTRUE){health_record_command_drop();ESP_LOGW(TAG,"command_queue full: drop_new policy applied");return ESP_ERR_NO_MEM;}
    return ESP_OK;
}

/* P2: sensor_task is the sole runtime owner of the buzzer output. */
static void configure_local_gpio(void)
{
    gpio_config_t buzzer={.pin_bit_mask=1ULL<<CONFIG_BUZZER_GPIO,.mode=GPIO_MODE_OUTPUT,.pull_up_en=GPIO_PULLUP_DISABLE,.pull_down_en=GPIO_PULLDOWN_ENABLE,.intr_type=GPIO_INTR_DISABLE};
    ESP_ERROR_CHECK(gpio_config(&buzzer));
    ESP_ERROR_CHECK(gpio_set_level((gpio_num_t)CONFIG_BUZZER_GPIO,0));
}

/* Only sensor_task calls these after initialization. */
static void apply_alarm_outputs(float temperature_c,float humidity_pct)
{
    const bool buzzer_on = alarm_buzzer_requested(&s_alarm);
    const esp_err_t buzzer_ret = gpio_set_level((gpio_num_t)CONFIG_BUZZER_GPIO, buzzer_on ? 1 : 0);
    if (buzzer_ret != ESP_OK) {
        ESP_LOGE(TAG,"[BUZZER] gpio_set_level failed: %s", esp_err_to_name(buzzer_ret));
    }
    ESP_LOGI(TAG,"[ALARM] state=%s sensor_ok=%d T_low=%d T_high=%d RH_low=%d RH_high=%d buzzer_requested=%d gpio_write=%s",
        alarm_mode_name(alarm_mode(&s_alarm)),s_alarm.sensor_ok,s_alarm.temp_low,s_alarm.temp_high,
        s_alarm.humidity_low,s_alarm.humidity_high,buzzer_on,esp_err_to_name(buzzer_ret));
    if(s_lcd_ready){
        char line1[17],line2[17];
        lcd_panel_format(&s_alarm,temperature_c,humidity_pct,line1,line2);
        esp_err_t lcd_ret=lcd1602_show(line1,line2);
        ESP_LOGI(TAG,"[LCD] \"%s\" | \"%s\" write=%s",line1,line2,esp_err_to_name(lcd_ret));
    }
}

/* Serialize one consistent snapshot outside the mutex. */
static void record_climate(bool new_sample,float temperature_c,float humidity_pct,uint64_t sample_ms)
{
    device_state_update_climate(&s_alarm,new_sample,temperature_c,humidity_pct,sample_ms,now_ms());
    device_snapshot_t snap;
    device_state_copy(&snap);
    publish_item_t item={.type=PUBLISH_ITEM_TELEMETRY};
    if (!telemetry_from_snapshot(&snap,&item.telemetry)) return;
    /* Queue items must not retain pointers into the local snapshot. */
    item.telemetry.device_id=CONFIG_A10_THING_NAME;
    char json[TELEMETRY_JSON_CAPACITY];
    esp_err_t ret=telemetry_encode_json(&item.telemetry,json,sizeof(json));
    if(ret==ESP_OK) ESP_LOGI(TAG,"[TELEMETRY] %s",json);
    else { ESP_LOGE(TAG,"[TELEMETRY] encode=%s",esp_err_to_name(ret)); return; }
    /* P5.0: legacy ingest expects numeric measurements; nulls are local until P6. */
    if(item.telemetry.valid) enqueue_publish_item(&item);
}

static void handle_silence(float temperature_c,float humidity_pct)
{
    if(alarm_mode(&s_alarm)==ALARM_ACTIVE){
        alarm_silence(&s_alarm);
        ESP_LOGI(TAG,"[KEYPAD] SELECT accepted: ACTIVE -> SILENCED");
        apply_alarm_outputs(temperature_c,humidity_pct);
        record_climate(false,temperature_c,humidity_pct,0);
    }else{
        ESP_LOGI(TAG,"[KEYPAD] SELECT ignored: state=%s",alarm_mode_name(alarm_mode(&s_alarm)));
    }
}

/* sensor_task consumes the existing command queue, at most one per acquisition.
   The callback only enqueues. No other task mutates s_alarm. */
static void sample_with_command(bool valid, float t, float h)
{
    cloud_command_t command;
    if (s_command_queue != NULL && xQueueReceive(s_command_queue, &command, 0) == pdTRUE) {
        if (command.type == CLOUD_COMMAND_LIMITS_SET) {
            const alarm_limits_t *l = &command.data.limits;
            if (alarm_apply_remote_limits(&s_alarm, l, valid, t, h)) {
                ESP_LOGI(TAG, "[CLOUD][LIMITS] applied T=[%.0f,%.0f] RH=[%.0f,%.0f]",
                         (double)l->temp_min, (double)l->temp_max,
                         (double)l->humidity_min, (double)l->humidity_max);
                return;
            }
            ESP_LOGW(TAG, "[CLOUD][LIMITS] rejected: invalid limits or unavailable sample");
        } else {
            ESP_LOGW(TAG, "[CLOUD][COMMAND] legacy LED command ignored");
        }
    }
    alarm_sample(&s_alarm, valid, t, h);
}

static void sensor_task(void *arg)
{
    (void)arg;vTaskDelay(pdMS_TO_TICKS(4000));
    (void)ulTaskNotifyTake(pdTRUE,0); /* Ignore presses before the first acquisition. */
    TickType_t last=xTaskGetTickCount();
    const TickType_t period=pdMS_TO_TICKS(CONFIG_A10_SENSOR_PERIOD_MS);
    configASSERT(period>0);
#if CONFIG_A10_FORCE_SENSOR_UNAVAILABLE_READS > 0
    uint32_t forced_unavailable_count=0;
#endif
    while(1){
        bool valid=false;float temperature_c=0.0f,humidity_pct=0.0f;uint64_t sample_time=now_ms();
#if CONFIG_A10_FORCE_SENSOR_UNAVAILABLE_READS > 0
        if(forced_unavailable_count<(uint32_t)CONFIG_A10_FORCE_SENSOR_UNAVAILABLE_READS){forced_unavailable_count++;ESP_LOGW(TAG,"[EXT][DHT11] indisponibilidade forcada attempt=%lu/%d",(unsigned long)forced_unavailable_count,CONFIG_A10_FORCE_SENSOR_UNAVAILABLE_READS);}else
#endif
        {
            dht11_reading_t r={0};esp_err_t ret=dht11_read((gpio_num_t)CONFIG_A10_DHT11_GPIO,&r);valid=ret==ESP_OK;
            if(valid){temperature_c=(float)r.temperature_c;humidity_pct=(float)r.humidity_pct;ESP_LOGI(TAG,"[LOCAL][DHT11] temperature_c=%d humidity_pct=%d",r.temperature_c,r.humidity_pct);}else ESP_LOGW(TAG,"[LOCAL][DHT11] leitura falhou: %s",esp_err_to_name(ret));
        }
        sample_with_command(valid,temperature_c,humidity_pct);
        valid=s_alarm.sensor_ok;
        apply_alarm_outputs(temperature_c,humidity_pct);
        record_climate(true,temperature_c,humidity_pct,sample_time);
        health_record_sensor_result(valid,sample_time);
        if(!valid&&!s_sensor_fault_active){s_sensor_fault_active=true;publish_item_t ev={.type=PUBLISH_ITEM_EVENT};strlcpy(ev.event_name,"sensor_unavailable",sizeof(ev.event_name));enqueue_publish_item(&ev);}
        else if(valid&&s_sensor_fault_active){s_sensor_fault_active=false;publish_item_t ev={.type=PUBLISH_ITEM_EVENT};strlcpy(ev.event_name,"sensor_recovered",sizeof(ev.event_name));enqueue_publish_item(&ev);}
        /* Preserve the periodic deadline while accepting asynchronous SELECT events. */
        for(;;){
            TickType_t elapsed=xTaskGetTickCount()-last;
            if(elapsed>=period) break;
            if(ulTaskNotifyTake(pdTRUE,period-elapsed)>0){
                handle_silence(temperature_c,humidity_pct);
            }
        }
        if(ulTaskNotifyTake(pdTRUE,0)>0) handle_silence(temperature_c,humidity_pct);
        last+=period;
        /* Skip missed periods rather than taking rapid successive DHT samples. */
        if((TickType_t)(xTaskGetTickCount()-last)>=period) last=xTaskGetTickCount();
    }
}

static void http_manager_task(void *arg)
{
    (void)arg;bool announced=false;while(1){connectivity_state_t state=connectivity_get_state();if(state==CONNECTIVITY_ONLINE&&!http_service_is_started()){esp_err_t ret=http_service_start();ESP_LOGI(TAG,"[HTTP] http_service_start=%s",esp_err_to_name(ret));announced=false;}else if(state!=CONNECTIVITY_ONLINE&&http_service_is_started()){ESP_LOGW(TAG,"[HTTP] conectividade saiu de ONLINE; parando servico HTTP");http_service_stop();}else if(!announced&&strlen(CONFIG_A10_WIFI_SSID)==0){ESP_LOGW(TAG,"[HTTP] SSID vazio: API HTTP nao sera iniciada; baseline local ativo");announced=true;}vTaskDelay(pdMS_TO_TICKS(500));}
}

static void mqtt_task(void *arg)
{
    (void)arg;publish_item_t item;TickType_t last_health_tick=xTaskGetTickCount();
    while(1){connectivity_state_t cstate=connectivity_get_state();time_sync_state_t tstate=time_sync_get_state();
        if(cstate==CONNECTIVITY_ONLINE&&(tstate==TIME_SYNC_NOT_SYNCED||tstate==TIME_SYNC_ERROR)){esp_err_t ret=time_sync_start(CONFIG_A10_SNTP_SERVER);if(ret!=ESP_OK)ESP_LOGW(TAG,"[TIME] time_sync_start=%s",esp_err_to_name(ret));}
        if(cstate==CONNECTIVITY_ONLINE&&time_sync_is_ready()&&!mqtt_service_is_started()&&s_mqtt_enabled){esp_err_t ret=mqtt_service_start_aws(CONFIG_A10_AWS_IOT_ENDPOINT);ESP_LOGI(TAG,"[AWS_IOT] mqtt_service_start=%s",esp_err_to_name(ret));}
        if(mqtt_service_get_state()!=MQTT_SERVICE_ONLINE){last_health_tick=xTaskGetTickCount();vTaskDelay(pdMS_TO_TICKS(500));continue;}
        if(CONFIG_A10_HEALTH_ENABLED&&((xTaskGetTickCount()-last_health_tick)>=pdMS_TO_TICKS(CONFIG_A10_HEALTH_PERIOD_MS))){
            health_data_t health;build_health_snapshot(&health);esp_err_t hret=mqtt_service_publish_health(&health);
            if(hret!=ESP_OK){
                ESP_LOGW(TAG,"health publish failed: %s",esp_err_to_name(hret));
            }
            last_health_tick=xTaskGetTickCount();
        }
        if(xQueueReceive(s_publish_queue,&item,pdMS_TO_TICKS(500))==pdTRUE){esp_err_t ret=item.type==PUBLISH_ITEM_TELEMETRY?mqtt_service_publish_telemetry(&item.telemetry):mqtt_service_publish_event(item.event_name);if(ret!=ESP_OK)ESP_LOGW(TAG,"publish failed after dequeue; item is not requeued: %s",esp_err_to_name(ret));}
    }
}

static void create_task_or_abort(TaskFunction_t task,const char *name,uint32_t stack,UBaseType_t prio,TaskHandle_t *handle){if(xTaskCreate(task,name,stack,NULL,prio,handle)!=pdPASS){ESP_LOGE(TAG,"falha ao criar %s",name);ESP_ERROR_CHECK(ESP_ERR_NO_MEM);}}
static void create_task_pinned_or_abort(TaskFunction_t task,const char *name,uint32_t stack,UBaseType_t prio,TaskHandle_t *handle,BaseType_t core){if(xTaskCreatePinnedToCore(task,name,stack,NULL,prio,handle,core)!=pdPASS){ESP_LOGE(TAG,"falha ao criar %s no core %ld",name,(long)core);ESP_ERROR_CHECK(ESP_ERR_NO_MEM);}}
static void start_connectivity_if_configured(void){connectivity_init();if(strlen(CONFIG_A10_WIFI_SSID)==0){ESP_LOGW(TAG,"[CONNECTIVITY] SSID vazio: baseline sem Wi-Fi");return;}esp_err_t ret=connectivity_start();ESP_LOGI(TAG,"[CONNECTIVITY] connectivity_start=%s",esp_err_to_name(ret));}

void app_main(void)
{
    ESP_LOGI(TAG,"PSI3542 Estufa P7.1 - remote climate limits");
    s_boot_reset_reason=esp_reset_reason();validate_gpio_configuration();
    const alarm_limits_t limits={.temp_min=20,.temp_max=30,.humidity_min=40,.humidity_max=80,.temp_hysteresis=1,.humidity_hysteresis=2};
    ESP_ERROR_CHECK(alarm_init(&s_alarm,&limits)?ESP_OK:ESP_ERR_INVALID_ARG);
    device_state_init(CONFIG_A10_THING_NAME);configure_local_gpio();
    esp_err_t lcd_ret=lcd1602_init(&s_lcd_pins);
    s_lcd_ready=(lcd_ret==ESP_OK);
    if(s_lcd_ready) lcd_ret=lcd1602_show("PSI3542 ESTUFA","AGUARD. SENSOR");
    ESP_LOGI(TAG,"[LCD] RS=23 EN=22 DB4=21 DB5=19 DB6=25 DB7=26 init=%s",esp_err_to_name(lcd_ret));
    ESP_LOGI(TAG,"[ALARM] T=[20,30] C RH=[40,80] pct hysteresis=1 C/2 pp; buzzer GPIO=%d active-high",CONFIG_BUZZER_GPIO);
    esp_err_t mqtt_init=mqtt_service_init(&(mqtt_service_config_t){.thing_name=CONFIG_A10_THING_NAME,.telemetry_qos=CONFIG_A10_TELEMETRY_QOS,.event_qos=CONFIG_A10_EVENT_QOS,.health_qos=CONFIG_A10_HEALTH_QOS,.command_qos=CONFIG_A10_COMMAND_QOS,.command_cb=enqueue_cloud_command,.command_ctx=NULL});
    bool endpoint_configured=strlen(CONFIG_A10_AWS_IOT_ENDPOINT)>0;
    bool endpoint_valid=mqtt_service_endpoint_is_valid(CONFIG_A10_AWS_IOT_ENDPOINT);
    bool credentials_ready=aws_iot_credentials_are_provisioned();
    if(mqtt_init==ESP_OK&&endpoint_valid&&credentials_ready){
        s_mqtt_enabled=true;s_publish_queue=xQueueCreate(CONFIG_A10_PUBLISH_QUEUE_LEN,sizeof(publish_item_t));s_command_queue=xQueueCreate(CONFIG_A10_COMMAND_QUEUE_LEN,sizeof(cloud_command_t));
        if(s_publish_queue==NULL||s_command_queue==NULL){ESP_LOGE(TAG,"falha ao criar filas MQTT/comando");ESP_ERROR_CHECK(ESP_ERR_NO_MEM);}
        ESP_LOGI(TAG,"[AWS_IOT] thing=%s endpoint=%s credentials=provisioned",CONFIG_A10_THING_NAME,CONFIG_A10_AWS_IOT_ENDPOINT);
    }else if(mqtt_init!=ESP_OK)ESP_LOGW(TAG,"mqtt_service_init falhou; MQTT/AWS desabilitado: %s",esp_err_to_name(mqtt_init));
    else if(!endpoint_configured)ESP_LOGW(TAG,"[AWS_IOT] endpoint vazio: MQTT/AWS desabilitado para este boot");
    else if(!endpoint_valid)ESP_LOGE(TAG,"[AWS_IOT] endpoint invalido: informe somente o hostname ATS; MQTT/AWS desabilitado");
    else if(!credentials_ready)ESP_LOGW(TAG,"[AWS_IOT] credenciais de dispositivo nao provisionadas: build/local/HTTP permitidos; MQTT/AWS desabilitado");

    create_task_pinned_or_abort(sensor_task,"sensor_task",6144,5,&s_sensor_task_handle,1);ESP_LOGI(TAG,"[TASK] sensor_task core=1 prio=5");
    if(xTaskCreatePinnedToCore(keypad_probe_task,"keypad",3072,s_sensor_task_handle,4,NULL,0)!=pdPASS){
        ESP_LOGE(TAG,"[KEYPAD] task creation failed; local alarm remains active");
    }
    create_task_or_abort(http_manager_task,"http_manager_task",4096,4,NULL);
    if(s_mqtt_enabled){create_task_pinned_or_abort(mqtt_task,"mqtt_task",7168,4,NULL,0);ESP_LOGI(TAG,"[TASK] mqtt_task core=0 prio=4");ESP_LOGI(TAG,"[TASK] command_queue consumed by sensor_task");}
    if(CONFIG_A10_LOCAL_BASELINE_MS>0){ESP_LOGI(TAG,"baseline local antes de Wi-Fi: %d ms",CONFIG_A10_LOCAL_BASELINE_MS);vTaskDelay(pdMS_TO_TICKS(CONFIG_A10_LOCAL_BASELINE_MS));}
    start_connectivity_if_configured();
}
