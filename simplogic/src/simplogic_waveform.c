#include <simplogic/simplogic_waveform.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct SimplogicWaveform {
    size_t              capacity;
    size_t              probe_cap;
    size_t              probe_count;
    size_t              write_pos;
    size_t              count;
    uint64_t            total_recorded;
    int32_t             next_probe_id;
    uint8_t             next_color;
    bool                paused;
    bool                monotonic;
    SimplogicWaveRadix  radix;
    SimplogicWaveProbe* probes;
    uint64_t*           ticks;
    uint16_t*           samples;        /* [probe_cap * capacity] */
    uint16_t*           scratch_values; /* [probe_cap] */
    uint64_t            staged_tick;
    bool                staging;
    uint64_t            alloc_count;
};

static uint16_t mask_for_width(uint8_t bit_width) {
    if (bit_width == 0u)
        return 0u;
    if (bit_width >= 16u)
        return 0xFFFFu;
    return (uint16_t)((1u << bit_width) - 1u);
}

static size_t logical_to_slot(const SimplogicWaveform* wf, size_t logical_idx) {
    size_t start = (wf->count < wf->capacity) ? 0u : wf->write_pos;
    return (start + logical_idx) % wf->capacity;
}

static bool grow_probe_capacity(SimplogicWaveform* wf, size_t need) {
    if (need <= wf->probe_cap)
        return true;
    size_t new_cap = wf->probe_cap ? wf->probe_cap : SIMPLOGIC_WAVE_DEFAULT_PROBES;
    while (new_cap < need) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = need;
            break;
        }
        new_cap *= 2u;
    }
    if (wf->capacity > 0u && new_cap > SIZE_MAX / wf->capacity)
        return false;

    SimplogicWaveProbe* new_probes = realloc(wf->probes, new_cap * sizeof(SimplogicWaveProbe));
    if (!new_probes)
        return false;
    wf->probes = new_probes;
    wf->alloc_count++;

    uint16_t* new_samples = realloc(wf->samples, new_cap * wf->capacity * sizeof(uint16_t));
    if (!new_samples)
        return false;
    wf->samples = new_samples;
    wf->alloc_count++;

    uint16_t* new_scratch = realloc(wf->scratch_values, new_cap * sizeof(uint16_t));
    if (!new_scratch)
        return false;
    wf->scratch_values = new_scratch;
    wf->alloc_count++;

    size_t added = new_cap - wf->probe_cap;
    memset(wf->probes + wf->probe_cap, 0, added * sizeof(SimplogicWaveProbe));
    memset(wf->samples + wf->probe_cap * wf->capacity, 0, added * wf->capacity * sizeof(uint16_t));
    memset(wf->scratch_values + wf->probe_cap, 0, added * sizeof(uint16_t));
    wf->probe_cap = new_cap;
    return true;
}

SimplogicWaveform* simplogic_waveform_create(size_t capacity, size_t max_probes) {
    size_t cap  = capacity > 0u ? capacity : SIMPLOGIC_WAVE_DEFAULT_CAP;
    size_t pcap = max_probes > 0u ? max_probes : SIMPLOGIC_WAVE_DEFAULT_PROBES;
    if (pcap > SIZE_MAX / cap)
        return nullptr;

    SimplogicWaveform* wf = calloc(1u, sizeof(*wf));
    if (!wf)
        return nullptr;

    wf->probes         = calloc(pcap, sizeof(SimplogicWaveProbe));
    wf->ticks          = calloc(cap, sizeof(uint64_t));
    wf->samples        = calloc(pcap * cap, sizeof(uint16_t));
    wf->scratch_values = calloc(pcap, sizeof(uint16_t));
    if (!wf->probes || !wf->ticks || !wf->samples || !wf->scratch_values) {
        simplogic_waveform_destroy(wf);
        return nullptr;
    }

    wf->capacity      = cap;
    wf->probe_cap     = pcap;
    wf->next_probe_id = 1;
    wf->monotonic     = true;
    wf->radix         = SIMPLOGIC_WAVE_RADIX_HEX;
    wf->alloc_count   = 5u;
    return wf;
}

void simplogic_waveform_destroy(SimplogicWaveform* wf) {
    if (!wf)
        return;
    free(wf->probes);
    free(wf->ticks);
    free(wf->samples);
    free(wf->scratch_values);
    free(wf);
}

