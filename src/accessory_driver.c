#include "accessory_driver.h"
#include "drivers/sc16is740.h"
#include "eom-hal.h"
#include "esp_log.h"
#include "maus_bus.h"
#include "system/event_manager.h"
#include "tscode.h"
#include <string.h>

static const char* TAG = "accessory_driver";
static uint8_t last_speed;
static accessory_halt_state_t halt_state;

static maus_bus_err_t
_accessory_read(uint8_t address, uint8_t subaddress, uint8_t* data, size_t len) {
    maus_bus_err_t err = MAUS_BUS_OK;
    eom_hal_accessory_master_read_register(address, subaddress, data, len);
    return err;
}

static maus_bus_err_t
_accessory_write(uint8_t address, uint8_t subaddress, uint8_t* data, size_t len) {
    maus_bus_err_t err = MAUS_BUS_OK;
    eom_hal_accessory_master_write_register(address, subaddress, data, len);
    return err;
}

static maus_bus_err_t _accessory_probe(uint8_t address) {
    maus_bus_err_t err = MAUS_BUS_OK;
    if (EOM_HAL_OK != eom_hal_accessory_master_probe(address)) err = MAUS_BUS_FAIL;
    return err;
}

static void _device_speed_cb(
    maus_bus_driver_t* driver, maus_bus_device_t* device, maus_bus_address_t address, void* ptr
) {
    uint8_t speed = *((uint8_t*)ptr);

    if (driver->uart != NULL && driver->uart->transmit != NULL) {
        if (device->features.tscode) {
            tscode_command_t cmd = TSCODE_COMMAND_DEFAULT;
            cmd.type = speed > 0 ? TSCODE_RECIPROCATING_MOVE : TSCODE_CONDITIONAL_STOP;
            cmd.speed = (tscode_unit_t*)malloc(sizeof(tscode_unit_t));
            if (cmd.speed == NULL) {
                ESP_LOGE(TAG, "_device_speed_cb: out of memory");
                return;
            }
            cmd.speed->unit = TSCODE_UNIT_BYTE;
            cmd.speed->value = speed;
            ESP_LOGD(TAG, " -> TSCODE Device: %s", device->product_name);

            char buffer[120] = "";
            tscode_serialize_command(buffer, &cmd, 120);

            ESP_LOGD(TAG, "    -> Serialized: %s", buffer);
            tscode_dispose_command(&cmd);

            driver->uart->transmit((uint8_t*)buffer, strlen(buffer));
        }
    }
}

static void _evt_speed_change(
    const char* event,
    EVENT_HANDLER_ARG_TYPE event_arg_ptr,
    int speed,
    EVENT_HANDLER_ARG_TYPE handler_arg
) {
    // Sent also if it is the last one again: STOP repeats a 0 that may have been missed.
    last_speed = speed;
    if (speed > 0) accessory_halt_forget(&halt_state);

    ESP_LOGD(TAG, "_evt_speed_change(%d);", speed);

    maus_bus_enumerate_devices(_device_speed_cb, &last_speed);
}

// The address a registered device is spoken to at.
static uint8_t _device_address(const maus_bus_device_t* device, const uint8_t* address) {
    if (device->features.serial) return SC16_ADDRESS;
    return device->features.tscode || address == NULL ? 0x69 : address[0];
}

static bool _answers(uint8_t address) {
    // One lost probe on the bus is not an unplugged accessory.
    for (int i = 0; i < 3; i++) {
        if (eom_hal_accessory_master_probe(address) == EOM_HAL_OK) return true;
    }
    return false;
}

typedef struct {
    void (*each)(const char* name, void* arg);
    void* arg;
} _list_t;

static void _list_device(
    maus_bus_driver_t* driver, maus_bus_device_t* device, maus_bus_address_t address, void* arg
) {
    const _list_t* list = arg;
    if (_answers(_device_address(device, address))) list->each(device->product_name, list->arg);
}

void accessory_driver_list(void (*each)(const char* name, void* arg), void* arg) {
    _list_t list = { each, arg };
    maus_bus_enumerate_devices(_list_device, &list);
}

static void _halt_device(
    maus_bus_driver_t* driver, maus_bus_device_t* device, maus_bus_address_t address, void* arg
) {
    if (!device->features.tscode) return;
    // S00 is immediate halt. The bundled serializer emits T00 for this one opcode.
    uint8_t halt[] = "S00\n";
    // The public HAL writes return void. Probe the actual UART transport after submission
    // to catch an unreachable adapter; there is no protocol-level stop acknowledgement.
    uint8_t transport_addr = _device_address(device, address);
    bool sent = driver && driver->uart && driver->uart->transmit &&
                driver->uart->transmit(halt, sizeof(halt) - 1) == MAUS_BUS_OK;
    accessory_halt_t result =
        accessory_halt_note(&halt_state, transport_addr, sent, _answers(transport_addr));
    if (result != ACCESSORY_HALT_OK) {
        ESP_LOGE(TAG, "Could not send halt to %s", device->product_name);
    }
    if (result > *(accessory_halt_t*)arg) *(accessory_halt_t*)arg = result;
}

accessory_halt_t accessory_driver_halt(void) {
    accessory_halt_t worst = ACCESSORY_HALT_OK;
    last_speed = 0;
    if (maus_bus_enumerate_devices(_halt_device, &worst) != MAUS_BUS_OK) return ACCESSORY_HALT_FAILED;
    return worst;
}

static void _evt_arousal_change(
    const char* event,
    EVENT_HANDLER_ARG_TYPE event_arg_ptr,
    int arousal,
    EVENT_HANDLER_ARG_TYPE handler_arg
) {
    static uint16_t last_value = 0;
    if (arousal == last_value) return;
    last_value = arousal;

    ESP_LOGD(TAG, "_evt_arousal_change(%d);", arousal);
}

void accessory_driver_init(void) {
    maus_bus_config_t config = {
        .read = _accessory_read,
        .write = _accessory_write,
        .probe = _accessory_probe,
    };

    maus_bus_init(&config);

    event_manager_register_handler(EVT_SPEED_CHANGE, _evt_speed_change, NULL);
    event_manager_register_handler(EVT_AROUSAL_CHANGE, _evt_arousal_change, NULL);
}