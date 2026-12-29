
#include "accessory_driver.h"
#include "api/broadcast.h"
#include "api/index.h"
#include "bluetooth_manager.h"
#include "calibration.h"
#include "config.h"
#include "config_defs.h"
#include "console.h"
#include "driver/gpio.h"
#include "drivers/plugin_driver.h"
#include "eom-hal.h"
#include "esp_chip_info.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "orgasm_control.h"
#include "system/websocket_handler.h"
#include "polyfill.h"
#include "actions/http.h"
#include "system/accessory_link.h"
#include "system/action_manager.h"
#include "system/diagnostics.h"
#include "data_logger.h"
#include "system/event_manager.h"
#include "system/http_server.h"
#include "system/motor_watchdog.h"
#include "system/sd_card_watch.h"
#include "system/sd_display_bus.h"
#include "system/web_ui.h"
#include "ui/knob_light.h"
#include "ui/toast.h"
#include "ui/ui.h"
#include "update_mode.h"
#include "util/ble_bond_purge.h"
#include "util/i18n.h"
#include "version.h"
#include "util/wifi_level.h"
#include "wifi_manager.h"
#include <esp_bt.h>
#include <esp_heap_caps.h>
#include "system/phone_link.h"
#include "system/wifi_setup.h"
#include <esp_https_ota.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <pthread.h>
#include <time.h>

static const char* TAG = "main";

// Static buffers for FreeRTOS tasks
#define MAIN_TASK_STACK_SIZE (8 * 1024)
// ble_driver plugins' handlers run here. 6 KB: an error raised at mt-actions' nesting limit
// (10 levels of 208 bytes, about 500 bytes in use when a handler starts) takes about 1.8 KB more
// for mta_raise and the log's vfprintf, which overflowed 4 KB.
#define PLUGIN_TASK_STACK_SIZE (6 * 1024)

// Free internal heap required before starting Bluetooth. Measured on 2.1.0-rc.5 with three
// plugins: the BLE controller + NimBLE host take about 38 KB, and the rest of the system needs
// roughly 12 KB left over to keep running (web server sessions, plugin requests).
#define BT_MIN_FREE_HEAP BLUETOOTH_MIN_FREE_HEAP

// The control side has core 1: the main task (the control loop, the buttons and the knob, the screen)
// and the plugin task, which sends the toys' writes. All that belongs to the radios and the network is
// on core 0 (Wi-Fi, Bluetooth, the timers, the web server, mDNS), so a page that is loaded or a network
// that is joined does not hold up a control step or a stop. Named here and not left to the scheduler:
// ESP-IDF 4.4 started the main task on the idle core 1, 6.x starts a new task on its maker's core 0,
// and its first float instruction keeps a task on its core for good. doc/IDF61.md, "Tasks and cores",
// has the whole list and what to check at every ESP-IDF upgrade (tools/task_cores_check.py, getState
// "cores").
#define CONTROL_CORE 1

// The line the SD card answers on (MISO of the SPI bus that the HAL sets up for the card and the
// display). The card lets go of it while it is not selected, and nothing on the board holds it then.
#define SD_CARD_ANSWER_GPIO GPIO_NUM_19

static StackType_t main_task_stack[MAIN_TASK_STACK_SIZE / sizeof(StackType_t)];
static StaticTask_t main_task_tcb;

static StackType_t plugin_task_stack[PLUGIN_TASK_STACK_SIZE / sizeof(StackType_t)];
static StaticTask_t plugin_task_tcb;

static void print_boot_banner(void) {
    const esp_partition_t* running = esp_ota_get_running_partition();
    size_t free_now = esp_get_free_heap_size();
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);

    printf("\n\n**** MAUS-TEC EDGE-O-MATIC 3000 ****\n\n");
    printf(
        "EOM-FW %s   (IDF %s) (HAL %s)\n", EOM_VERSION, esp_get_idf_version(), eom_hal_get_version()
    );
    printf("BUILD %s %s   PART %s\n", __DATE__, __TIME__, running ? running->label : "?");
    printf("%u BYTES FREE\n\n", (unsigned)free_now);
}

