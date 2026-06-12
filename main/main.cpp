#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_panel_ops.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"
#include "esp_log.h"
#include "lvgl.h"
#include "amoled_driver.h"
#include "touch_driver.h"
#include "i2c_driver.h"
#include "power_driver.h"
#include "demos/lv_demos.h"
#include "tft_driver.h"
#include "product_pins.h"

#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static void ble_host_task(void *param)
{
    nimble_port_run();
}

extern "C" const lv_img_dsc_t Astro1;
extern "C" const lv_img_dsc_t Astro2;
extern "C" const lv_img_dsc_t Astro3;
extern "C" const lv_img_dsc_t Astro4;
extern "C" const lv_img_dsc_t Astro5;
extern "C" const lv_img_dsc_t Astro6;
extern "C" const lv_img_dsc_t Astro7;
extern "C" const lv_img_dsc_t Astro8;
extern "C" const lv_img_dsc_t Astro9;
extern "C" const lv_img_dsc_t Astro10;
extern "C" const lv_img_dsc_t Astro11;

typedef enum {
    ASTRO_STAY,
    ASTRO_START,
    ASTRO_GO,
    ASTRO_STOP
} astro_state_t;


static int target_y = 50;
static int target_x = 120;
static int cur_y = 50;
static int timer_time = 500;
static uint8_t frame = 0;
static lv_obj_t *astro_img = NULL;
static lv_obj_t *label = NULL;
static lv_anim_t y;
static lv_anim_t x;
static lv_timer_t *astro_cycle = NULL;
static astro_state_t astro_state = ASTRO_STAY;

static void anim_move_y(void *obj, int32_t v)
{
    lv_obj_set_y((lv_obj_t *)obj, v);
}

static void anim_move_x(void *obj, int32_t v)
{
    lv_obj_set_x((lv_obj_t *)obj, v);
}

static void astro_set_state(astro_state_t new_state)
{
    astro_state = new_state;

    frame = 0;

    switch(new_state)
    {
        case ASTRO_START:
            lv_timer_set_period(astro_cycle, 100);
            target_y = 50;
            target_x = 120;
            lv_label_set_text(label, "Start!");
            break;

        case ASTRO_GO:
            lv_timer_set_period(astro_cycle, 200);
            target_y = 55;
            target_x = 125;
            lv_label_set_text(label, "Go!");
            break;

        case ASTRO_STOP:
            lv_timer_set_period(astro_cycle, 100);
            target_y = 50;
            target_x = 120;
            lv_label_set_text(label, "Stop!");
            break;

        case ASTRO_STAY:
            lv_timer_set_period(astro_cycle, 500);
            target_y = 50;
            target_x = 120;
            lv_label_set_text(label, "Czesc!");
            break;
    }

    // animacja ruchu w górę i w dół
    lv_anim_del(astro_img, anim_move_y);
    lv_anim_set_values(&y, cur_y, target_y);
    lv_anim_start(&y);

    lv_anim_del(astro_img, anim_move_x);
    lv_anim_set_values(&x, 120, target_x);
    lv_anim_start(&x);
}

static void astro_timer_cb(lv_timer_t * t)
{
    lv_obj_t *img = (lv_obj_t *)t->user_data;

    switch(astro_state)
    {
        case ASTRO_START:
        {
            static const lv_img_dsc_t *imgs[] = {&Astro2, &Astro3, &Astro4};
            lv_img_set_src(img, imgs[frame]);
            frame++;
            if(frame >= 3)
            {
                frame = 0;
                astro_set_state(ASTRO_GO);   // przejście do pętli
            }
            break;
        }
        case ASTRO_GO:
        {
            static const lv_img_dsc_t *imgs[] = {&Astro5, &Astro6, &Astro7, &Astro8};
            lv_img_set_src(img, imgs[frame]);
            frame = (frame + 1) % 4;
            hid_send_mouse(10*(-1+1*frame%2), 0, 0);
            break;
        }
        case ASTRO_STOP:
        {
            static const lv_img_dsc_t *imgs[] = {&Astro9, &Astro10, &Astro11};
            lv_img_set_src(img, imgs[frame]);
            frame++;
            if(frame >= 3)
            {
                frame = 0;
                astro_set_state(ASTRO_STAY); // przejście do pętli
            }
            break;
        }
        case ASTRO_STAY:
        {
            static const lv_img_dsc_t *imgs[] = {&Astro1, &Astro1, &Astro1, &Astro1, &Astro2};
            lv_img_set_src(img, imgs[frame]);
            frame = (frame + 1) % 5;
            break;
        }
    }
}

static const char *TAG = "main";

#define EXAMPLE_LVGL_TICK_PERIOD_MS 2
#define EXAMPLE_LVGL_TASK_MAX_DELAY_MS 500
#define EXAMPLE_LVGL_TASK_MIN_DELAY_MS 1
#define EXAMPLE_LVGL_TASK_STACK_SIZE (4 * 1024)
#define EXAMPLE_LVGL_TASK_PRIORITY 2

