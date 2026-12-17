#ifndef SIMPLOGIC_WAVEFORM_H
#define SIMPLOGIC_WAVEFORM_H

/*
 * simplogic/simplogic_waveform.h — Zero-steady-state-allocation C23 fixed-capacity
 * ring buffer waveform recorder with single-bit signal probes and 1..16-bit bus decoding.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    SIMPLOGIC_WAVE_RADIX_BIN = 0,
    SIMPLOGIC_WAVE_RADIX_OCT = 1,
    SIMPLOGIC_WAVE_RADIX_HEX = 2,
} SimplogicWaveRadix;

typedef enum {
    SIMPLOGIC_PROBE_SIGNAL = 0, /* 1-bit pin / wire / node */
    SIMPLOGIC_PROBE_BUS    = 1, /* 1..16-bit grouped bus */
} SimplogicWaveProbeKind;

typedef enum {
    SIMPLOGIC_PROBE_SRC_CUSTOM    = 0, /* Values supplied directly */
    SIMPLOGIC_PROBE_SRC_NODE_OUT  = 1, /* Node output pin (or OUTPUT node input 0) */
    SIMPLOGIC_PROBE_SRC_NODE_IN   = 2, /* Node input pin */
    SIMPLOGIC_PROBE_SRC_WIRE      = 3, /* Wire signal */
    SIMPLOGIC_PROBE_SRC_BUS_NODES = 4, /* 1..16 node IDs + pin indices (LSB..MSB) */
} SimplogicWaveProbeSrcKind;

enum {
    SIMPLOGIC_WAVE_MAX_NAME       = 32,
    SIMPLOGIC_WAVE_MAX_BUS_BITS   = 16,
    SIMPLOGIC_WAVE_DEFAULT_CAP    = 2048,
    SIMPLOGIC_WAVE_DEFAULT_PROBES = 32,
};

typedef struct {
    int32_t                   id;
    char                      name[SIMPLOGIC_WAVE_MAX_NAME];
    SimplogicWaveProbeKind    kind;
    SimplogicWaveProbeSrcKind src_kind;
    uint8_t                   bit_width; /* 1..16 */
    uint8_t                   color_index;
    int32_t                   src_ids[SIMPLOGIC_WAVE_MAX_BUS_BITS];
    int32_t                   src_pins[SIMPLOGIC_WAVE_MAX_BUS_BITS];
    uint64_t                  first_valid_seq;
    uint64_t                  transition_count;
    uint16_t                  last_value;
    bool                      has_prev;
} SimplogicWaveProbe;

typedef struct SimplogicWaveform SimplogicWaveform;

/* Lifecycle */
SimplogicWaveform* simplogic_waveform_create(size_t capacity, size_t max_probes);
void               simplogic_waveform_destroy(SimplogicWaveform* wf);

/* Probe configuration (pre-allocates sample rows so simulation ticks perform 0 heap allocations) */
int32_t simplogic_waveform_add_signal_probe(
    SimplogicWaveform* wf, const char* name, SimplogicWaveProbeSrcKind src_kind, int32_t src_id, int32_t src_pin);
int32_t simplogic_waveform_add_bus_probe(
    SimplogicWaveform* wf, const char* name, uint8_t bit_width, const int32_t* node_ids, const int32_t* pin_indices);
bool simplogic_waveform_remove_probe(SimplogicWaveform* wf, int32_t probe_id);
bool simplogic_waveform_remove_probe_by_name(SimplogicWaveform* wf, const char* name);
void simplogic_waveform_clear_probes(SimplogicWaveform* wf);

/* Probe inspection */
size_t                    simplogic_waveform_probe_count(const SimplogicWaveform* wf);
size_t                    simplogic_waveform_probe_capacity(const SimplogicWaveform* wf);
const SimplogicWaveProbe* simplogic_waveform_probe_at(const SimplogicWaveform* wf, size_t index);
int32_t                   simplogic_waveform_find_probe_index(const SimplogicWaveform* wf, int32_t probe_id);
int32_t                   simplogic_waveform_find_probe_by_name(const SimplogicWaveform* wf, const char* name);

/* Capture control & zero-allocation tick recording */
void simplogic_waveform_clear_samples(SimplogicWaveform* wf);
void simplogic_waveform_reset(SimplogicWaveform* wf);
void simplogic_waveform_set_paused(SimplogicWaveform* wf, bool paused);
bool simplogic_waveform_is_paused(const SimplogicWaveform* wf);

bool simplogic_waveform_record_tick(SimplogicWaveform* wf, uint64_t tick, const uint16_t* values, size_t value_count);

bool simplogic_waveform_begin_tick(SimplogicWaveform* wf, uint64_t tick);
bool simplogic_waveform_stage_value(SimplogicWaveform* wf, size_t probe_idx, uint16_t value);
bool simplogic_waveform_commit_tick(SimplogicWaveform* wf);

/* Ring buffer indexing & cursor queries */
size_t   simplogic_waveform_capacity(const SimplogicWaveform* wf);
size_t   simplogic_waveform_sample_count(const SimplogicWaveform* wf);
uint64_t simplogic_waveform_total_recorded(const SimplogicWaveform* wf);
bool     simplogic_waveform_first_tick(const SimplogicWaveform* wf, uint64_t* out_tick);
bool     simplogic_waveform_last_tick(const SimplogicWaveform* wf, uint64_t* out_tick);
bool     simplogic_waveform_tick_at_index(const SimplogicWaveform* wf, size_t logical_idx, uint64_t* out_tick);
bool     simplogic_waveform_find_tick(const SimplogicWaveform* wf, uint64_t tick, size_t* out_logical_idx);
bool     simplogic_waveform_find_tick_le(const SimplogicWaveform* wf, uint64_t tick, size_t* out_logical_idx);
bool     simplogic_waveform_sample_at_index(const SimplogicWaveform* wf,
                                            size_t                   probe_idx,
                                            size_t                   logical_idx,
                                            uint16_t*                out_value);
bool     simplogic_waveform_sample_at_tick(const SimplogicWaveform* wf,
                                           size_t                   probe_idx,
                                           uint64_t                 tick,
                                           uint16_t*                out_value);

/* Radix & formatting */
void               simplogic_waveform_set_radix(SimplogicWaveform* wf, SimplogicWaveRadix radix);
SimplogicWaveRadix simplogic_waveform_radix(const SimplogicWaveform* wf);
const char*        simplogic_waveform_radix_name(SimplogicWaveRadix radix);
bool               simplogic_waveform_parse_radix(const char* name, SimplogicWaveRadix* out_radix);
size_t             simplogic_waveform_format_value(
    uint16_t value, uint8_t bit_width, SimplogicWaveRadix radix, char* out_buf, size_t out_cap);

/* Allocation instrumentation (verify 0 steady-state heap allocations during ticks) */
uint64_t simplogic_waveform_alloc_count(const SimplogicWaveform* wf);

#endif /* SIMPLOGIC_WAVEFORM_H */