static void print_memory_diagnostics(uint32_t heap_at_start) {
    size_t free_now = esp_get_free_heap_size();
    size_t min_ever = esp_get_minimum_free_heap_size();
    size_t free_internal = esp_get_free_internal_heap_size();
    size_t largest_block = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    long delta = (long)free_now - (long)heap_at_start;

    printf(
        "MEM: free=%u min=%u internal=%u largest=%u delta=%ld\n",
        (unsigned)free_now,
        (unsigned)min_ever,
        (unsigned)free_internal,
        (unsigned)largest_block,
        delta
    );
}

// How the settings came about at this start, for the WiFi Setup offer (wifi_setup_offer_due): a
// card is in, and its settings file was read or it had none and got a new one.
static bool s_card_in, s_settings_read;

void storage_init() {
    long long int cardSize = eom_hal_get_sd_size_bytes();

    if (cardSize == -1) {
        ui_set_icon(UI_ICON_SD, -1);
        config_load_default(&Config);
        // The user's own Arousal Limit and motor speeds are on the card: do not start without a word.
        ui_toast("%s", _("No usable SD card:\ndefault settings."));
        return;
    }

    ui_set_icon(UI_ICON_SD, SD_ICON_PRESENT);
    printf("SD Card Size: %llu MB\n", cardSize / 1000000ULL);

    s_card_in = true;
    esp_err_t err = config_init();
    // Not a file that is there and could not be used (not JSON, a card error): it may name a
    // network that this start does not know of.
    s_settings_read = err == ESP_OK || err == ESP_ERR_NOT_FOUND;
}

/**
 * A pressure sensor fault stopped the motor (EVT_SENSOR_FAULT 1, from the control step;
 * orgasm_control_sensor_fault). The control code has stopped it and logged it; this says so on
 * the screen. Recovery (0) shows nothing: nothing restarts by itself.
 */
static void on_sensor_fault(
    const char* event, EVENT_HANDLER_ARG_TYPE arg_ptr, int arg, EVENT_HANDLER_ARG_TYPE handler_arg
) {
    (void)event;
    (void)arg_ptr;
    (void)handler_arg;
    if (arg) ui_toast("%s", _("Pressure sensor fault: motor stopped."));
}

/** After a stop: says why, if the device made it itself. (A sensor fault has its own event.) */
static orgasm_stop_cause_t show_stop_cause(void) {
    orgasm_stop_cause_t cause = orgasm_control_take_stop_cause();
    switch (cause) {
    case OC_STOP_WATCHDOG:
        ESP_LOGE(TAG, "The control loop was held up for over 5 s with the motor on: motor stopped");
        ui_toast("%s", _("Motor stopped:\nthe device was busy."));
        break;
    case OC_STOP_PLUGIN_GONE:
        ESP_LOGW(TAG, "The plugin that ran the motor is gone: motor stopped");
        ui_toast("%s", _("Motor stopped:\nits plugin is gone."));
        break;
    case OC_STOP_PLUGIN_ERRORS:
        ESP_LOGE(TAG, "The plugin that ran the motor keeps failing: motor stopped");
        ui_toast("%s", _("Motor stopped:\nits plugin failed."));
        break;
    case OC_STOP_PHONE_LOST:
        ESP_LOGW(TAG, "The phone that ran the motor went silent or is gone: motor stopped");
        ui_toast("%s", _("Motor stopped:\nphone link lost."));
        break;
    default: break;
    }
    return cause;
}

static void orgasm_task(void* args) {
    // for (;;) {
    orgasm_control_tick();

    // vTaskDelay(1);
    // }
}

static void hal_task(void* args) {
    // for (;;) {
    eom_hal_tick();
    ui_inputs_polled();

    // vTaskDelay(1);
    // }
}

static void ui_task(void* args) {
    // for (;;) {
    ui_tick();
    // UI.tick();
    // Page::DoLoop();

    // vTaskDelay(1);
    // }
}

_Static_assert(
    WIFI_LEVEL_DISCONNECTED == WIFI_ICON_DISCONNECTED && WIFI_LEVEL_POOR == WIFI_ICON_NO_SIGNAL &&
        WIFI_LEVEL_WEAK == WIFI_ICON_WEAK_SIGNAL && WIFI_LEVEL_STRONG == WIFI_ICON_STRONG_SIGNAL,
    "wifi_level() gives the symbol's number"
);