static SemaphoreHandle_t lvgl_mux = NULL;

static lv_disp_draw_buf_t disp_buf; // contains internal graphic buffer(s) called draw buffer(s)

extern "C" {
    lv_disp_drv_t disp_drv;      // contains callback functions
}


static void example_lvgl_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_map)
{
#if DISPLAY_FULLRESH
    uint32_t w = ( area->x2 - area->x1 + 1 );
    uint32_t h = ( area->y2 - area->y1 + 1 );
    display_push_colors(area->x1, area->y1, w, h, (uint16_t *)color_map);
    lv_disp_flush_ready( drv );
#else
    int offsetx1 = area->x1;
    int offsetx2 = area->x2;
    int offsety1 = area->y1;
    int offsety2 = area->y2;
    display_push_colors(offsetx1, offsety1, offsetx2 + 1, offsety2 + 1, (uint16_t *)color_map);
#endif
}

#if BOARD_HAS_TOUCH

// Przerwanie od dotyku
static void example_lvgl_touch_cb(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    int16_t touchpad_x[1] = {0};
    int16_t touchpad_y[1] = {0};
    uint8_t touchpad_cnt = 0;

    /* Get coordinates */
    touchpad_cnt = touch_get_data(touchpad_x, touchpad_y, 1);

    if (touchpad_cnt > 0) {
        data->point.x = touchpad_x[0];
        data->point.y = touchpad_y[0];
        data->state = LV_INDEV_STATE_PRESSED;
        /* Update target_y on touch and animate astro_img to new Y */



        switch(astro_state)
        {
            case ASTRO_STAY:
                astro_set_state(ASTRO_START);
                break;

            case ASTRO_GO:
                astro_set_state(ASTRO_STOP);
                break;

            default:
                break;
        }


    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }    
}
#endif

static void example_increase_lvgl_tick(void *arg)
{
    /* Tell LVGL how many milliseconds has elapsed */
    lv_tick_inc(EXAMPLE_LVGL_TICK_PERIOD_MS);
}

bool example_lvgl_lock(int timeout_ms)
{
    // Convert timeout in milliseconds to FreeRTOS ticks
    // If `timeout_ms` is set to -1, the program will block until the condition is met
    const TickType_t timeout_ticks = (timeout_ms == -1) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xSemaphoreTakeRecursive(lvgl_mux, timeout_ticks) == pdTRUE;
}

void example_lvgl_unlock(void)
{
    xSemaphoreGiveRecursive(lvgl_mux);
}

static void example_lvgl_port_task(void *arg)
{
    ESP_LOGI(TAG, "Starting LVGL task");
    uint32_t task_delay_ms = EXAMPLE_LVGL_TASK_MAX_DELAY_MS;
    while (1) {
        // Lock the mutex due to the LVGL APIs are not thread-safe
        if (example_lvgl_lock(-1)) {
            task_delay_ms = lv_timer_handler();
            // Release the mutex
            example_lvgl_unlock();
        }
        if (task_delay_ms > EXAMPLE_LVGL_TASK_MAX_DELAY_MS) {
            task_delay_ms = EXAMPLE_LVGL_TASK_MAX_DELAY_MS;
        } else if (task_delay_ms < EXAMPLE_LVGL_TASK_MIN_DELAY_MS) {
            task_delay_ms = EXAMPLE_LVGL_TASK_MIN_DELAY_MS;
        }
        vTaskDelay(pdMS_TO_TICKS(task_delay_ms));
    }
}
extern "C" {
    void example_lvgl_demo_ui(lv_disp_t *disp);
}