int32_t simplogic_waveform_add_signal_probe(
    SimplogicWaveform* wf, const char* name, SimplogicWaveProbeSrcKind src_kind, int32_t src_id, int32_t src_pin) {
    if (!wf)
        return -1;
    if (!grow_probe_capacity(wf, wf->probe_count + 1u))
        return -1;

    size_t              idx = wf->probe_count++;
    SimplogicWaveProbe* p   = &wf->probes[idx];
    memset(p, 0, sizeof(*p));
    p->id              = wf->next_probe_id++;
    p->kind            = SIMPLOGIC_PROBE_SIGNAL;
    p->src_kind        = src_kind;
    p->bit_width       = 1u;
    p->color_index     = wf->next_color++;
    p->src_ids[0]      = src_id;
    p->src_pins[0]     = src_pin;
    p->first_valid_seq = wf->total_recorded;
    if (name && *name) {
        snprintf(p->name, sizeof(p->name), "%.31s", name);
    } else {
        snprintf(p->name, sizeof(p->name), "SIG%d", p->id);
    }
    memset(wf->samples + idx * wf->capacity, 0, wf->capacity * sizeof(uint16_t));
    return p->id;
}

int32_t simplogic_waveform_add_bus_probe(
    SimplogicWaveform* wf, const char* name, uint8_t bit_width, const int32_t* node_ids, const int32_t* pin_indices) {
    if (!wf || bit_width < 1u || bit_width > SIMPLOGIC_WAVE_MAX_BUS_BITS)
        return -1;
    if (!grow_probe_capacity(wf, wf->probe_count + 1u))
        return -1;

    size_t              idx = wf->probe_count++;
    SimplogicWaveProbe* p   = &wf->probes[idx];
    memset(p, 0, sizeof(*p));
    p->id              = wf->next_probe_id++;
    p->kind            = SIMPLOGIC_PROBE_BUS;
    p->src_kind        = node_ids ? SIMPLOGIC_PROBE_SRC_BUS_NODES : SIMPLOGIC_PROBE_SRC_CUSTOM;
    p->bit_width       = bit_width;
    p->color_index     = wf->next_color++;
    p->first_valid_seq = wf->total_recorded;
    for (uint8_t b = 0; b < bit_width; ++b) {
        p->src_ids[b]  = node_ids ? node_ids[b] : -1;
        p->src_pins[b] = pin_indices ? pin_indices[b] : 0;
    }
    if (name && *name) {
        snprintf(p->name, sizeof(p->name), "%.31s", name);
    } else {
        snprintf(p->name, sizeof(p->name), "BUS%d", p->id);
    }
    memset(wf->samples + idx * wf->capacity, 0, wf->capacity * sizeof(uint16_t));
    return p->id;
}

bool simplogic_waveform_remove_probe(SimplogicWaveform* wf, int32_t probe_id) {
    if (!wf)
        return false;
    int32_t idx_i = simplogic_waveform_find_probe_index(wf, probe_id);
    if (idx_i < 0)
        return false;
    size_t idx = (size_t)idx_i;
    if (idx + 1u < wf->probe_count) {
        size_t tail = wf->probe_count - idx - 1u;
        memmove(&wf->probes[idx], &wf->probes[idx + 1u], tail * sizeof(SimplogicWaveProbe));
        memmove(wf->samples + idx * wf->capacity,
                wf->samples + (idx + 1u) * wf->capacity,
                tail * wf->capacity * sizeof(uint16_t));
    }
    wf->probe_count--;
    memset(&wf->probes[wf->probe_count], 0, sizeof(SimplogicWaveProbe));
    memset(wf->samples + wf->probe_count * wf->capacity, 0, wf->capacity * sizeof(uint16_t));
    return true;
}

bool simplogic_waveform_remove_probe_by_name(SimplogicWaveform* wf, const char* name) {
    if (!wf || !name)
        return false;
    int32_t idx = simplogic_waveform_find_probe_by_name(wf, name);
    if (idx < 0)
        return false;
    return simplogic_waveform_remove_probe(wf, wf->probes[idx].id);
}

void simplogic_waveform_clear_probes(SimplogicWaveform* wf) {
    if (!wf)
        return;
    wf->probe_count = 0u;
    wf->next_color  = 0u;
    wf->staging     = false;
    simplogic_waveform_clear_samples(wf);
}

size_t simplogic_waveform_probe_count(const SimplogicWaveform* wf) {
    return wf ? wf->probe_count : 0u;
}

