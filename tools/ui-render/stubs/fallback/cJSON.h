#pragma once
/* Only used when the tree carries no cJSON source (build.sh looks for one). */
#include <stdbool.h>
typedef struct cJSON { struct cJSON *next, *prev, *child; int type; char* valuestring; int valueint; double valuedouble; char* string; } cJSON;
cJSON* cJSON_Parse(const char* s); bool cJSON_IsObject(const cJSON* c); bool cJSON_IsString(const cJSON* c);
cJSON* cJSON_GetObjectItem(const cJSON* c, const char* k); void cJSON_Delete(cJSON* c);
cJSON* cJSON_CreateObject(void);
cJSON* cJSON_AddBoolToObject(cJSON* object, const char* name, bool boolean);
cJSON* cJSON_AddNumberToObject(cJSON* object, const char* name, double number);
cJSON* cJSON_AddStringToObject(cJSON* object, const char* name, const char* string);