static void loop_task(void* args) {
    // for (;;) {
    static long lastStatusTick = 0;
    static long lastTick = 0;
    static long lastMemoryTick = 0;
    static uint32_t heap_at_start = 0;

    if (heap_at_start == 0) {
        heap_at_start = esp_get_free_heap_size();
    }

    // Web server and mDNS for a Wi-Fi link that came up by itself (a reconnection).
    wifi_manager_tick();

    // Periodically send out WiFi status:
    bool wifi_due = millis() - lastStatusTick > 1000 * 10;
    if (wifi_due) {
        lastStatusTick = millis();
        api_broadcast_network_status();
    }

    // The Wi-Fi symbol: at once when the link comes or goes (reading the status is one variable),
    // its strength with the status above. The driver is asked for the signal only then, as before.
    static bool wifi_was_up = false;
    static int wifi_shown = WIFI_LEVEL_DISCONNECTED;
    bool wifi_up = wifi_manager_get_status() == WIFI_MANAGER_CONNECTED;
    if (wifi_due || wifi_up != wifi_was_up) {
        wifi_was_up = wifi_up;
        wifi_shown = wifi_level(wifi_up, wifi_up ? wifi_manager_get_rssi() : -1, wifi_shown);
        ui_set_icon(UI_ICON_WIFI, wifi_shown);
    }

    if (millis() - lastTick > 1000 / 15) {
        ESP_LOGD(
            TAG,
            "%%heap=%d, min=%d, internal=%d",
            esp_get_free_heap_size(),
            esp_get_minimum_free_heap_size(),
            esp_get_free_internal_heap_size()
        );

        lastTick = millis();
    }

    // One readings frame per new control-loop sample while anyone is subscribed; the WebSocket
    // layer paces each client to the rate it asked for (default ~15 Hz).
    static unsigned long last_sample_ms = 0;
    unsigned long sample_ms = orgasm_control_get_last_update_ms();
    if (sample_ms != last_sample_ms) {
        last_sample_ms = sample_ms;
        if (websocket_readings_wanted()) api_broadcast_readings();
    }
    knob_light_show_tick((uint32_t)millis());
    api_broadcast_knob_light();

    // How busy the processor is, for getState (cpu).
    static long last_cpu_tick = 0;
    if (millis() - last_cpu_tick >= DIAGNOSTICS_CPU_SAMPLE_MS) {
        last_cpu_tick = millis();
        diagnostics_cpu_sample();
    }

    // Periodically print memory diagnostics
    if (millis() - lastMemoryTick > 5000) {
        lastMemoryTick = millis();
        print_memory_diagnostics(heap_at_start);
    }

    // Tick and see if we need to save config:
    config_enqueue_save(-1);
    // After it: if a save failed because the card is gone, this message is the one that stays.
    sd_card_watch_poll();

    // Feature plugins (ble_driver plugins get "tick" from plugin_driver_tick() instead).
    event_manager_dispatch(EVT_TICK, NULL, millis());

    // Deliver a finished plugin HTTP request made by a feature plugin.
    action_http_poll(false);

    vTaskDelay(1);
    // }
}

static void plugin_task(void* args) {
    while (true) {
        // How long this task waits for its turn, for getState (pluginGapMaxMs).
        diagnostics_plugin_pass();
        if (update_mode_try_work()) {
            plugin_driver_tick();
            update_mode_end_work();
        }
        vTaskDelay(1);
    }
}

static bool boot_pending_verification(void) {
    const esp_partition_t* configured = esp_ota_get_boot_partition();
    const esp_partition_t* running = esp_ota_get_running_partition();

    if (!running) {
        ESP_LOGE(TAG, "Could not identify running firmware");
        return false;
    }

    if (configured && configured != running) {
        ESP_LOGW(
            TAG,
            "Configured OTA boot partition at offset 0x%08" PRIx32
            ", but running from offset 0x%08" PRIx32,
            configured->address,
            running->address
        );
        ESP_LOGW(
            TAG,
            "(This can happen if either the OTA boot data or preferred boot image become corrupted "
            "somehow.)"
        );
    }

    ESP_LOGD(
        TAG,
        "Running partition type %d subtype %d (offset 0x%08" PRIx32 ")",
        running->type,
        running->subtype,
        running->address
    );

    esp_ota_img_states_t state;
    esp_err_t err = esp_ota_get_state_partition(running, &state);
    // Factory and directly flashed images may have no OTA state.
    if (err != ESP_OK && err != ESP_ERR_NOT_FOUND && err != ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(TAG, "Cannot read OTA image state: %s", esp_err_to_name(err));
    }
    return err == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;
}