size_t simplogic_waveform_probe_capacity(const SimplogicWaveform* wf) {
    return wf ? wf->probe_cap : 0u;
}

const SimplogicWaveProbe* simplogic_waveform_probe_at(const SimplogicWaveform* wf, size_t index) {
    if (!wf || index >= wf->probe_count)
        return nullptr;
    return &wf->probes[index];
}

int32_t simplogic_waveform_find_probe_index(const SimplogicWaveform* wf, int32_t probe_id) {
    if (!wf)
        return -1;
    for (size_t i = 0; i < wf->probe_count; ++i) {
        if (wf->probes[i].id == probe_id)
            return (int32_t)i;
    }
    return -1;
}

int32_t simplogic_waveform_find_probe_by_name(const SimplogicWaveform* wf, const char* name) {
    if (!wf || !name)
        return -1;
    for (size_t i = 0; i < wf->probe_count; ++i) {
        if (strcmp(wf->probes[i].name, name) == 0)
            return (int32_t)i;
    }
    return -1;
}

void simplogic_waveform_clear_samples(SimplogicWaveform* wf) {
    if (!wf)
        return;
    wf->write_pos      = 0u;
    wf->count          = 0u;
    wf->total_recorded = 0u;
    wf->monotonic      = true;
    wf->staging        = false;
    for (size_t i = 0; i < wf->probe_count; ++i) {
        wf->probes[i].first_valid_seq  = 0u;
        wf->probes[i].transition_count = 0u;
        wf->probes[i].last_value       = 0u;
        wf->probes[i].has_prev         = false;
    }
}

void simplogic_waveform_reset(SimplogicWaveform* wf) {
    if (!wf)
        return;
    simplogic_waveform_clear_probes(wf);
    wf->paused        = false;
    wf->next_probe_id = 1;
}

void simplogic_waveform_set_paused(SimplogicWaveform* wf, bool paused) {
    if (!wf)
        return;
    wf->paused = paused;
    if (paused)
        wf->staging = false;
}

bool simplogic_waveform_is_paused(const SimplogicWaveform* wf) {
    return wf ? wf->paused : false;
}

static bool commit_values_internal(SimplogicWaveform* wf, uint64_t tick, const uint16_t* values, size_t value_count) {
    if (!wf || wf->paused || wf->capacity == 0u)
        return false;

    bool   overwrite_last = false;
    size_t slot           = wf->write_pos;
    if (wf->count > 0u) {
        size_t   last_slot = (wf->write_pos + wf->capacity - 1u) % wf->capacity;
        uint64_t last_tick = wf->ticks[last_slot];
        if (tick == last_tick) {
            overwrite_last = true;
            slot           = last_slot;
        } else if (tick < last_tick) {
            wf->monotonic = false;
        }
    }

    wf->ticks[slot]  = tick;
    uint64_t cur_seq = overwrite_last ? (wf->total_recorded > 0u ? wf->total_recorded - 1u : 0u) : wf->total_recorded;

    for (size_t p = 0; p < wf->probe_count; ++p) {
        SimplogicWaveProbe* pr   = &wf->probes[p];
        uint16_t            raw  = (values && p < value_count) ? values[p] : 0u;
        uint16_t            val  = (uint16_t)(raw & mask_for_width(pr->bit_width));
        uint16_t*           row  = wf->samples + p * wf->capacity;
        uint16_t            prev = pr->last_value;

        if (overwrite_last) {
            if (pr->first_valid_seq > cur_seq)
                pr->first_valid_seq = cur_seq;
        } else if (pr->has_prev && prev != val) {
            pr->transition_count++;
        }

        row[slot]      = val;
        pr->last_value = val;
        pr->has_prev   = true;
    }

    if (!overwrite_last) {
        wf->write_pos = (wf->write_pos + 1u) % wf->capacity;
        if (wf->count < wf->capacity)
            wf->count++;
        wf->total_recorded++;
    }
    return true;
}

bool simplogic_waveform_record_tick(SimplogicWaveform* wf, uint64_t tick, const uint16_t* values, size_t value_count) {
    if (!wf)
        return false;
    wf->staging = false;
    return commit_values_internal(wf, tick, values, value_count);
}

bool simplogic_waveform_begin_tick(SimplogicWaveform* wf, uint64_t tick) {
    if (!wf || wf->paused)
        return false;
    if (wf->probe_count > 0u) {
        memset(wf->scratch_values, 0, wf->probe_count * sizeof(uint16_t));
    }
    wf->staged_tick = tick;
    wf->staging     = true;
    return true;
}