extern "C" void app_main(void)
{

    nvs_flash_init();

    nimble_port_init();

    ble_svc_gap_init();
    ble_svc_gatt_init();

    hid_init();

    nimble_port_freertos_init(ble_host_task);



    ESP_LOGI(TAG, "------ Initialize I2C.");
    i2c_driver_init();

    ESP_LOGI(TAG, "------ Initialize PMU.");
    if (!power_driver_init()) {
        ESP_LOGE(TAG, "ERROR :No find PMU ....");
    }

    ESP_LOGI(TAG, "------ Initialize TOUCH.");
    touch_init();

    ESP_LOGI(TAG, "------ Initialize DISPLAY.");
    display_init();


    ESP_LOGI(TAG, "Initialize LVGL library");
    lv_init();


    // alloc draw buffers used by LVGL
    // it's recommended to choose the size of the draw buffer(s) to be at least 1/10 screen sized
#if CONFIG_SPIRAM

// #if CONFIG_LILYGO_T_RGB
//     // initialize LVGL draw buffers

//     extern void *buf1;
//     extern void *buf2;

//     lv_disp_draw_buf_init(&disp_buf, buf1, buf2, DISPLAY_BUFFER_SIZE);
// #else
    lv_color_t *buf1 = (lv_color_t *)heap_caps_malloc(DISPLAY_BUFFER_SIZE * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);
    assert(buf1);

    lv_color_t *buf2 = (lv_color_t *)heap_caps_malloc(DISPLAY_BUFFER_SIZE * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);
    assert(buf2);

    // initialize LVGL draw buffers
    lv_disp_draw_buf_init(&disp_buf, buf1, buf2, DISPLAY_BUFFER_SIZE);
// #endif
#else
    lv_color_t *buf1 = (lv_color_t *)heap_caps_malloc(AMOLED_HEIGHT * 20 * sizeof(lv_color_t), MALLOC_CAP_DMA);
    assert(buf1);
    lv_color_t *buf2 = (lv_color_t *) heap_caps_malloc(AMOLED_HEIGHT * 20 * sizeof(lv_color_t), MALLOC_CAP_DMA);
    assert(buf2);
    lv_disp_draw_buf_init(&disp_buf, buf1, buf2, AMOLED_HEIGHT * 20);
#endif

    ESP_LOGI(TAG, "Register display driver to LVGL");
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = AMOLED_HEIGHT;
    disp_drv.ver_res = AMOLED_WIDTH;
    disp_drv.flush_cb = example_lvgl_flush_cb;
    disp_drv.draw_buf = &disp_buf;
    disp_drv.full_refresh = DISPLAY_FULLRESH;
    lv_disp_drv_register(&disp_drv);

    ESP_LOGI(TAG, "Install LVGL tick timer");
    // Tick interface for LVGL (using esp_timer to generate 2ms periodic event)
    const esp_timer_create_args_t lvgl_tick_timer_args = {
        .callback = &example_increase_lvgl_tick,
        .arg = NULL,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "lvgl_tick",
        .skip_unhandled_events = false
    };
    esp_timer_handle_t lvgl_tick_timer = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&lvgl_tick_timer_args, &lvgl_tick_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(lvgl_tick_timer, EXAMPLE_LVGL_TICK_PERIOD_MS * 1000));

#if BOARD_HAS_TOUCH
    ESP_LOGI(TAG, "Register touch driver to LVGL");
    static lv_indev_drv_t indev_drv; // Input device driver (Touch)
    lv_indev_drv_init(&indev_drv);
    indev_drv.type = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb = example_lvgl_touch_cb;
    lv_indev_drv_register(&indev_drv);
#endif

    lvgl_mux = xSemaphoreCreateRecursiveMutex();
    assert(lvgl_mux);


    ESP_LOGI(TAG, "Display LVGL");
    // Lock the mutex due to the LVGL APIs are not thread-safe
    if (example_lvgl_lock(-1)) {

/*-------------------moj kod---------------------------*/
        // czarne tło
        lv_obj_set_style_bg_color(lv_scr_act(), lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(lv_scr_act(), LV_OPA_COVER, 0);

        // biały napis
        label = lv_label_create(lv_scr_act());
        lv_label_set_text(label, "Czesc Michal!");
        lv_obj_set_style_text_color(label, lv_color_hex(0xFFFFFF), 0);
        lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 0);   // wyśrodkuj napis na ekranie

        // Astro
        astro_img = lv_img_create(lv_scr_act());
        lv_img_set_src(astro_img, &Astro1);

        // ustawienie rozmiaru
        lv_img_set_zoom(astro_img, 512);

        // Animacja Astro - idle
        astro_cycle = lv_timer_create(astro_timer_cb, timer_time, astro_img);

        // animacja (move up/down)
        lv_anim_init(&y);
        lv_anim_set_var(&y, astro_img);
        lv_anim_set_exec_cb(&y, anim_move_y);
        lv_anim_set_values(&y, cur_y, target_y);
        lv_anim_set_time(&y, 800);          // czas ruchu (ms)
        lv_anim_set_playback_time(&y, 800); // powrót
        lv_anim_set_repeat_count(&y, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&y);

        lv_anim_init(&x);
        lv_anim_set_var(&x, astro_img);
        lv_anim_set_exec_cb(&x, anim_move_x);
        lv_anim_set_values(&x, 120, 120);
        lv_anim_set_time(&x, 2400);          // czas ruchu (ms)
        lv_anim_set_playback_time(&x, 2400); // powrót
        lv_anim_set_repeat_count(&x, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&x);

        

        example_lvgl_unlock();
    }
    // tskIDLE_PRIORITY,
    ESP_LOGI(TAG, "Create LVGL task");
    // xTaskCreate(example_lvgl_port_task, "LVGL", EXAMPLE_LVGL_TASK_STACK_SIZE, NULL, EXAMPLE_LVGL_TASK_PRIORITY, NULL);
    xTaskCreate(example_lvgl_port_task, "LVGL", EXAMPLE_LVGL_TASK_STACK_SIZE, NULL, tskIDLE_PRIORITY, NULL);

}
