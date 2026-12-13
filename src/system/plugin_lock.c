/**
 * A plugin's own lock, from outside its handlers (system/plugin_lock.h).
 */
#include "system/plugin_lock.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mt_actions_internal.h"

bool plugin_lock_take(mta_plugin_t* plugin, uint32_t wait_ms) {
    if (plugin == NULL) return false;
    // Every plugin loaded has one: the loader gives no plugin without it.
    if (plugin->lock == NULL) return false;
    if (xSemaphoreGetMutexHolder(plugin->lock) == xTaskGetCurrentTaskHandle()) return false;
    return xSemaphoreTake(plugin->lock, pdMS_TO_TICKS(wait_ms)) == pdTRUE;
}

void plugin_lock_give(mta_plugin_t* plugin) {
    if (plugin != NULL && plugin->lock != NULL) xSemaphoreGive(plugin->lock);
}
