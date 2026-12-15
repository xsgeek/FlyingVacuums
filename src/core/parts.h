// The sprites a style draws with, defined once. Portable C ABI, no OS headers.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A sprite is baked once into the atlas from vector art the platform finds by name (on Windows, an RCDATA
// resource). view_box is the art's own coordinate rectangle (x, y, width, height); instances map it to the screen.
typedef struct fv_sprite_def {
    const char* resource;
    float view_box[4];
} fv_sprite_def;

#ifdef __cplusplus
} // extern "C"
#endif