bool simplogic_waveform_stage_value(SimplogicWaveform* wf, size_t probe_idx, uint16_t value) {
    if (!wf || !wf->staging || probe_idx >= wf->probe_count)
        return false;
    wf->scratch_values[probe_idx] = (uint16_t)(value & mask_for_width(wf->probes[probe_idx].bit_width));
    return true;
}

bool simplogic_waveform_commit_tick(SimplogicWaveform* wf) {
    if (!wf || !wf->staging)
        return false;
    wf->staging = false;
    return commit_values_internal(wf, wf->staged_tick, wf->scratch_values, wf->probe_count);
}

size_t simplogic_waveform_capacity(const SimplogicWaveform* wf) {
    return wf ? wf->capacity : 0u;
}

size_t simplogic_waveform_sample_count(const SimplogicWaveform* wf) {
    return wf ? wf->count : 0u;
}

uint64_t simplogic_waveform_total_recorded(const SimplogicWaveform* wf) {
    return wf ? wf->total_recorded : 0u;
}

bool simplogic_waveform_first_tick(const SimplogicWaveform* wf, uint64_t* out_tick) {
    if (!wf || wf->count == 0u)
        return false;
    if (out_tick)
        *out_tick = wf->ticks[logical_to_slot(wf, 0u)];
    return true;
}

bool simplogic_waveform_last_tick(const SimplogicWaveform* wf, uint64_t* out_tick) {
    if (!wf || wf->count == 0u)
        return false;
    if (out_tick)
        *out_tick = wf->ticks[logical_to_slot(wf, wf->count - 1u)];
    return true;
}

bool simplogic_waveform_tick_at_index(const SimplogicWaveform* wf, size_t logical_idx, uint64_t* out_tick) {
    if (!wf || logical_idx >= wf->count)
        return false;
    if (out_tick)
        *out_tick = wf->ticks[logical_to_slot(wf, logical_idx)];
    return true;
}

bool simplogic_waveform_find_tick(const SimplogicWaveform* wf, uint64_t tick, size_t* out_logical_idx) {
    if (!wf || wf->count == 0u)
        return false;
    if (wf->monotonic) {
        size_t lo = 0u;
        size_t hi = wf->count;
        while (lo < hi) {
            size_t   mid = lo + (hi - lo) / 2u;
            uint64_t t   = wf->ticks[logical_to_slot(wf, mid)];
            if (t < tick) {
                lo = mid + 1u;
            } else {
                hi = mid;
            }
        }
        if (lo < wf->count && wf->ticks[logical_to_slot(wf, lo)] == tick) {
            if (out_logical_idx)
                *out_logical_idx = lo;
            return true;
        }
        return false;
    }
    for (size_t i = wf->count; i > 0u; --i) {
        size_t idx = i - 1u;
        if (wf->ticks[logical_to_slot(wf, idx)] == tick) {
            if (out_logical_idx)
                *out_logical_idx = idx;
            return true;
        }
    }
    return false;
}

bool simplogic_waveform_find_tick_le(const SimplogicWaveform* wf, uint64_t tick, size_t* out_logical_idx) {
    if (!wf || wf->count == 0u)
        return false;
    if (wf->monotonic) {
        if (tick < wf->ticks[logical_to_slot(wf, 0u)])
            return false;
        size_t lo = 0u;
        size_t hi = wf->count;
        while (lo < hi) {
            size_t   mid = lo + (hi - lo) / 2u;
            uint64_t t   = wf->ticks[logical_to_slot(wf, mid)];
            if (t <= tick) {
                lo = mid + 1u;
            } else {
                hi = mid;
            }
        }
        if (lo == 0u)
            return false;
        if (out_logical_idx)
            *out_logical_idx = lo - 1u;
        return true;
    }
    bool     found    = false;
    size_t   best_idx = 0u;
    uint64_t best_t   = 0u;
    for (size_t i = 0u; i < wf->count; ++i) {
        uint64_t t = wf->ticks[logical_to_slot(wf, i)];
        if (t <= tick && (!found || t >= best_t)) {
            found    = true;
            best_t   = t;
            best_idx = i;
        }
    }
    if (found && out_logical_idx)
        *out_logical_idx = best_idx;
    return found;
}

