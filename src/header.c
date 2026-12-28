/* Marks the image as one the bootloader may start. */
#include "image.h"

extern const char _image_size[];
__attribute__((section(".header"), used))
static const image_header_t header = {IMAGE_MAGIC, _image_size};
