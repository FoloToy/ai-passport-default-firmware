#include "install_layout.h"
#include <string.h>

static uint32_t u32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24; }
static void put32(uint8_t *p, uint32_t v)
{ for (unsigned i=0; i<4; i++) p[i] = v >> (8*i); }
static bool overlap(uint32_t a, uint32_t n, uint32_t b, uint32_t m)
{ return a < b+m && b < a+n; }
bool install_writable(uint32_t at,uint32_t size) {
    return at>=0x9000 && at<INSTALL_DATA_END && size && size<=INSTALL_DATA_END-at &&
           !overlap(at,size,PASSPORT_ID_START,PASSPORT_ID_END-PASSPORT_ID_START);
}
static void encode(uint8_t *out, const install_part_t *p)
{
    memset(out, 0, 32); out[0]=0xaa; out[1]=0x50;
    out[2]=p->type; out[3]=p->subtype;
    put32(out+4,p->target); put32(out+8,p->size);
    memcpy(out+12,p->label,strlen(p->label));
}

static bool valid_part_type(uint8_t type) {
    return type <= 1 || type >= 0x40;
}

static uint32_t find_slot(const install_part_t *placed, unsigned count, uint32_t size) {
    uint32_t target = 0x10000;
    for (;;) {
        uint32_t next = target;
        for (unsigned j = 0; j < count; j++) {
            const install_part_t *q = &placed[j];
            if (overlap(target, size, q->target, q->size)) {
                if (q->target + q->size > next) next = q->target + q->size;
            }
        }
        if (next == target) break;
        target = next;
        if (target > INSTALL_DATA_END) return 0;
    }
    return size <= INSTALL_DATA_END - target ? target : 0;
}

/* Finds the largest free 4KB-aligned gap in [0x10000..INSTALL_DATA_END] not overlapping placed[]. */
static void largest_free_gap(const install_part_t *placed, unsigned count, uint32_t *out_start, uint32_t *out_len) {
    uint32_t best_start = 0, best_len = 0;
    uint32_t cur = 0x10000;
    while (cur < INSTALL_DATA_END) {
        bool blocked = false;
        uint32_t next_block = INSTALL_DATA_END;
        for (unsigned j = 0; j < count; j++) {
            const install_part_t *q = &placed[j];
            if (q->target + q->size <= cur) continue;
            if (q->target <= cur) {
                cur = q->target + q->size;
                blocked = true;
                break;
            }
            if (q->target < next_block) next_block = q->target;
        }
        if (blocked) continue;
        uint32_t len = next_block - cur;
        if (len > best_len) { best_start = cur; best_len = len; }
        cur = next_block;
    }
    *out_start = best_start;
    *out_len = best_len;
}

