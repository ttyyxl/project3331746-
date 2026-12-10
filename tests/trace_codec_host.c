/* Host fixture: validates the production codec, not RV64 device I/O. */
#include <stdio.h>
#include <stdint.h>
#include <kernel/trace_codec.h>

int main(void)
{
    uint8_t input[512];
    char output[685];
    for (unsigned sample = 0; sample < 32; ++sample) {
        for (unsigned i = 0; i < 512; ++i) {
            if (sample == 0)
                input[i] = 0;
            else if (sample == 1)
                input[i] = 255;
            else
                input[i] = (uint8_t)(sample * 29 + i * 17 + (i >> 3));
        }
        trace_encode_sector(input, output);
        printf("%08x %s\n", (unsigned)trace_sector_crc32(input), output);
    }
    return 0;
}
