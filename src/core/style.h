// A Saver Style Module: a table of plain functions, so a style could later come from a DLL or a .so.
// Portable C ABI, no OS headers. A style never draws: it describes its sprites once and fills a frame each time.
#pragma once

#include <stdint.h>

#include "frame.h"
#include "parts.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FV_STYLE_ABI 3

// One setting a module takes through apply(). The settings window, saved settings and the MCP all come from this list.
enum fv_option_kind { FV_OPTION_CHOICE = 0, FV_OPTION_NUMBER = 1 };

typedef struct fv_option {
    const char* key;           // as given to apply(), e.g. "speed"
    const char* label;         // shown to people, e.g. "Speed"
    int kind;                  // FV_OPTION_CHOICE or FV_OPTION_NUMBER
    const char* choices;       // CHOICE: the values, separated by '|', e.g. "wings|jets|mix"
    const char* choice_labels; // CHOICE: what people see, in the same order, e.g. "Wings|Jets|Mix"
    float min, max, step;      // NUMBER: the range, and the step a value snaps to
    float initial;             // NUMBER: the default value; CHOICE: the index of the default choice
} fv_option;

typedef struct fv_style_info {
    const char* id;          // e.g. "vacuums"
    const char* name;        // shown to people
    const char* description; // one sentence, shown to people and AI agents
    float background[3];     // the sky behind everything: red, green, blue, 0 to 1
    uint32_t sprite_count;
    const fv_sprite_def* sprites;
    float bake_scale_per_height; // the largest sprite scale the style uses, per pixel of screen height
    uint32_t max_instances;      // the most instances one frame can hold
    uint32_t option_count;
    const fv_option* options;
} fv_style_info;

enum fv_quality { FV_QUALITY_LOW = 0, FV_QUALITY_FULL = 1 };

typedef struct fv_style_api {
    uint32_t abi; // FV_STYLE_ABI
    const fv_style_info* (*describe)(void);
    void* (*create)(uint32_t seed); // all memory the style needs is taken here
    void (*resize)(void* style, float width, float height);
    void (*set_quality)(void* style, int quality); // FV_QUALITY_LOW or FV_QUALITY_FULL
    void (*update)(void* style, float dt);        // the only source of time
    void (*emit)(void* style, fv_frame* frame);   // back to front; never allocates
    int (*apply)(void* style, const char* key, const char* value); // returns 1 if the setting was understood
    void (*destroy)(void* style);
} fv_style_api;

#ifdef __cplusplus
} // extern "C"
#endif
