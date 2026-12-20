#ifndef LITHEOS_VIRTIO_INTERNAL_H
#define LITHEOS_VIRTIO_INTERNAL_H

#include <stdint.h>
#include <stddef.h>

struct virtq_desc {
    uint64_t address;
    uint32_t length;
    uint16_t flags;
    uint16_t next;
};
struct virtq_avail {
    uint16_t flags, index;
    uint16_t ring[8];
    uint16_t used_event;
};
struct virtq_used_element {
    uint32_t id, length;
};
struct virtq_used {
    uint16_t flags, index;
    struct virtq_used_element ring[8];
    uint16_t avail_event;
};
struct block_request {
    uint32_t type, reserved;
    uint64_t sector;
};

_Static_assert(sizeof(struct virtq_desc) == 16, "descriptor size");
_Static_assert(sizeof(struct virtq_used_element) == 8, "used entry size");
_Static_assert(sizeof(struct block_request) == 16, "request size");


_Static_assert(offsetof(struct virtq_avail, ring) == 4,
               "available ring offset");
_Static_assert(offsetof(struct virtq_used, ring) == 4,
               "used ring offset");

#endif