static bool pack_layout(const install_part_t *all, unsigned count, unsigned main_idx,
                        uint32_t app_cap, uint32_t min_app_bytes, uint32_t total_size,
                        bool compact_all, bool trim_empty_tail, install_layout_t *plan)
{
    memset(plan, 0, sizeof(*plan));
    bool nvs = false, identity = false;
    uint32_t main_size = all[main_idx].size;
    if (main_size > app_cap) main_size = app_cap;
    if (main_size > INSTALL_APP_LIMIT) main_size = INSTALL_APP_LIMIT;
    if (min_app_bytes && main_size < min_app_bytes) return false;
    plan->app_size = main_size;

    install_part_t reloc[INSTALL_MAX_PARTS];
    unsigned reloc_count = 0;

    for (unsigned i = 0; i < count; i++) {
        install_part_t p = all[i];
        if (!strcmp(p.label, "recovery")) {
            if (p.type != 0 || p.subtype != 0x20) return false;
            continue;
        }
        if (!strcmp(p.label, "netcfg")) {
            if (p.type != 1 || p.subtype != 2) return false;
            continue;
        }
        if (i == main_idx) {
            p.subtype = 0;
            p.target = 0x10000;
            p.size = main_size;
            plan->parts[plan->count++] = p;
            continue;
        }
        if (p.type == 0) {
            if (!compact_all && p.subtype >= 0x10 && p.subtype <= 0x1f &&
                p.target + p.size <= INSTALL_DATA_END &&
                !overlap(p.target, p.size, 0x10000, main_size) &&
                !overlap(p.target, p.size, PASSPORT_ID_START, PASSPORT_ID_END - PASSPORT_ID_START)) {
                plan->parts[plan->count++] = p;
            }
            continue;
        }
        if (p.type == 1 && p.subtype == 2 && !strcmp(p.label, "nvs")) nvs = true;
        if (p.source == PASSPORT_ID_START && p.size == PASSPORT_ID_END - PASSPORT_ID_START && p.type == 1) {
            p.preserve = true; p.copy = false; identity = true;
            plan->parts[plan->count++] = p;
            continue;
        }
        if (!strcmp(p.label, "legacy_cardid")) return false;
        if (p.type == 1 && p.subtype == 0) p.copy = false;

        if (p.source < 0x10000) {
            if (p.target + p.size > 0x10000) return false;
            plan->parts[plan->count++] = p;
            continue;
        }

        bool collides = compact_all ||
                        p.target + p.size > INSTALL_DATA_END ||
                        overlap(p.target, p.size, 0x10000, main_size) ||
                        overlap(p.target, p.size, PASSPORT_ID_START, PASSPORT_ID_END - PASSPORT_ID_START);
        if (collides) {
            p.target = 0;
            reloc[reloc_count++] = p;
        } else {
            plan->parts[plan->count++] = p;
        }
    }

    if (!nvs || plan->count + reloc_count + 2 + (identity ? 0 : 1) >= INSTALL_MAX_PARTS) return false;
    if (!identity) {
        plan->parts[plan->count++] = (install_part_t){
            .target = PASSPORT_ID_START, .size = PASSPORT_ID_END - PASSPORT_ID_START,
            .type = 1, .subtype = 2, .label = "legacy_cardid", .preserve = true
        };
    }

    /* Sort relocated data partitions: data-bearing partitions first (largest-first),
       then empty (>= total_size) runtime partitions (largest-first), so empty runtime
       partitions are placed last and can safely yield a small fragmentation margin if needed. */
    for (unsigned i = 0; i < reloc_count; i++) {
        for (unsigned j = i + 1; j < reloc_count; j++) {
            bool i_empty = total_size > 0 && reloc[i].source >= total_size;
            bool j_empty = total_size > 0 && reloc[j].source >= total_size;
            bool swap = (i_empty && !j_empty) || (i_empty == j_empty && (trim_empty_tail && i_empty ? reloc[j].size < reloc[i].size : reloc[j].size > reloc[i].size));
            if (swap) {
                install_part_t tmp = reloc[i]; reloc[i] = reloc[j]; reloc[j] = tmp;
            }
        }
    }

    for (unsigned i = 0; i < reloc_count; i++) {
        install_part_t p = reloc[i];
        uint32_t target = find_slot(plan->parts, plan->count, p.size);
        if (!target && trim_empty_tail && total_size > 0 && p.source >= total_size &&
            p.type == 1 && (p.subtype == 0x82 || p.subtype == 0x83 || (p.subtype >= 0x40 && p.subtype <= 0x4f))) {
            /* Safe trim ONLY for 100% empty (post-EOF) runtime filesystem/cache partitions:
               must retain at least 50% of original size and at least 32 KiB. */
            uint32_t gap_start = 0, gap_len = 0;
            largest_free_gap(plan->parts, plan->count, &gap_start, &gap_len);
            gap_len &= ~0xfffu;
            uint32_t min_keep = p.size / 2;
            if (min_keep < 0x8000u) min_keep = 0x8000u;
            if (gap_start && gap_len >= min_keep && gap_len < p.size) {
                p.size = gap_len;
                p.copy = false;
                target = gap_start;
            }
        }
        if (!target) return false;
        p.target = target;
        plan->parts[plan->count++] = p;
    }

    /* Final defensive invariant verification: zero overlaps & strict write bounds. */
    for (unsigned i = 0; i < plan->count; i++) {
        const install_part_t *a = &plan->parts[i];
        if (!a->preserve && !install_writable(a->target, a->size)) return false;
        for (unsigned j = i + 1; j < plan->count; j++) {
            const install_part_t *b = &plan->parts[j];
            if (overlap(a->target, a->size, b->target, b->size)) return false;
        }
    }

    memset(plan->table, 0xff, sizeof(plan->table));
    for (unsigned i = 0; i < plan->count; i++) encode(plan->table + i * 32, &plan->parts[i]);
    const install_part_t net = {.target = 0x6bc000, .size = 0x4000, .type = 1, .subtype = 2, .label = "netcfg"};
    const install_part_t rec = {.target = 0x6c0000, .size = 0x140000, .type = 0, .subtype = 0x20, .label = "recovery"};
    encode(plan->table + plan->count * 32, &net);
    encode(plan->table + (plan->count + 1) * 32, &rec);
    plan->table[(plan->count + 2) * 32] = 0xeb;
    plan->table[(plan->count + 2) * 32 + 1] = 0xeb;
    return true;
}