static void main_task(void* args) {
    // Loud if a kernel ever starts it elsewhere (see CONTROL_CORE).
    int core = xPortGetCoreID();
    if (core == CONTROL_CORE) {
        ESP_LOGI(TAG, "Main task on core %d", core);
    } else {
        ESP_LOGE(TAG, "Main task on core %d: it belongs on core %d", core, CONTROL_CORE);
    }

    ui_open_page(&PAGE_EDGING_STATS, NULL);
    // A device that never had a network: the setup from a phone is offered, once. Not when
    // config.json names a network, with or without a card to keep one on (menus/wifi_setup_menu.c).
    if (wifi_setup_offer_due(s_card_in, s_settings_read)) {
        ui_open_page(&PAGE_WIFI_SETUP_OFFER, NULL);
    }
    ui_reset_idle_timer();
    orgasm_control_set_output_mode(OC_MANUAL_CONTROL);
    // The start's colours go on over the main screen, until something else sets the light.
    knob_light_show_yield();

    bool pending = boot_pending_verification();
    TickType_t previous_loop = xTaskGetTickCount();
    TickType_t healthy_since = previous_loop;
    uint32_t stops_seen, own_stops_seen;
    orgasm_control_stop_counts(&stops_seen, &own_stops_seen);
    bool was_running = false;

    for (;;) {
        if (update_mode_active()) {
            vTaskDelay(1);
        } else {
            loop_task(NULL);
        }
        hal_task(NULL);
        ui_task(NULL);
        // A stop ends Calibrate's motor check (the motor is already off: the stop wrote 0 at once).
        // One from a client that ended a running session (as seen on this pass or the last; read
        // before the count) is reported as EVT_USER_STOP, here and not by the command: resends find
        // nothing running and are not reported. The STOP button knows whether something ran; with a
        // client's stop in the same pass, one report says "button".
        bool running = orgasm_control_session_running();
        uint32_t stops, own_stops;
        orgasm_control_stop_counts(&stops, &own_stops);
        bool remote_stop = api_edging_take_remote_stop();
        bool button_stop = ui_take_stop_button();
        const char* stopped_by = button_stop ? "button" : "remote";
        if (stops != stops_seen) {
            // A stop the device made itself (a pressure sensor fault, the watchdog) is not a
            // client's. Counted, not told by the last stop's cause, so a client's stop in the same
            // pass as one of those (before or after it) is still reported. One for a phone that
            // was lost while it drove the motor is the device's own too, but reported, as "link"
            // (doc/BLE.md 10).
            bool client_stop = stops - stops_seen > own_stops - own_stops_seen;
            stops_seen = stops;
            own_stops_seen = own_stops;
            calibration_stop_motor();
            bool phone_lost = show_stop_cause() == OC_STOP_PHONE_LOST;
            if (phone_lost && !client_stop && !remote_stop && !button_stop) stopped_by = "link";
            if ((was_running || running) && (client_stop || phone_lost)) remote_stop = true;
        }
        if (remote_stop || button_stop) event_manager_dispatch(EVT_USER_STOP, (void*)stopped_by, 0);
        was_running = running && !remote_stop && !button_stop;
        // Live readings to a phone, the lock release after a lost link, the status icon.
        phone_link_main_tick();
        // WiFi Setup: what its page asked for, its time limits, its network closed at every ending.
        wifi_setup_main_tick();
        // Before the update check: it also ends a motor check when an update starts.
        calibration_tick();
        // A plugin installed over the WebSocket is loaded here, between main-loop passes
        // (pluginInstall); a replaced plugin is freed once no other task is using it. It refuses
        // during an update itself.
        action_manager_poll();
        // What a client asked for: a search or a connection. The control step does not run while one
        // blocks, and nothing can start the motor (system/accessory_link.h).
        accessory_link_poll();
        // An update asked for from the web page: what the main task does of it.
        api_firmware_tick();
        api_fsutils_tick();
        // A menu callback can enter update mode during ui_task.
        if (update_mode_active()) {
            // The control step does not run, but a recording stopped by the Update menu is still
            // being saved: "Recording stopped." replaces its "Saving recording" message.
            data_logger_closing_poll();
            if (pending) healthy_since = previous_loop = xTaskGetTickCount();
            continue;
        }
        orgasm_task(NULL);
        // The longest pause between control steps, for getState (controlGapMaxMs).
        diagnostics_control_step((uint32_t)orgasm_control_get_last_update_ms());

        if (pending) {
            TickType_t now = xTaskGetTickCount();
            // Time blocked inside a menu or plugin does not demonstrate a responsive main loop.
            if (now - previous_loop > pdMS_TO_TICKS(1000)) healthy_since = now;
            previous_loop = now;
            if (now - healthy_since >= pdMS_TO_TICKS(30000)) {
                esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
                if (err == ESP_OK) {
                    pending = false;
                    ESP_LOGI(TAG, "Updated firmware confirmed after 30 seconds of main-loop activity");
                    ui_toast("%s\n%s", _("Update complete."), EOM_VERSION);
                } else {
                    ESP_LOGE(TAG, "Unable to confirm updated firmware: %s", esp_err_to_name(err));
                    healthy_since = now;
                }
            }
        }
    }
}

