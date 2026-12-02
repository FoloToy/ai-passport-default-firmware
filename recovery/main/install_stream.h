#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
/* Walk the ESP image headers without buffering its segments (merged packages
 * may have unrelated data after the application). Offset is relative to app. */
typedef struct {
    uint32_t offset, next_header, size;
    uint8_t header[24], have, segments, seen, checksum;
    bool valid_header, appended, complete;
} install_stream_t;
bool install_stream_feed(install_stream_t *s,const uint8_t *bytes,size_t count,uint32_t limit);
