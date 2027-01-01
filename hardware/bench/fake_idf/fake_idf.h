// Stand-in for the few ESP-IDF calls our drivers make. Each call is passed to
// the virtual board (../virtual_board.cpp), which looks up what the wiring
// netlist connects to that GPIO and answers the way the real part would.
// Only what hal/esp/esp_i2c.cpp, esp_sensors.cpp, esp_outputs.cpp and
// esp_storage.cpp use is here.
#pragma once
#include <cstddef>
#include <cstdint>

typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_NVS_NO_FREE_PAGES 0x110d
#define ESP_ERR_NVS_NEW_VERSION_FOUND 0x1110
#define ESP_ERR_NVS_NOT_FOUND 0x1102
const char* esp_err_to_name(esp_err_t e);

typedef int gpio_num_t;

// ---------------------------------------------------------------- I2C master
typedef int i2c_port_num_t;
typedef int i2c_clock_source_t;
#define I2C_CLK_SRC_DEFAULT 0
typedef enum { I2C_ADDR_BIT_LEN_7 = 0 } i2c_addr_bit_len_t;
struct vb_i2c_bus;
struct vb_i2c_dev;
typedef vb_i2c_bus* i2c_master_bus_handle_t;
typedef vb_i2c_dev* i2c_master_dev_handle_t;
typedef struct {
  i2c_port_num_t i2c_port;
  gpio_num_t sda_io_num;
  gpio_num_t scl_io_num;
  i2c_clock_source_t clk_source;
  uint8_t glitch_ignore_cnt;
  struct {
    uint32_t enable_internal_pullup : 1;
  } flags;
} i2c_master_bus_config_t;
typedef struct {
  i2c_addr_bit_len_t dev_addr_length;
  uint16_t device_address;
  uint32_t scl_speed_hz;
} i2c_device_config_t;
esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t* c, i2c_master_bus_handle_t* out);
esp_err_t i2c_master_probe(i2c_master_bus_handle_t b, uint16_t addr, int timeout_ms);
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t b, const i2c_device_config_t* c,
                                    i2c_master_dev_handle_t* out);
esp_err_t i2c_master_transmit(i2c_master_dev_handle_t d, const uint8_t* w, size_t n, int timeout_ms);
esp_err_t i2c_master_receive(i2c_master_dev_handle_t d, uint8_t* r, size_t n, int timeout_ms);
esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t d, const uint8_t* w, size_t wn, uint8_t* r,
                                      size_t rn, int timeout_ms);

// ---------------------------------------------------------------- output pins
typedef enum { GPIO_MODE_OUTPUT = 2 } gpio_mode_t;
typedef struct {
  uint64_t pin_bit_mask;
  gpio_mode_t mode;
  int pull_up_en, pull_down_en, intr_type;
} gpio_config_t;
esp_err_t gpio_config(const gpio_config_t* c);
esp_err_t gpio_set_level(gpio_num_t gpio, uint32_t level);

// ---------------------------------------------------------------- one-shot timers
struct vb_timer;
typedef vb_timer* esp_timer_handle_t;
typedef struct {
  void (*callback)(void* arg);
  void* arg;
  const char* name;
} esp_timer_create_args_t;
esp_err_t esp_timer_create(const esp_timer_create_args_t* a, esp_timer_handle_t* out);
esp_err_t esp_timer_start_once(esp_timer_handle_t t, uint64_t us);
esp_err_t esp_timer_stop(esp_timer_handle_t t);

// ---------------------------------------------------------------- LEDC (PWM)
typedef enum { LEDC_LOW_SPEED_MODE = 0 } ledc_mode_t;
typedef enum { LEDC_TIMER_0 = 0, LEDC_TIMER_1, LEDC_TIMER_2, LEDC_TIMER_3 } ledc_timer_t;
typedef enum { LEDC_CHANNEL_0 = 0, LEDC_CHANNEL_1, LEDC_CHANNEL_2, LEDC_CHANNEL_3 } ledc_channel_t;
typedef enum { LEDC_TIMER_10_BIT = 10 } ledc_timer_bit_t;
typedef enum { LEDC_AUTO_CLK = 0 } ledc_clk_cfg_t;
typedef struct {
  ledc_mode_t speed_mode;
  ledc_timer_bit_t duty_resolution;
  ledc_timer_t timer_num;
  uint32_t freq_hz;
  ledc_clk_cfg_t clk_cfg;
} ledc_timer_config_t;
typedef struct {
  int gpio_num;
  ledc_mode_t speed_mode;
  ledc_channel_t channel;
  ledc_timer_t timer_sel;
  uint32_t duty;
  int hpoint;
  struct {
    unsigned int output_invert : 1;
  } flags;
} ledc_channel_config_t;
esp_err_t ledc_timer_config(const ledc_timer_config_t* t);
esp_err_t ledc_channel_config(const ledc_channel_config_t* c);
esp_err_t ledc_set_freq(ledc_mode_t m, ledc_timer_t t, uint32_t hz);
esp_err_t ledc_set_duty(ledc_mode_t m, ledc_channel_t c, uint32_t duty);
esp_err_t ledc_update_duty(ledc_mode_t m, ledc_channel_t c);

