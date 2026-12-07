#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Viewer Viewer;

typedef enum {
    VIEWER_ACT_NONE = 0,
    VIEWER_ACT_QUIT,
    VIEWER_ACT_DISPLAYS_CHANGED,
    VIEWER_ACT_SCENE_RIO,
    VIEWER_ACT_SCENE_TMA,
    VIEWER_ACT_SCENE_GIG,
    VIEWER_ACT_SCENE_SDU,
    VIEWER_ACT_ZOOM_IN,
    VIEWER_ACT_ZOOM_OUT,
    VIEWER_ACT_PAN_LEFT,
    VIEWER_ACT_PAN_RIGHT,
    VIEWER_ACT_PAN_UP,
    VIEWER_ACT_PAN_DOWN,
    VIEWER_ACT_RESET_CAM,
    VIEWER_ACT_TOGGLE_RADAR,
    VIEWER_ACT_TOGGLE_LABELS,
    VIEWER_ACT_TOGGLE_TRAILS,
    VIEWER_ACT_TOGGLE_HUD,
    VIEWER_ACT_TOGGLE_FULLSCREEN,
    VIEWER_ACT_HOUR_PREV,
    VIEWER_ACT_HOUR_NEXT,
    VIEWER_ACT_HOUR_NOW,
} ViewerAction;

bool viewer_init(bool screensaver, bool mouse_dismiss);
int viewer_displays(void);
const char *viewer_display_name(int index);
Viewer *viewer_open(int width, int height, bool fullscreen, int display);
void viewer_destroy(Viewer *view);
bool viewer_select(Viewer *view);
void viewer_toggle_fullscreen(Viewer *view);
ViewerAction viewer_next_event(void);
void viewer_size(int *width, int *height);
bool viewer_layout(int width, int height, int cols, int rows, int cell, int base);
bool viewer_frame(const uint8_t *cells, const uint8_t *glow, const uint8_t *backdrop,
                  const float *water, const char *hud, const float *hud_tint, const char *snapshot);
void viewer_close(void);

#ifdef __cplusplus
}
#endif