void app_main() {
    uint32_t heap_at_start = esp_get_free_heap_size();

    // Parse version string first so all subsystems can use EOM_PARSED_VERSION.
    version_init();

    // The controller runs BLE only (NimBLE), so the memory reserved for Classic Bluetooth is never
    // used. Give it to the heap before plugins load. Must happen before the controller starts.
    size_t heap_before_release = esp_get_free_heap_size();
    esp_err_t bt_rel = esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);
    ESP_LOGI(
        TAG,
        "Released Classic Bluetooth memory: %s (+%d bytes)",
        esp_err_to_name(bt_rel),
        (int)esp_get_free_heap_size() - (int)heap_before_release
    );

    // Hold the card's answer line high while the card lets go of it. ESP-IDF 5 and later wait before
    // every card command until the line is high, for up to 40 ms and with the screen's bus taken, and
    // then send the command all the same: so did every first use of the card after a pause, and every
    // use with the card pulled out. Before the HAL sets up the bus, so that the card's own start gains
    // too: that set-up (bus, card, display) leaves a pin's pull-up as it is, on ESP-IDF 4.4.6 and 6.1.1.
    gpio_pullup_en(SD_CARD_ANSWER_GPIO);

    // Initialize HAL and storage first
    eom_hal_init();
    // Once more, should a later HAL or ESP-IDF set up the bus's pins afresh.
    gpio_pullup_en(SD_CARD_ANSWER_GPIO);
    // Bluetooth bond records written by a build on another ESP-IDF, before NimBLE can read them
    // (util/ble_bond_purge.h). eom_hal_init has initialised NVS.
    ble_bond_purge_run();
    // Before any save of the settings: storage_init() can start one (a file of an older version), and
    // the saver must not find the lock missing when it takes it and there when it gives it back.
    sd_display_bus_init();
    storage_init();

    // Initialize core subsystems (networking initializes after SD plugin parsing below)
    console_init();
    ui_init();
    plugin_driver_init();
    orgasm_control_init();
    i18n_init();

    // Initialize accessory bus and action system
    accessory_driver_init();
    action_manager_init();
    data_logger_init();
    event_manager_register_handler(EVT_SENSOR_FAULT, on_sensor_fault, NULL);

    // Configure hardware from saved settings
    eom_hal_set_sensor_sensitivity(Config.sensor_sensitivity);
    knob_light_set_brightness(Config.led_brightness);
    // Red, green, blue, a second each. The start does not wait for them (ui/knob_light.h).
    knob_light_show_start((uint32_t)millis());

    // Show splash screen
    ui_open_page(&SPLASH_PAGE, NULL);

    // Load action plugins from SD card. This happens before Wi-Fi connects and Bluetooth starts:
    // parsing a plugin briefly needs several times its file size in free heap, and the network
    // stacks take most of the heap once they are up. Loading touches neither network; BLE
    // drivers bind later, when a device connects.
    action_manager_load_all_plugins();
    if (action_manager_get_plugin_count() > 0) {
        ui_set_icon(UI_ICON_PLUG, PLUGIN_ICON_ACTIVE);
    }

    knob_light_show_tick((uint32_t)millis());

    ESP_LOGI(TAG, "Heap before Wi-Fi: free %u", esp_get_free_heap_size());
    wifi_manager_init();
    web_ui_init();
    http_server_init();

    // The network is joined last, below, and the start does not wait for it.
    bool wifi_join = Config.wifi_on && Config.wifi_ssid[0] != '\0';

    knob_light_show_tick((uint32_t)millis());

    // The phone list, before Bluetooth starts (Phone Link, doc/BLE.md).
    phone_link_init();

    // Enable Bluetooth if configured
    if (Config.bt_on) {
        // NimBLE asserts (and the CPU halts on the boot screen) if it cannot allocate its
        // controller and buffer pools. When large plugins leave too little heap, skip Bluetooth
        // so the device still boots, and say why.
        size_t bt_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        size_t bt_largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        // This used to be asked with the network joined, when there was one. Now the join comes
        // after it, so what the join will take must be free as well: Bluetooth starts on the devices
        // it started on before (and no longer on one that had room only because the network was away).
        size_t bt_needed = BT_MIN_FREE_HEAP + (wifi_join ? BLUETOOTH_WIFI_JOIN_HEAP : 0);
        ESP_LOGI(
            TAG, "Heap before Bluetooth: free %u, largest block %u, needed %u", bt_free, bt_largest,
            (unsigned)bt_needed
        );

        if (bt_free < bt_needed) {
            ESP_LOGE(
                TAG,
                "Not enough heap for Bluetooth (%u < %u). Remove a plugin from the SD card.",
                bt_free,
                (unsigned)bt_needed
            );
            ui_toast("%s", _("Bluetooth off:\nlow memory.\nRemove a plugin."));
            ui_set_icon(UI_ICON_BT, -1);
        } else {
            bluetooth_manager_init();
            ESP_LOGI(
                TAG,
                "Heap after Bluetooth: free %u",
                heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
            );
            // bluetooth_manager_init() sets the icon: on only if it started (on ESP-IDF 5+
            // nimble_port_init() can fail, logged there, and Bluetooth then stays off).
        }
    } else {
        ui_set_icon(UI_ICON_BT, -1);
    }

