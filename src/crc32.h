#ifndef CRC32_H
#define CRC32_H
#include <stdint.h>
uint32_t crc32(const void *p, uint32_t n); /* same as zlib's */
#endif
