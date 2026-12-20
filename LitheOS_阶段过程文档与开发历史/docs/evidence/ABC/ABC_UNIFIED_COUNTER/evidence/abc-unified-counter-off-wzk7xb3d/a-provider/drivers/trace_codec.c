#include <kernel/trace_codec.h>

void trace_encode_sector(const uint8_t *data, char *out)
{
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned written = 0;
    for (unsigned i = 0; i < 512; i += 3) {
        unsigned remaining = 512 - i;
        uint32_t word = (uint32_t)data[i] << 16;
        if (remaining > 1)
            word |= (uint32_t)data[i + 1] << 8;
        if (remaining > 2)
            word |= data[i + 2];
        out[written++] = alphabet[(word >> 18) & 63];
        out[written++] = alphabet[(word >> 12) & 63];
        out[written++] = remaining > 1 ? alphabet[(word >> 6) & 63] : '=';
        out[written++] = remaining > 2 ? alphabet[word & 63] : '=';
    }
    out[written] = 0;
}

uint32_t trace_sector_crc32(const uint8_t *data)
{
    uint32_t crc = 0xffffffffU;
    for (unsigned i = 0; i < 512; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
    }
    return crc ^ 0xffffffffU;
}
