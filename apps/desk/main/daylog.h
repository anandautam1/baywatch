#pragma once
/* The last 24 hours for GET /log (components/linak/linak_day.h). RAM only. */
#include <stddef.h>

#include "esp_err.h"

esp_err_t daylog_start(void);
void daylog_json(char *out, size_t cap);
