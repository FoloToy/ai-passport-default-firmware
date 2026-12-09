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
bool install_writable_vaulted(uint32_t at,uint32_t size) {
    return at>=0x9000 && at<INSTALL_DATA_END && size && size<=INSTALL_DATA_END-at;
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
                        bool compact_all, bool trim_empty_tail, bool allow_vault, install_layout_t *plan)
{
    memset(plan, 0, sizeof(*plan));
    plan->vault_identity = allow_vault;
    bool nvs = false, identity = false;
    uint32_t hard_cap = allow_vault ? INSTALL_APP_LIMIT : INSTALL_DIRECT_APP_LIMIT;
    uint32_t main_size = all[main_idx].size;
    if (main_size > app_cap) main_size = app_cap;
    if (main_size > hard_cap) main_size = hard_cap;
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
                (allow_vault || !overlap(p.target, p.size, PASSPORT_ID_START, PASSPORT_ID_END - PASSPORT_ID_START))) {
                plan->parts[plan->count++] = p;
            }
            continue;
        }
        if (p.type == 1 && p.subtype == 2 && !strcmp(p.label, "nvs")) nvs = true;
        if (p.source == PASSPORT_ID_START && p.size == PASSPORT_ID_END - PASSPORT_ID_START && p.type == 1) {
            if (!allow_vault) {
                p.preserve = true; p.copy = false; identity = true;
                plan->parts[plan->count++] = p;
                continue;
            }
            if (!strcmp(p.label, "legacy_cardid")) continue;
            p.copy = false;
            p.target = 0;
            reloc[reloc_count++] = p;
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
                        (!allow_vault && overlap(p.target, p.size, PASSPORT_ID_START, PASSPORT_ID_END - PASSPORT_ID_START));
        if (collides) {
            p.target = 0;
            reloc[reloc_count++] = p;
        } else {
            plan->parts[plan->count++] = p;
        }
    }

    unsigned extra = 2 + (!allow_vault && !identity ? 1 : 0);
    if (!nvs || plan->count + reloc_count + extra >= INSTALL_MAX_PARTS) return false;
    if (!allow_vault && !identity) {
        plan->parts[plan->count++] = (install_part_t){
            .target = PASSPORT_ID_START, .size = PASSPORT_ID_END - PASSPORT_ID_START,
            .type = 1, .subtype = 2, .label = "legacy_cardid", .preserve = true
        };
    }

    /* Sort relocated data partitions: data-bearing partitions first (largest-first),
       then empty (>= total_size) runtime partitions, so empty runtime partitions
       are placed last and can safely yield a fragmentation margin if needed. */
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
        bool empty_runtime = trim_empty_tail && total_size > 0 && p.source >= total_size &&
                             ((p.type == 1 && (p.subtype == 0x82 || p.subtype == 0x83 || (p.subtype >= 0x40 && p.subtype <= 0x4f))) ||
                              p.type >= 0x40);
        if (!target && empty_runtime) {
            /* Safe trim ONLY for 100% empty (post-EOF) runtime/custom data partitions:
               keep as much contiguous 4KB-aligned space as fits (>= 32 KiB). */
            uint32_t gap_start = 0, gap_len = 0;
            largest_free_gap(plan->parts, plan->count, &gap_start, &gap_len);
            gap_len &= ~0xfffu;
            uint32_t min_keep = p.size / 4;
            if (min_keep > 0x10000u) min_keep = 0x10000u;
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
        bool ok = allow_vault ? install_writable_vaulted(a->target, a->size)
                              : install_writable(a->target, a->size);
        if (!a->preserve && !ok) return false;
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
            !valid_part_type(p.type) || p.source < 0x9000 || p.source >= 0x1000000 ||
            !p.size || p.size > 0x1000000 - p.source || p.source % 0x1000 || p.size % 0x1000 ||
            (p.type == 0 && p.source % 0x10000)) return false;
        /* Drop 16MB-table trailing empty partitions located completely past 8MB flash & EOF. */
        if (p.source >= 0x800000 || p.size > 0x800000 - p.source) {
            if (p.type != 0 && total_size > 0 && p.source >= total_size) continue;
            return false;
        }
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

    uint32_t shrunk = app_bytes > 0 ? ((app_bytes + 0xfffu) & ~0xfffu) : 0;

    /* Stages 1-4: keep legacy_cardid in-place at 0x356000 whenever app <= 3.27 MiB. */
    if (app_bytes <= INSTALL_DIRECT_APP_LIMIT) {
        if (pack_layout(all, count, (unsigned)main_idx, INSTALL_DIRECT_APP_LIMIT, app_bytes, total_size, false, false, false, plan)) return true;
        if (pack_layout(all, count, (unsigned)main_idx, INSTALL_DIRECT_APP_LIMIT, app_bytes, total_size, true, false, false, plan)) return true;
        if (shrunk > 0 && shrunk <= INSTALL_DIRECT_APP_LIMIT &&
            pack_layout(all, count, (unsigned)main_idx, shrunk, app_bytes, total_size, true, false, false, plan)) return true;
        if (total_size > 0) {
            uint32_t cap = shrunk > 0 && shrunk < INSTALL_DIRECT_APP_LIMIT ? shrunk : INSTALL_DIRECT_APP_LIMIT;
            if (pack_layout(all, count, (unsigned)main_idx, cap, app_bytes, total_size, true, true, false, plan)) return true;
        }
    }

    /* Stages 5-6: vault legacy_cardid into 0x6b4000..0x6b7fff and allow single apps up to 6.64 MiB. */
    if (pack_layout(all, count, (unsigned)main_idx, INSTALL_APP_LIMIT, app_bytes, total_size, true, false, true, plan)) return true;
    if (shrunk > 0 && shrunk <= INSTALL_APP_LIMIT &&
        pack_layout(all, count, (unsigned)main_idx, shrunk, app_bytes, total_size, true, false, true, plan)) return true;
    if (total_size > 0) {
        uint32_t cap = shrunk > 0 && shrunk < INSTALL_APP_LIMIT ? shrunk : INSTALL_APP_LIMIT;
        if (pack_layout(all, count, (unsigned)main_idx, cap, app_bytes, total_size, true, true, true, plan)) return true;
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