#ifdef EOM_BOND_PURGE_TEST
    ui_toast("Bond purge test:\n%s", ble_bond_purge_test_result());
#endif

    // Wi-Fi: start to join the network, and do not wait for it. The main screen, the knob, the buttons
    // and automatic mode are there at once, also when the network is away (the start used to stand
    // still here for 3 to 30 s). The join goes on by itself, as after a lost link: the main loop sets
    // the Wi-Fi symbol when the link is there and starts the web server and mDNS for it
    // (wifi_manager_tick), on its own core, away from the radio's work (CONTROL_CORE).
    //
    // After Bluetooth, never while it starts. So each radio starts as it already does elsewhere:
    // Bluetooth with the station idle, as at a start with Wi-Fi off, and the join with Bluetooth
    // running, as when Wi-Fi is turned on in the Networking menu or a lost link comes back.
    if (Config.wifi_on) {
        wifi_manager_start_connect(Config.wifi_ssid, Config.wifi_key); // logs why if it cannot
        // The cross, until the main loop sees the link.
        ui_set_icon(UI_ICON_WIFI, WIFI_ICON_DISCONNECTED);
    }

    print_boot_banner();

    // With the main task on its core: it runs whenever the main task sleeps, never behind the network
    // side, and the main task, which waits for a plugin's handler that runs here, never waits for that
    // side either. Left to the scheduler it was bound by chance, where its first handler ran.
    TaskHandle_t plugin_handle = xTaskCreateStaticPinnedToCore(
        plugin_task,
        "PLUGIN",
        PLUGIN_TASK_STACK_SIZE / sizeof(StackType_t),
        NULL,
        tskIDLE_PRIORITY,
        plugin_task_stack,
        &plugin_task_tcb,
        CONTROL_CORE
    );

    // It starts at once, beside the last lines here.
    TaskHandle_t main_handle = xTaskCreateStaticPinnedToCore(
        main_task,
        "MAIN",
        MAIN_TASK_STACK_SIZE / sizeof(StackType_t),
        NULL,
        tskIDLE_PRIORITY + 1,
        main_task_stack,
        &main_task_tcb,
        CONTROL_CORE
    );

    diagnostics_set_tasks(main_handle, plugin_handle);
    motor_watchdog_start();

    // Initial memory diagnostics
    print_memory_diagnostics(heap_at_start);
    printf("READY.\n\n");
}