#pragma once
#include <stdbool.h>

#include "esp_camera.h"
#include "esp_err.h"

/* Try each known M5Cam pin map; keep the first that gives a valid JPEG. */
esp_err_t camera_start(void);

bool camera_ready(void);
const char *camera_board_name(void);
bool camera_has_psram(void);
const char *camera_resolution(void);  /* e.g. "VGA 640x480" */

/* Flip/mirror the image; saved in NVS and applied at every boot. */
esp_err_t camera_set_orientation(bool vflip, bool hmirror);
bool camera_vflip(void);
bool camera_hmirror(void);

/* esp_camera_fb_get/return behind one mutex: the stream and the motion
 * watcher share the frame buffer(s). Returns NULL on failure. */
camera_fb_t *camera_grab(void);
void camera_release(camera_fb_t *fb);
