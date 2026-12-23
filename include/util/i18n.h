#ifndef __util__i_n_h
#define __util__i_n_h

#ifdef __cplusplus
extern "C" {
#endif

#include "esp_err.h"
#include <stdbool.h>

struct cJSON;

esp_err_t i18n_init(void);
void i18n_deinit(void);
void i18n_dump(void);
/**
 * Whether the screen's fonts can show this language file (parsed): false if they lack letters in
 * more than half of its texts, as for Russian and Japanese. i18n_init() then stays in English.
 */
bool i18n_can_show(const struct cJSON* root);

/**
 * A translation can stand in for its English text as a printf format: its % parts are the first
 * of the English text's, in the same order and of the same kinds.
 */
bool i18n_format_fits(const char* key, const char* text);
const char* _(const char* str);

#ifdef __cplusplus
}
#endif

#endif