// ---------------------------------------------------------------- SD card
typedef int spi_host_device_t;
typedef struct {
  int slot;
  int max_freq_khz;
} sdmmc_host_t;
typedef struct {
  gpio_num_t clk, cmd, d0, d1, d2, d3;
  int width;
  uint32_t flags;
} sdmmc_slot_config_t;
#define SDMMC_SLOT_FLAG_INTERNAL_PULLUP 1u
#define SDMMC_HOST_DEFAULT() (sdmmc_host_t{1, 20000})
#define SDMMC_SLOT_CONFIG_DEFAULT() (sdmmc_slot_config_t{-1, -1, -1, -1, -1, -1, 0, 0})
#define SDSPI_HOST_DEFAULT() (sdmmc_host_t{2, 20000})
typedef struct {
  gpio_num_t gpio_cs;
  spi_host_device_t host_id;
} sdspi_device_config_t;
#define SDSPI_DEVICE_CONFIG_DEFAULT() (sdspi_device_config_t{-1, 0})
typedef struct {
  struct {
    char name[8];
  } cid;
  struct {
    uint32_t capacity;
    uint32_t sector_size;
  } csd;
} sdmmc_card_t;
typedef struct {
  bool format_if_mount_failed;
  int max_files;
  size_t allocation_unit_size;
} esp_vfs_fat_sdmmc_mount_config_t;
esp_err_t esp_vfs_fat_sdmmc_mount(const char* root, const sdmmc_host_t* h, const sdmmc_slot_config_t* s,
                                  const esp_vfs_fat_sdmmc_mount_config_t* mc, sdmmc_card_t** out);
typedef struct {
  int mosi_io_num, miso_io_num, sclk_io_num, quadwp_io_num, quadhd_io_num, max_transfer_sz;
} spi_bus_config_t;
#define SDSPI_DEFAULT_DMA 3
esp_err_t spi_bus_initialize(spi_host_device_t host, const spi_bus_config_t* c, int dma);
esp_err_t esp_vfs_fat_sdspi_mount(const char* root, const sdmmc_host_t* h, const sdspi_device_config_t* s,
                                  const esp_vfs_fat_sdmmc_mount_config_t* mc, sdmmc_card_t** out);
esp_err_t esp_vfs_fat_sdcard_unmount(const char* root, sdmmc_card_t* c);
esp_err_t sdmmc_get_status(sdmmc_card_t* c);

// ---------------------------------------------------------------- LittleFS, NVS (not used by the bench)
typedef struct {
  const char* base_path;
  const char* partition_label;
  bool format_if_mount_failed;
  bool dont_mount;
} esp_vfs_littlefs_conf_t;
inline esp_err_t esp_vfs_littlefs_register(const esp_vfs_littlefs_conf_t*) { return ESP_OK; }
inline esp_err_t esp_littlefs_info(const char*, size_t* t, size_t* u) { *t = *u = 0; return ESP_OK; }
typedef uint32_t nvs_handle_t;
#define NVS_READWRITE 1
inline esp_err_t nvs_flash_init() { return ESP_OK; }
inline esp_err_t nvs_flash_erase() { return ESP_OK; }
inline esp_err_t nvs_open(const char*, int, nvs_handle_t*) { return ESP_FAIL; }
inline esp_err_t nvs_get_i32(nvs_handle_t, const char*, int32_t*) { return ESP_FAIL; }
inline esp_err_t nvs_set_i32(nvs_handle_t, const char*, int32_t) { return ESP_FAIL; }
inline esp_err_t nvs_erase_key(nvs_handle_t, const char*) { return ESP_FAIL; }
inline esp_err_t nvs_commit(nvs_handle_t) { return ESP_FAIL; }

// ---------------------------------------------------------------- time, log, FreeRTOS
int64_t esp_timer_get_time();  // virtual microseconds
void vb_delay_ms(uint32_t ms);
#define ESP_LOGE(tag, ...) ((void)(tag))
#define ESP_LOGW(tag, ...) ((void)(tag))
#define ESP_LOGI(tag, ...) ((void)(tag))
typedef uint32_t TickType_t;
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
inline void vTaskDelay(TickType_t t) { vb_delay_ms(t); }
