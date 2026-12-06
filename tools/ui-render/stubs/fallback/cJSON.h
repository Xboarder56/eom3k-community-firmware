#pragma once
/* Only used when the tree carries no cJSON source (build.sh looks for one). */
#include <stdbool.h>
typedef struct cJSON { struct cJSON *next, *prev, *child; int type; char* valuestring; int valueint; double valuedouble; char* string; } cJSON;
cJSON* cJSON_Parse(const char* s); bool cJSON_IsObject(const cJSON* c); bool cJSON_IsString(const cJSON* c);
cJSON* cJSON_GetObjectItem(const cJSON* c, const char* k); void cJSON_Delete(cJSON* c);
