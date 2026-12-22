// Prints the page's fixture (device.json): the answers of the firmware's own configSchema and
// configList commands (src/api/config.c) for the default settings. Built and run by
// make_fixture.py.
#include "cJSON.h"
#include "config.h"
#include "config_defs.h"
#include "system/websocket_handler.h"
#include <stdio.h>
#include <string.h>

void api_register_config(void);

static const websocket_command_t* commands[32];
static int count;

void websocket_register_command(const websocket_command_t* command) {
    if (count < 32) commands[count++] = command;
}

static cJSON* ask(const char* name, const char* json) {
    for (int i = 0; i < count; i++) {
        if (strcmp(commands[i]->command, name) != 0) continue;
        cJSON* arg = cJSON_Parse(json);
        cJSON* reply = cJSON_CreateObject();
        int err = commands[i]->func(arg, reply, NULL);
        cJSON_Delete(arg);
        if (err == CMD_OK) return reply;
        fprintf(stderr, "%s %s: error %d\n", name, json, err);
        return NULL;
    }
    fprintf(stderr, "no command %s\n", name);
    return NULL;
}

// Every page of the schema, as the web page asks for them.
static cJSON* pages(const char* help) {
    cJSON* all = cJSON_CreateArray();
    for (int offset = 0, n = 0; offset >= 0; n++) {
        char arg[64];
        snprintf(arg, sizeof(arg), "{\"offset\":%d,\"help\":%s}", offset, help);
        cJSON* page = n < 50 ? ask("configSchema", arg) : NULL;
        if (page == NULL) return NULL;
        const cJSON* next = cJSON_GetObjectItem(page, "next");
        offset = next != NULL ? next->valueint : -1;
        // The items are text the handler wrote itself: parsed here with the rest.
        char* text = cJSON_PrintUnformatted(page);
        cJSON_Delete(page);
        cJSON_AddItemToArray(all, cJSON_Parse(text));
        cJSON_free(text);
    }
    return all;
}

int main(void) {
    config_load_default(&Config);
    strcpy(Config._filename, "/config.json");
    api_register_config();

    cJSON* with_help = pages("true");
    cJSON* without = pages("false");
    cJSON* list = ask("configList", "{}");
    if (with_help == NULL || without == NULL || list == NULL) return 1;

    cJSON* root = cJSON_CreateObject();
    cJSON_AddItemToObject(root, "schemaPagesHelp", with_help);
    cJSON_AddItemToObject(root, "schemaPagesNoHelp", without);
    cJSON_AddItemToObject(root, "configList", list);
    puts(cJSON_PrintUnformatted(root));
    return 0;
}
