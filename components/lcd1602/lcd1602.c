#include "lcd1602.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static lcd1602_pins_t s_pins;
static bool s_ready;
static char s_last[2][17];
static bool s_cached[2];
#define TRY(x) do { esp_err_t err_=(x); if(err_!=ESP_OK) return err_; } while(0)

static esp_err_t nibble(uint8_t n)
{
    TRY(gpio_set_level(s_pins.en,0));
    TRY(gpio_set_level(s_pins.d4,(n>>0)&1));
    TRY(gpio_set_level(s_pins.d5,(n>>1)&1));
    TRY(gpio_set_level(s_pins.d6,(n>>2)&1));
    TRY(gpio_set_level(s_pins.d7,(n>>3)&1));
    esp_rom_delay_us(2);
    TRY(gpio_set_level(s_pins.en,1));
    esp_rom_delay_us(2);
    TRY(gpio_set_level(s_pins.en,0));
    esp_rom_delay_us(2);
    return ESP_OK;
}
static esp_err_t send_byte(uint8_t b,bool data)
{
    TRY(gpio_set_level(s_pins.rs,data));
    TRY(nibble(b>>4));
    TRY(nibble(b&15));
    esp_rom_delay_us(100);
    if (!data && (b == 0x01 || b == 0x02)) esp_rom_delay_us(3000);
    return ESP_OK;
}
esp_err_t lcd1602_init(const lcd1602_pins_t *p)
{
    s_ready=false; memset(s_cached,0,sizeof(s_cached));
    if (!p) return ESP_ERR_INVALID_ARG;
    const gpio_num_t pins[]={p->rs,p->en,p->d4,p->d5,p->d6,p->d7};
    uint64_t mask=0;
    for(unsigned i=0;i<6;i++){
        if(!GPIO_IS_VALID_OUTPUT_GPIO(pins[i]) || (mask&(1ULL<<pins[i]))) return ESP_ERR_INVALID_ARG;
        mask|=1ULL<<pins[i];
    }
    s_pins=*p;
    gpio_config_t cfg={.pin_bit_mask=mask,.mode=GPIO_MODE_OUTPUT,.pull_up_en=GPIO_PULLUP_DISABLE,.pull_down_en=GPIO_PULLDOWN_DISABLE,.intr_type=GPIO_INTR_DISABLE};
    TRY(gpio_config(&cfg));
    for(unsigned i=0;i<6;i++) TRY(gpio_set_level(pins[i],0));
    vTaskDelay(pdMS_TO_TICKS(100)+1);
    TRY(nibble(3)); esp_rom_delay_us(5000);
    TRY(nibble(3)); esp_rom_delay_us(5000);
    TRY(nibble(3)); esp_rom_delay_us(200);
    TRY(nibble(2)); esp_rom_delay_us(200);
    TRY(send_byte(0x28,false)); /* 4 bit, 2 rows, 5x8 */
    TRY(send_byte(0x08,false)); /* display off */
    TRY(send_byte(0x01,false)); /* clear */
    TRY(send_byte(0x06,false)); /* increment */
    TRY(send_byte(0x0C,false)); /* display on, cursor off */
    s_ready=true;
    return ESP_OK;
}
static esp_err_t show_line(unsigned row,const char *line)
{
    char padded[17]; memset(padded,' ',16); padded[16]='\0';
    for(unsigned i=0;i<16&&line[i];i++) padded[i]=line[i];
    if(s_cached[row] && memcmp(s_last[row],padded,16)==0) return ESP_OK;
    s_cached[row]=false;
    TRY(send_byte(row?0xC0:0x80,false));
    for(unsigned i=0;i<16;i++) TRY(send_byte((uint8_t)padded[i],true));
    memcpy(s_last[row],padded,17); s_cached[row]=true;
    return ESP_OK;
}
esp_err_t lcd1602_show(const char *line1,const char *line2)
{
    if(!s_ready) return ESP_ERR_INVALID_STATE;
    if(!line1||!line2) return ESP_ERR_INVALID_ARG;
    TRY(show_line(0,line1));
    return show_line(1,line2);
}
