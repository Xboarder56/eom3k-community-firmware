/**
 * The HAL adds the display to the SPI bus with room for 200 queued transfers (eom-hal display.c,
 * queue_size). The SPI driver makes two queues of that many entries of 12 bytes, 4.9 KB of heap
 * that is held for good, and nothing ever uses them: the display is written with polling transfers
 * (spi_device_polling_transmit), which do not go through the queues. The HAL is a prebuilt library,
 * so the request is cut here on its way to the driver. Linked with
 * -Wl,--wrap=spi_bus_add_device (src/CMakeLists.txt).
 *
 * The SD card's device asks for 4 and gets them. A HAL that asks for few itself passes unchanged:
 * this file can then go.
 */
#include "driver/spi_master.h"

// More than any device here has in flight at once.
#define SPI_QUEUE_MAX 8

esp_err_t __real_spi_bus_add_device(
    spi_host_device_t host, const spi_device_interface_config_t* config, spi_device_handle_t* handle
);
esp_err_t __wrap_spi_bus_add_device(
    spi_host_device_t host, const spi_device_interface_config_t* config, spi_device_handle_t* handle
);

esp_err_t __wrap_spi_bus_add_device(
    spi_host_device_t host, const spi_device_interface_config_t* config, spi_device_handle_t* handle
) {
    if (config == NULL || config->queue_size <= SPI_QUEUE_MAX) {
        return __real_spi_bus_add_device(host, config, handle);
    }
    spi_device_interface_config_t cut = *config;
    cut.queue_size = 1; // the driver takes no 0
    return __real_spi_bus_add_device(host, &cut, handle);
}