bool install_layout_build_for_app(const uint8_t *table, uint32_t app_offset, uint32_t app_bytes,
                                  uint32_t total_size, install_layout_t *plan)
{
    memset(plan, 0, sizeof(*plan));
    if (app_offset < 0x10000 || (app_offset % 0x10000u) != 0) return false;
    if (app_bytes > INSTALL_APP_LIMIT) return false;

    install_part_t all[INSTALL_MAX_PARTS];
    unsigned count = 0;
    int main_idx = -1;

    for (unsigned at = 0; at < INSTALL_TABLE_SIZE; at += 32) {
        const uint8_t *e = table + at;
        if (e[0] == 0xeb && e[1] == 0xeb) break;
        if (e[0] != 0xaa || e[1] != 0x50 || count == INSTALL_MAX_PARTS) return false;
        install_part_t p = {.source = u32(e + 4), .target = u32(e + 4), .size = u32(e + 8),
                            .type = e[2], .subtype = e[3], .copy = true};
        memcpy(p.label, e + 12, 16); p.label[16] = 0;
        if (!p.label[0] || !memchr(e + 12, 0, 16) || u32(e + 28) != 0 ||
            !valid_part_type(p.type) || p.source < 0x9000 || p.source >= 0x800000 ||
            !p.size || p.size > 0x800000 - p.source || p.source % 0x1000 || p.size % 0x1000 ||
            (p.type == 0 && p.source % 0x10000)) return false;
        for (unsigned i = 0; i < count; i++) {
            if (!strcmp(p.label, all[i].label) ||
                overlap(p.source, p.size, all[i].source, all[i].size)) return false;
        }
        if (p.type == 0 && p.source == app_offset && (p.subtype == 0 || (p.subtype >= 0x10 && p.subtype <= 0x1f))) {
            main_idx = (int)count;
        }
        all[count++] = p;
    }
    if (main_idx < 0) return false;

    if (pack_layout(all, count, (unsigned)main_idx, INSTALL_APP_LIMIT, app_bytes, total_size, false, false, plan)) return true;
    if (pack_layout(all, count, (unsigned)main_idx, INSTALL_APP_LIMIT, app_bytes, total_size, true, false, plan)) return true;
    if (app_bytes > 0) {
        uint32_t shrunk = (app_bytes + 0xfffu) & ~0xfffu;
        if (shrunk <= INSTALL_APP_LIMIT &&
            pack_layout(all, count, (unsigned)main_idx, shrunk, app_bytes, total_size, true, false, plan)) return true;
    }
    if (total_size > 0) {
        uint32_t cap = app_bytes > 0 ? ((app_bytes + 0xfffu) & ~0xfffu) : INSTALL_APP_LIMIT;
        if (cap > INSTALL_APP_LIMIT) cap = INSTALL_APP_LIMIT;
        if (pack_layout(all, count, (unsigned)main_idx, cap, app_bytes, total_size, true, true, plan)) return true;
    }
    return false;
}

bool install_layout_build(const uint8_t *table, install_layout_t *plan)
{
    return install_layout_build_for_app(table, 0x10000u, 0, 0, plan);
}

/* Self-updates only support the current layout. The verified merged image
 * can contain recovery and empty data banks; none are installation targets. */
bool install_default_app_plan(install_layout_t *plan,const uint8_t *incoming,const uint8_t *current,uint32_t bytes){
    if(memcmp(incoming,current,INSTALL_TABLE_SIZE) || !bytes || plan->app_size!=0x300000 || bytes>plan->app_size)return false;
    for(unsigned i=0;i<plan->count;i++){
        install_part_t p=plan->parts[i];
        if(p.type==0 && p.subtype==0 && p.target==0x10000 && p.source==p.target && p.copy && !p.preserve){
            plan->parts[0]=p;plan->count=1;return true;
        }
    }
    return false;
}
