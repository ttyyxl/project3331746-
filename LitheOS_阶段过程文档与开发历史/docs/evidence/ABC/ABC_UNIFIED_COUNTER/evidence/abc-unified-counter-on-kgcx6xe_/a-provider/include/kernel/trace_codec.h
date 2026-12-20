#ifndef LITHEOS_TRACE_CODEC_H
#define LITHEOS_TRACE_CODEC_H
#include <stdint.h>

/* Exactly 512 input bytes; output requires 685 bytes including NUL. */
void trace_encode_sector(const uint8_t *data, char *out);
uint32_t trace_sector_crc32(const uint8_t *data);
#endif