bool simplogic_waveform_sample_at_index(const SimplogicWaveform* wf,
                                        size_t                   probe_idx,
                                        size_t                   logical_idx,
                                        uint16_t*                out_value) {
    if (!wf || probe_idx >= wf->probe_count || logical_idx >= wf->count)
        return false;
    uint64_t base_seq = wf->total_recorded - (uint64_t)wf->count;
    uint64_t seq      = base_seq + (uint64_t)logical_idx;
    if (seq < wf->probes[probe_idx].first_valid_seq)
        return false;
    size_t slot = logical_to_slot(wf, logical_idx);
    if (out_value)
        *out_value = wf->samples[probe_idx * wf->capacity + slot];
    return true;
}

bool simplogic_waveform_sample_at_tick(const SimplogicWaveform* wf,
                                       size_t                   probe_idx,
                                       uint64_t                 tick,
                                       uint16_t*                out_value) {
    size_t idx = 0u;
    if (!simplogic_waveform_find_tick(wf, tick, &idx))
        return false;
    return simplogic_waveform_sample_at_index(wf, probe_idx, idx, out_value);
}

void simplogic_waveform_set_radix(SimplogicWaveform* wf, SimplogicWaveRadix radix) {
    if (!wf)
        return;
    if (radix == SIMPLOGIC_WAVE_RADIX_BIN || radix == SIMPLOGIC_WAVE_RADIX_OCT || radix == SIMPLOGIC_WAVE_RADIX_HEX) {
        wf->radix = radix;
    }
}

SimplogicWaveRadix simplogic_waveform_radix(const SimplogicWaveform* wf) {
    return wf ? wf->radix : SIMPLOGIC_WAVE_RADIX_HEX;
}

const char* simplogic_waveform_radix_name(SimplogicWaveRadix radix) {
    switch (radix) {
    case SIMPLOGIC_WAVE_RADIX_BIN:
        return "BIN";
    case SIMPLOGIC_WAVE_RADIX_OCT:
        return "OCT";
    case SIMPLOGIC_WAVE_RADIX_HEX:
        return "HEX";
    }
    return "HEX";
}

bool simplogic_waveform_parse_radix(const char* name, SimplogicWaveRadix* out_radix) {
    if (!name || !out_radix)
        return false;
    if (strcmp(name, "BIN") == 0 || strcmp(name, "bin") == 0) {
        *out_radix = SIMPLOGIC_WAVE_RADIX_BIN;
        return true;
    }
    if (strcmp(name, "OCT") == 0 || strcmp(name, "oct") == 0) {
        *out_radix = SIMPLOGIC_WAVE_RADIX_OCT;
        return true;
    }
    if (strcmp(name, "HEX") == 0 || strcmp(name, "hex") == 0) {
        *out_radix = SIMPLOGIC_WAVE_RADIX_HEX;
        return true;
    }
    return false;
}

size_t simplogic_waveform_format_value(
    uint16_t value, uint8_t bit_width, SimplogicWaveRadix radix, char* out_buf, size_t out_cap) {
    if (!out_buf || out_cap == 0u)
        return 0u;
    uint8_t width = bit_width;
    if (width < 1u)
        width = 1u;
    if (width > SIMPLOGIC_WAVE_MAX_BUS_BITS)
        width = SIMPLOGIC_WAVE_MAX_BUS_BITS;

    uint32_t masked = (uint32_t)(value & mask_for_width(width));
    if (radix == SIMPLOGIC_WAVE_RADIX_BIN) {
        size_t need = (size_t)width;
        size_t lim  = (need < out_cap - 1u) ? need : (out_cap - 1u);
        for (size_t i = 0u; i < lim; ++i) {
            out_buf[i] = ((masked >> (width - 1u - i)) & 1u) ? '1' : '0';
        }
        out_buf[lim] = '\0';
        return lim;
    }
    if (radix == SIMPLOGIC_WAVE_RADIX_OCT) {
        int digits = (int)((width + 2u) / 3u);
        int n      = snprintf(out_buf, out_cap, "%0*o", digits, (unsigned)masked);
        return (n > 0) ? ((size_t)n < out_cap ? (size_t)n : out_cap - 1u) : 0u;
    }
    int digits = (int)((width + 3u) / 4u);
    int n      = snprintf(out_buf, out_cap, "%0*X", digits, (unsigned)masked);
    return (n > 0) ? ((size_t)n < out_cap ? (size_t)n : out_cap - 1u) : 0u;
}

uint64_t simplogic_waveform_alloc_count(const SimplogicWaveform* wf) {
    return wf ? wf->alloc_count : 0u;
}
