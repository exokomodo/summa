#include <komodo/km_cartridge.h>
#include <simplogic/simplogic_kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/dron/dron.h>

typedef enum {
    SIM_GATE_INPUT = 0,
    SIM_GATE_CLOCK = 1,
    SIM_GATE_AND   = 2,
    SIM_GATE_OR    = 3,
    SIM_GATE_NOT   = 4,
    SIM_GATE_XOR   = 5,
    SIM_GATE_NAND  = 6,
    SIM_GATE_LED   = 7,
    SIM_GATE_DFF   = 8,
} SimGateKind;

enum {
    SIM_MAX_GATES = 128,
};

typedef struct {
    bool        active;
    SimGateKind kind;
    char        label[24];
    float       x, y;
    int32_t     in[2];
    bool        value;
    bool        next_value;
    bool        prev_clk;
} SimGate;

struct SimplogicKernelState {
    SimGate            gates[SIM_MAX_GATES];
    size_t             gate_count;
    uint64_t           tick_count;
    float              clock_timer;
    bool               dirty_publish;
    uint64_t           asset_version;
    char               file_path[512];
    SimplogicWaveform* waveform;
};

static const char* sim_gate_kind_name(SimGateKind k) {
    switch (k) {
    case SIM_GATE_INPUT:
        return "IN";
    case SIM_GATE_CLOCK:
        return "CLK";
    case SIM_GATE_AND:
        return "AND";
    case SIM_GATE_OR:
        return "OR";
    case SIM_GATE_NOT:
        return "NOT";
    case SIM_GATE_XOR:
        return "XOR";
    case SIM_GATE_NAND:
        return "NAND";
    case SIM_GATE_LED:
        return "LED";
    case SIM_GATE_DFF:
        return "DFF";
    }
    return "GATE";
}

static bool sim_parse_kind(const char* name, SimGateKind* out) {
    if (!name)
        return false;
    if (strcmp(name, "IN") == 0 || strcmp(name, "INPUT") == 0 || strcmp(name, "input") == 0)
        *out = SIM_GATE_INPUT;
    else if (strcmp(name, "CLK") == 0 || strcmp(name, "CLOCK") == 0 || strcmp(name, "clock") == 0)
        *out = SIM_GATE_CLOCK;
    else if (strcmp(name, "AND") == 0 || strcmp(name, "and") == 0)
        *out = SIM_GATE_AND;
    else if (strcmp(name, "OR") == 0 || strcmp(name, "or") == 0)
        *out = SIM_GATE_OR;
    else if (strcmp(name, "NOT") == 0 || strcmp(name, "not") == 0)
        *out = SIM_GATE_NOT;
    else if (strcmp(name, "XOR") == 0 || strcmp(name, "xor") == 0)
        *out = SIM_GATE_XOR;
    else if (strcmp(name, "NAND") == 0 || strcmp(name, "nand") == 0)
        *out = SIM_GATE_NAND;
    else if (strcmp(name, "LED") == 0 || strcmp(name, "led") == 0)
        *out = SIM_GATE_LED;
    else if (strcmp(name, "DFF") == 0 || strcmp(name, "dff") == 0)
        *out = SIM_GATE_DFF;
    else
        return false;
    return true;
}

static void sim_load_half_adder(SimplogicKernelState* st) {
    memset(st->gates, 0, sizeof(st->gates));
    st->gate_count = 0u;
    int32_t a      = simplogic_kernel_add_gate(st, "INPUT", 60.0f, 80.0f);
    int32_t b      = simplogic_kernel_add_gate(st, "INPUT", 60.0f, 180.0f);
    int32_t x      = simplogic_kernel_add_gate(st, "XOR", 230.0f, 80.0f);
    int32_t nd     = simplogic_kernel_add_gate(st, "AND", 230.0f, 180.0f);
    int32_t sum    = simplogic_kernel_add_gate(st, "LED", 400.0f, 80.0f);
    int32_t car    = simplogic_kernel_add_gate(st, "LED", 400.0f, 180.0f);
    simplogic_kernel_set_input(st, a, true);
    simplogic_kernel_set_input(st, b, true);
    simplogic_kernel_connect(st, a, x, 0u);
    simplogic_kernel_connect(st, b, x, 1u);
    simplogic_kernel_connect(st, a, nd, 0u);
    simplogic_kernel_connect(st, b, nd, 1u);
    simplogic_kernel_connect(st, x, sum, 0u);
    simplogic_kernel_connect(st, nd, car, 0u);
    simplogic_kernel_step(st);
    st->dirty_publish = true;
}

static void* sim_create(KmEngine* host, KmJobSystem* jobs) {
    (void)host;
    (void)jobs;
    SimplogicKernelState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    st->waveform = simplogic_waveform_create(SIMPLOGIC_WAVE_DEFAULT_CAP, SIMPLOGIC_WAVE_DEFAULT_PROBES);
    if (!st->waveform) {
        free(st);
        return nullptr;
    }
    snprintf(st->file_path, sizeof(st->file_path), "half_adder.circuit.dron");
    sim_load_half_adder(st);
    return st;
}

static void sim_destroy(void* ptr) {
    SimplogicKernelState* st = ptr;
    if (!st)
        return;
    simplogic_waveform_destroy(st->waveform);
    free(st);
}

int32_t simplogic_kernel_add_gate(SimplogicKernelState* st, const char* kind_name, float x, float y) {
    if (!st || st->gate_count >= SIM_MAX_GATES)
        return -1;
    SimGateKind k = SIM_GATE_AND;
    if (kind_name && !sim_parse_kind(kind_name, &k))
        k = SIM_GATE_AND;
    int32_t  id = (int32_t)st->gate_count++;
    SimGate* g  = &st->gates[id];
    memset(g, 0, sizeof(*g));
    g->active = true;
    g->kind   = k;
    g->x      = x;
    g->y      = y;
    g->in[0]  = -1;
    g->in[1]  = -1;
    snprintf(g->label, sizeof(g->label), "%s#%d", sim_gate_kind_name(k), id);
    st->dirty_publish = true;
    return id;
}

bool simplogic_kernel_connect(SimplogicKernelState* st, int32_t from_gate, int32_t to_gate, uint32_t slot) {
    if (!st || from_gate < 0 || to_gate < 0 || slot > 1u)
        return false;
    if ((size_t)from_gate >= st->gate_count || (size_t)to_gate >= st->gate_count)
        return false;
    st->gates[to_gate].in[slot] = from_gate;
    simplogic_kernel_step(st);
    st->dirty_publish = true;
    return true;
}

bool simplogic_kernel_set_input(SimplogicKernelState* st, int32_t gate_idx, bool value) {
    if (!st || gate_idx < 0 || (size_t)gate_idx >= st->gate_count)
        return false;
    st->gates[gate_idx].value      = value;
    st->gates[gate_idx].next_value = value;
    simplogic_kernel_step(st);
    st->dirty_publish = true;
    return true;
}

bool simplogic_kernel_gate_output(const SimplogicKernelState* st, int32_t gate_idx) {
    if (!st || gate_idx < 0 || (size_t)gate_idx >= st->gate_count)
        return false;
    return st->gates[gate_idx].value;
}

size_t simplogic_kernel_gate_count(const SimplogicKernelState* st) {
    return st ? st->gate_count : 0u;
}

SimplogicWaveform* simplogic_kernel_waveform(SimplogicKernelState* st) {
    return st ? st->waveform : nullptr;
}

static bool sim_record_waveform_at(SimplogicKernelState* st, uint64_t tick) {
    if (!st || !st->waveform || simplogic_waveform_is_paused(st->waveform))
        return false;
    size_t pcnt = simplogic_waveform_probe_count(st->waveform);
    if (pcnt == 0u)
        return false;
    if (!simplogic_waveform_begin_tick(st->waveform, tick))
        return false;
    for (size_t i = 0u; i < pcnt; ++i) {
        const SimplogicWaveProbe* pr  = simplogic_waveform_probe_at(st->waveform, i);
        uint16_t                  val = 0u;
        if (pr) {
            if (pr->kind == SIMPLOGIC_PROBE_BUS) {
                for (uint8_t b = 0u; b < pr->bit_width; ++b) {
                    if (simplogic_kernel_gate_output(st, pr->src_ids[b]))
                        val |= (uint16_t)(1u << b);
                }
            } else {
                val = simplogic_kernel_gate_output(st, pr->src_ids[0]) ? 1u : 0u;
            }
        }
        simplogic_waveform_stage_value(st->waveform, i, val);
    }
    return simplogic_waveform_commit_tick(st->waveform);
}

void simplogic_kernel_step(SimplogicKernelState* st) {
    if (!st)
        return;
    for (int pass = 0; pass < 4; ++pass) {
        for (size_t i = 0; i < st->gate_count; ++i) {
            SimGate* g = &st->gates[i];
            if (!g->active)
                continue;
            bool a = (g->in[0] >= 0 && (size_t)g->in[0] < st->gate_count) ? st->gates[g->in[0]].value : false;
            bool b = (g->in[1] >= 0 && (size_t)g->in[1] < st->gate_count) ? st->gates[g->in[1]].value : false;
            switch (g->kind) {
            case SIM_GATE_INPUT:
                g->next_value = g->value;
                break;
            case SIM_GATE_CLOCK:
                g->next_value = pass == 0 ? !g->value : g->value;
                break;
            case SIM_GATE_AND:
                g->next_value = a && b;
                break;
            case SIM_GATE_OR:
                g->next_value = a || b;
                break;
            case SIM_GATE_NOT:
                g->next_value = !a;
                break;
            case SIM_GATE_XOR:
                g->next_value = a != b;
                break;
            case SIM_GATE_NAND:
                g->next_value = !(a && b);
                break;
            case SIM_GATE_LED:
                g->next_value = a;
                break;
            case SIM_GATE_DFF:
                if (pass == 0) {
                    g->next_value = (b && !g->prev_clk) ? a : g->value;
                    g->prev_clk   = b;
                } else {
                    g->next_value = g->value;
                }
                break;
            }
        }
        for (size_t i = 0; i < st->gate_count; ++i)
            st->gates[i].value = st->gates[i].next_value;
    }
    st->tick_count++;
    sim_record_waveform_at(st, st->tick_count);
}

static bool sim_serialize(const void* ptr, char** out_text, size_t* out_len) {
    const SimplogicKernelState* st = ptr;
    if (!st || !out_text)
        return false;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(&root, summa_dron_make_keyword("version"), summa_dron_make_int(1));
    SummaDron gl = summa_dron_make_list();
    for (size_t i = 0; i < st->gate_count; ++i) {
        const SimGate* g  = &st->gates[i];
        SummaDron      gm = summa_dron_make_map();
        summa_dron_map_set(&gm, summa_dron_make_keyword("kind"), summa_dron_make_int((int64_t)g->kind));
        summa_dron_map_set(&gm, summa_dron_make_keyword("x"), summa_dron_make_float(g->x));
        summa_dron_map_set(&gm, summa_dron_make_keyword("y"), summa_dron_make_float(g->y));
        summa_dron_map_set(&gm, summa_dron_make_keyword("in0"), summa_dron_make_int(g->in[0]));
        summa_dron_map_set(&gm, summa_dron_make_keyword("in1"), summa_dron_make_int(g->in[1]));
        summa_dron_map_set(&gm, summa_dron_make_keyword("val"), summa_dron_make_bool(g->value));
        summa_dron_list_push(&gl, gm);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("gates"), gl);
    SummaDron            t   = summa_dron_make_tagged("CircuitAsset", root);
    SummaDronBytesResult res = summa_dron_format_text(&t, true);
    summa_dron_free(&t);
    if (!res.ok)
        return false;
    *out_text = malloc(res.buffer.len + 1u);
    if (!*out_text) {
        summa_dron_buffer_free(&res.buffer);
        return false;
    }
    memcpy(*out_text, res.buffer.data, res.buffer.len);
    (*out_text)[res.buffer.len] = '\0';
    if (out_len)
        *out_len = res.buffer.len;
    summa_dron_buffer_free(&res.buffer);
    return true;
}

static bool sim_deserialize(void* ptr, const char* text, char* err_buf, size_t err_cap) {
    SimplogicKernelState* st = ptr;
    if (!st || !text)
        return false;
    SummaDronResult parsed = summa_dron_parse_text(text, strlen(text));
    if (!parsed.ok) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "circuit parse: %.150s", parsed.error.message);
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* m = &parsed.value;
    if (m->type == SummaDronTagged && m->as.tagged.inner)
        m = m->as.tagged.inner;
    if (m->type != SummaDronMap) {
        summa_dron_free(&parsed.value);
        return false;
    }
    memset(st->gates, 0, sizeof(st->gates));
    st->gate_count      = 0u;
    const SummaDron* gl = summa_dron_map_get_keyword(m, "gates");
    if (gl && gl->type == SummaDronList) {
        for (size_t i = 0; i < gl->as.list.len && i < SIM_MAX_GATES; ++i) {
            const SummaDron* gm = &gl->as.list.items[i];
            if (gm->type != SummaDronMap)
                continue;
            const SummaDron* kd = summa_dron_map_get_keyword(gm, "kind");
            const SummaDron* xv = summa_dron_map_get_keyword(gm, "x");
            const SummaDron* yv = summa_dron_map_get_keyword(gm, "y");
            const SummaDron* i0 = summa_dron_map_get_keyword(gm, "in0");
            const SummaDron* i1 = summa_dron_map_get_keyword(gm, "in1");
            const SummaDron* vv = summa_dron_map_get_keyword(gm, "val");
            SimGateKind      k  = (kd && kd->type == SummaDronInt) ? (SimGateKind)kd->as.integer : SIM_GATE_AND;
            int32_t          gid =
                simplogic_kernel_add_gate(st,
                                          sim_gate_kind_name(k),
                                          (xv && xv->type == SummaDronFloat) ? (float)xv->as.floating : 60.0f,
                                          (yv && yv->type == SummaDronFloat) ? (float)yv->as.floating : 60.0f);
            if (gid >= 0) {
                st->gates[gid].in[0] = (i0 && i0->type == SummaDronInt) ? (int32_t)i0->as.integer : -1;
                st->gates[gid].in[1] = (i1 && i1->type == SummaDronInt) ? (int32_t)i1->as.integer : -1;
                st->gates[gid].value = (vv && vv->type == SummaDronBool) ? vv->as.boolean : false;
            }
        }
    }
    simplogic_kernel_step(st);
    st->dirty_publish = true;
    summa_dron_free(&parsed.value);
    return true;
}

static bool sim_open_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    SimplogicKernelState* st = ptr;
    if (!st || !path)
        return false;
    FILE* f = fopen(path, "rb");
    if (!f) {
        snprintf(err_buf, err_cap, "cannot open %.200s", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 4L * 1024L * 1024L) {
        fclose(f);
        return false;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return false;
    }
    size_t n = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    buf[n]  = '\0';
    bool ok = sim_deserialize(st, buf, err_buf, err_cap);
    free(buf);
    if (ok)
        snprintf(st->file_path, sizeof(st->file_path), "%.511s", path);
    return ok;
}

static bool sim_save_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    SimplogicKernelState* st     = ptr;
    const char*           target = (path && *path) ? path : st->file_path;
    char*                 txt    = nullptr;
    size_t                len    = 0u;
    if (!sim_serialize(st, &txt, &len)) {
        snprintf(err_buf, err_cap, "serialize failed");
        return false;
    }
    FILE* f = fopen(target, "wb");
    if (!f) {
        free(txt);
        snprintf(err_buf, err_cap, "cannot write %.200s", target);
        return false;
    }
    size_t written = fwrite(txt, 1u, len, f);
    int    rc      = fclose(f);
    free(txt);
    if (written != len || rc != 0) {
        snprintf(err_buf, err_cap, "write failed for %.200s", target);
        return false;
    }
    snprintf(st->file_path, sizeof(st->file_path), "%.511s", target);
    return true;
}

static void sim_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)cancel;
    SimplogicKernelState* st = ptr;
    if (!st || !surf)
        return;
    st->clock_timer += dt;
    if (st->clock_timer >= 0.4f) {
        st->clock_timer = 0.0f;
        simplogic_kernel_step(st);
    }

    KmRect vp = surf->viewport;
    km_draw_rect(&surf->dl, vp, km_color_rgb(16, 19, 26));
    float  bar_h  = 44.0f;
    KmRect tool_r = {vp.x + 6.0f, vp.y + 6.0f, vp.w - 12.0f, bar_h};
    KmRect board  = {vp.x + 6.0f, vp.y + bar_h + 10.0f, vp.w - 12.0f, vp.h - bar_h - 16.0f};

    km_ui_begin_panel(&surf->ui, "Simplogic", tool_r);
    km_ui_row(&surf->ui, 22.0f, 6);
    if (km_ui_button(&surf->ui, "s_step", "Step"))
        simplogic_kernel_step(st);
    if (km_ui_button(&surf->ui, "s_add_in", "+IN"))
        simplogic_kernel_add_gate(st, "INPUT", 80.0f, 50.0f + (float)(st->gate_count * 24u % 180u));
    if (km_ui_button(&surf->ui, "s_add_and", "+AND"))
        simplogic_kernel_add_gate(st, "AND", 210.0f, 50.0f + (float)(st->gate_count * 24u % 180u));
    if (km_ui_button(&surf->ui, "s_add_xor", "+XOR"))
        simplogic_kernel_add_gate(st, "XOR", 240.0f, 50.0f + (float)(st->gate_count * 24u % 180u));
    if (km_ui_button(&surf->ui, "s_add_led", "+LED"))
        simplogic_kernel_add_gate(st, "LED", 380.0f, 50.0f + (float)(st->gate_count * 24u % 180u));
    if (km_ui_button(&surf->ui, "s_reset", "HalfAdder"))
        sim_load_half_adder(st);
    km_ui_end_panel(&surf->ui);

    km_draw_rect(&surf->dl, board, km_color_rgb(12, 14, 20));
    km_draw_rect_lines(&surf->dl, board, 1.0f, km_color_rgb(56, 68, 88));

    /* Draw strictly 90-degree orthogonal Manhattan wires */
    for (size_t i = 0; i < st->gate_count; ++i) {
        const SimGate* g = &st->gates[i];
        for (int s = 0; s < 2; ++s) {
            if (g->in[s] >= 0 && (size_t)g->in[s] < st->gate_count) {
                const SimGate* src = &st->gates[g->in[s]];
                float          x0  = board.x + src->x + 74.0f;
                float          y0  = board.y + src->y + 18.0f;
                float          x1  = board.x + g->x;
                float          y1  = board.y + g->y + (s == 0 ? 11.0f : 25.0f);
                KmColor        col = src->value ? km_color_rgb(80, 235, 130) : km_color_rgb(76, 86, 102);
                if (x1 >= x0) {
                    float mx = 0.5f * (x0 + x1);
                    km_draw_line(&surf->dl, x0, y0, mx, y0, 2.0f, col);
                    km_draw_line(&surf->dl, mx, y0, mx, y1, 2.0f, col);
                    km_draw_line(&surf->dl, mx, y1, x1, y1, 2.0f, col);
                } else {
                    float rx = x0 + 16.0f;
                    float lx = x1 - 16.0f;
                    float my = (y0 < y1 ? y0 : y1) - 24.0f;
                    km_draw_line(&surf->dl, x0, y0, rx, y0, 2.0f, col);
                    km_draw_line(&surf->dl, rx, y0, rx, my, 2.0f, col);
                    km_draw_line(&surf->dl, rx, my, lx, my, 2.0f, col);
                    km_draw_line(&surf->dl, lx, my, lx, y1, 2.0f, col);
                    km_draw_line(&surf->dl, lx, y1, x1, y1, 2.0f, col);
                }
            }
        }
    }

    /* Draw gates & handle INPUT toggle click */
    for (size_t i = 0; i < st->gate_count; ++i) {
        SimGate* g   = &st->gates[i];
        KmRect   gr  = {board.x + g->x, board.y + g->y, 74.0f, 36.0f};
        KmColor  bg  = g->value ? km_color_rgb(38, 88, 62) : km_color_rgb(28, 33, 44);
        KmColor  brd = g->value ? km_color_rgb(95, 240, 145) : km_color_rgb(80, 92, 112);
        km_draw_rect(&surf->dl, gr, bg);
        km_draw_rect_lines(&surf->dl, gr, 1.5f, brd);
        char lbl[32];
        snprintf(lbl, sizeof(lbl), "%s:%d", g->label, g->value ? 1 : 0);
        km_draw_text(&surf->dl, lbl, gr.x + 5.0f, gr.y + 11.0f, 1.0f, km_color_rgb(235, 240, 248));
        if (g->kind == SIM_GATE_INPUT && surf->input.mouse_pressed[0] && surf->input.mouse_x >= gr.x &&
            surf->input.mouse_x < gr.x + gr.w && surf->input.mouse_y >= gr.y && surf->input.mouse_y < gr.y + gr.h) {
            simplogic_kernel_set_input(st, (int32_t)i, !g->value);
        }
    }

    if (st->dirty_publish) {
        st->dirty_publish = false;
        st->asset_version++;
        char*  dron = nullptr;
        size_t dlen = 0u;
        if (sim_serialize(st, &dron, &dlen))
            km_pane_surface_stage_asset_publish(
                surf, "circuit", st->file_path, st->asset_version, dron, dlen + 1u, free);
    }

    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "simplogic %zu gates | ticks=%llu",
             st->gate_count,
             (unsigned long long)st->tick_count);
}

/* ── Scheme: (summa simplogic kernel) ────────────────────────────────────── */

static bool sim_scm_add_gate(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SimplogicKernelState* st = ud;
    if (!st || argc < 1u || argv[0].kind != KM_HOST_STRING) {
        snprintf(err, cap, "simplogic-add-gate! expects (kind)");
        return false;
    }
    *out = km_host_int(simplogic_kernel_add_gate(st, argv[0].as.string, 120.0f, 120.0f));
    return true;
}

static bool sim_scm_step(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    SimplogicKernelState* st = ud;
    if (st)
        simplogic_kernel_step(st);
    *out = km_host_bool(st != nullptr);
    return true;
}

static bool
sim_scm_wave_add_signal(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SimplogicKernelState* st = ud;
    if (!st || !st->waveform || argc != 2u || argv[0].kind != KM_HOST_STRING || argv[1].kind != KM_HOST_INT) {
        snprintf(err, cap, "simplogic-waveform-add-signal! expects (name gate-idx)");
        return false;
    }
    int32_t pid = simplogic_waveform_add_signal_probe(
        st->waveform, argv[0].as.string, SIMPLOGIC_PROBE_SRC_NODE_OUT, (int32_t)argv[1].as.integer, 0);
    *out = km_host_int(pid);
    return true;
}

static bool
sim_scm_wave_add_bus(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SimplogicKernelState* st = ud;
    if (!st || !st->waveform || argc != 2u || argv[0].kind != KM_HOST_STRING || argv[1].kind != KM_HOST_LIST) {
        snprintf(err, cap, "simplogic-waveform-add-bus! expects (name gate-idx-list)");
        return false;
    }
    size_t n = argv[1].as.list.count;
    if (n < 1u || n > SIMPLOGIC_WAVE_MAX_BUS_BITS) {
        snprintf(err, cap, "simplogic-waveform-add-bus! expects 1..16 gate indices");
        return false;
    }
    int32_t ids[SIMPLOGIC_WAVE_MAX_BUS_BITS]  = {};
    int32_t pins[SIMPLOGIC_WAVE_MAX_BUS_BITS] = {};
    for (size_t i = 0u; i < n; ++i) {
        if (argv[1].as.list.items[i].kind != KM_HOST_INT) {
            snprintf(err, cap, "simplogic-waveform-add-bus! gate indices must be integers");
            return false;
        }
        ids[i] = (int32_t)argv[1].as.list.items[i].as.integer;
    }
    int32_t pid = simplogic_waveform_add_bus_probe(st->waveform, argv[0].as.string, (uint8_t)n, ids, pins);
    *out        = km_host_int(pid);
    return true;
}

static bool
sim_scm_wave_remove_probe(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SimplogicKernelState* st = ud;
    if (!st || !st->waveform || argc != 1u || argv[0].kind != KM_HOST_INT) {
        snprintf(err, cap, "simplogic-waveform-remove-probe! expects (probe-id)");
        return false;
    }
    *out = km_host_bool(simplogic_waveform_remove_probe(st->waveform, (int32_t)argv[0].as.integer));
    return true;
}

static bool
sim_scm_wave_record_tick(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SimplogicKernelState* st = ud;
    if (!st || !st->waveform || argc > 1u) {
        snprintf(err, cap, "simplogic-waveform-record-tick! expects () or (tick)");
        return false;
    }
    uint64_t tick = st->tick_count;
    if (argc == 1u) {
        if (argv[0].kind != KM_HOST_INT || argv[0].as.integer < 0) {
            snprintf(err, cap, "simplogic-waveform-record-tick! tick must be non-negative int");
            return false;
        }
        tick = (uint64_t)argv[0].as.integer;
    }
    *out = km_host_bool(sim_record_waveform_at(st, tick));
    return true;
}

static bool
sim_scm_wave_clear(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    SimplogicKernelState* st = ud;
    if (st && st->waveform)
        simplogic_waveform_clear_samples(st->waveform);
    *out = km_host_bool(st != nullptr && st->waveform != nullptr);
    return true;
}

static bool
sim_scm_wave_pause(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SimplogicKernelState* st = ud;
    if (!st || !st->waveform || argc != 1u || argv[0].kind != KM_HOST_BOOL) {
        snprintf(err, cap, "simplogic-waveform-pause! expects (paused?)");
        return false;
    }
    simplogic_waveform_set_paused(st->waveform, argv[0].as.boolean);
    *out = km_host_bool(simplogic_waveform_is_paused(st->waveform));
    return true;
}

static bool
sim_scm_wave_paused(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    SimplogicKernelState* st = ud;
    *out                     = km_host_bool(st && st->waveform && simplogic_waveform_is_paused(st->waveform));
    return true;
}

static bool
sim_scm_wave_set_radix(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SimplogicKernelState* st = ud;
    if (!st || !st->waveform || argc != 1u || argv[0].kind != KM_HOST_STRING) {
        snprintf(err, cap, "simplogic-waveform-set-radix! expects (\"BIN\"|\"OCT\"|\"HEX\")");
        return false;
    }
    SimplogicWaveRadix r = SIMPLOGIC_WAVE_RADIX_HEX;
    if (!simplogic_waveform_parse_radix(argv[0].as.string, &r)) {
        *out = km_host_bool(false);
        return true;
    }
    simplogic_waveform_set_radix(st->waveform, r);
    *out = km_host_bool(true);
    return true;
}

static bool
sim_scm_wave_radix(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    SimplogicKernelState* st = ud;
    SimplogicWaveRadix    r = (st && st->waveform) ? simplogic_waveform_radix(st->waveform) : SIMPLOGIC_WAVE_RADIX_HEX;
    *out                    = km_host_string_dup(simplogic_waveform_radix_name(r));
    return true;
}

static bool
sim_scm_wave_probe_count(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    SimplogicKernelState* st = ud;
    *out = km_host_int((int64_t)(st && st->waveform ? simplogic_waveform_probe_count(st->waveform) : 0u));
    return true;
}

static bool
sim_scm_wave_sample_count(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)argc;
    (void)argv;
    (void)err;
    (void)cap;
    SimplogicKernelState* st = ud;
    *out = km_host_int((int64_t)(st && st->waveform ? simplogic_waveform_sample_count(st->waveform) : 0u));
    return true;
}

static bool
sim_scm_wave_sample_at(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SimplogicKernelState* st = ud;
    if (!st || !st->waveform || argc != 2u || argv[0].kind != KM_HOST_INT || argv[1].kind != KM_HOST_INT ||
        argv[1].as.integer < 0) {
        snprintf(err, cap, "simplogic-waveform-sample-at expects (probe-id tick)");
        return false;
    }
    int32_t idx = simplogic_waveform_find_probe_index(st->waveform, (int32_t)argv[0].as.integer);
    if (idx < 0) {
        *out = km_host_bool(false);
        return true;
    }
    uint16_t val = 0u;
    if (!simplogic_waveform_sample_at_tick(st->waveform, (size_t)idx, (uint64_t)argv[1].as.integer, &val)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = km_host_int((int64_t)val);
    return true;
}

static bool
sim_scm_wave_cursor_values(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SimplogicKernelState* st = ud;
    if (!st || !st->waveform || (argc != 1u && argc != 2u) || argv[0].kind != KM_HOST_INT || argv[0].as.integer < 0) {
        snprintf(err, cap, "simplogic-waveform-cursor-values expects (tick [radix])");
        return false;
    }
    SimplogicWaveRadix rad = simplogic_waveform_radix(st->waveform);
    if (argc == 2u) {
        if (argv[1].kind != KM_HOST_STRING || !simplogic_waveform_parse_radix(argv[1].as.string, &rad)) {
            snprintf(err, cap, "simplogic-waveform-cursor-values invalid radix");
            return false;
        }
    }
    uint64_t    tick = (uint64_t)argv[0].as.integer;
    size_t      pcnt = simplogic_waveform_probe_count(st->waveform);
    size_t      lidx = 0u;
    bool        hit  = simplogic_waveform_find_tick_le(st->waveform, tick, &lidx);
    KmHostValue res  = km_host_list_new(pcnt);
    for (size_t i = 0u; i < pcnt; ++i) {
        const SimplogicWaveProbe* pr = simplogic_waveform_probe_at(st->waveform, i);
        if (!pr)
            continue;
        uint16_t val   = 0u;
        bool     valid = hit && simplogic_waveform_sample_at_index(st->waveform, i, lidx, &val);
        char     fbuf[32];
        if (valid) {
            simplogic_waveform_format_value(val, pr->bit_width, rad, fbuf, sizeof(fbuf));
        } else {
            snprintf(fbuf, sizeof(fbuf), "-");
        }
        KmHostValue row = km_host_list_new(5u);
        km_host_list_push(&row, km_host_int(pr->id));
        km_host_list_push(&row, km_host_string_dup(pr->name));
        km_host_list_push(&row, km_host_int(pr->bit_width));
        km_host_list_push(&row, valid ? km_host_int((int64_t)val) : km_host_bool(false));
        km_host_list_push(&row, km_host_string_dup(fbuf));
        km_host_list_push(&res, row);
    }
    *out = res;
    return true;
}

static bool sim_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap) {
    (void)err_buf;
    (void)err_cap;
    static const char* const LIB[3]    = {"summa", "simplogic", "kernel"};
    const KmHostNativeEntry  entries[] = {
        {"simplogic-add-gate!", sim_scm_add_gate, state_or_null},
        {"simplogic-step!", sim_scm_step, state_or_null},
        {"simplogic-waveform-add-signal!", sim_scm_wave_add_signal, state_or_null},
        {"simplogic-waveform-add-bus!", sim_scm_wave_add_bus, state_or_null},
        {"simplogic-waveform-remove-probe!", sim_scm_wave_remove_probe, state_or_null},
        {"simplogic-waveform-record-tick!", sim_scm_wave_record_tick, state_or_null},
        {"simplogic-waveform-clear!", sim_scm_wave_clear, state_or_null},
        {"simplogic-waveform-pause!", sim_scm_wave_pause, state_or_null},
        {"simplogic-waveform-paused?", sim_scm_wave_paused, state_or_null},
        {"simplogic-waveform-set-radix!", sim_scm_wave_set_radix, state_or_null},
        {"simplogic-waveform-radix", sim_scm_wave_radix, state_or_null},
        {"simplogic-waveform-probe-count", sim_scm_wave_probe_count, state_or_null},
        {"simplogic-waveform-sample-count", sim_scm_wave_sample_count, state_or_null},
        {"simplogic-waveform-sample-at", sim_scm_wave_sample_at, state_or_null},
        {"simplogic-waveform-cursor-values", sim_scm_wave_cursor_values, state_or_null},
    };
    return km_cartridge_register_library(cart, LIB, 3u, entries, sizeof(entries) / sizeof(entries[0]));
}

/* ── MCP Tools: simplogic namespace ───────────────────────────────────────── */

static bool sim_mcp_info(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    SimplogicKernelState* st = ud;
    *is_err                  = false;
    snprintf(
        out, cap, "gates=%zu ticks=%llu path=%s", st->gate_count, (unsigned long long)st->tick_count, st->file_path);
    return true;
}

static bool sim_mcp_add_gate(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SimplogicKernelState* st   = ud;
    const char*           kind = km_mcp_arg_str(args, "kind");
    double                x = 120.0, y = 100.0;
    km_mcp_arg_f64(args, "x", &x);
    km_mcp_arg_f64(args, "y", &y);
    int32_t id = simplogic_kernel_add_gate(st, kind ? kind : "AND", (float)x, (float)y);
    *is_err    = id < 0;
    snprintf(out, cap, id >= 0 ? "gate=%d (%s)" : "failed", id, kind ? kind : "AND");
    return true;
}

static bool sim_mcp_connect(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SimplogicKernelState* st   = ud;
    int64_t               from = -1, to = -1, slot = 0;
    if (!km_mcp_arg_i64(args, "from", &from) || !km_mcp_arg_i64(args, "to", &to)) {
        *is_err = true;
        snprintf(out, cap, "requires 'from' and 'to'");
        return true;
    }
    km_mcp_arg_i64(args, "slot", &slot);
    bool ok = simplogic_kernel_connect(st, (int32_t)from, (int32_t)to, (uint32_t)(slot ? 1u : 0u));
    *is_err = !ok;
    snprintf(out, cap, ok ? "connected %lld -> %lld" : "connect failed", (long long)from, (long long)to);
    return true;
}

static bool sim_mcp_set_input(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SimplogicKernelState* st  = ud;
    int64_t               id  = 0;
    bool                  val = true;
    km_mcp_arg_i64(args, "gate", &id);
    km_mcp_arg_bool(args, "value", &val);
    bool ok = simplogic_kernel_set_input(st, (int32_t)id, val);
    *is_err = !ok;
    snprintf(out, cap, ok ? "gate %lld=%s" : "invalid gate", (long long)id, val ? "true" : "false");
    return true;
}

static bool sim_mcp_step(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    SimplogicKernelState* st = ud;
    simplogic_kernel_step(st);
    *is_err = false;
    snprintf(out, cap, "ticks=%llu gates=%zu", (unsigned long long)st->tick_count, st->gate_count);
    return true;
}

static bool sim_mcp_save_dron(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SimplogicKernelState* st       = ud;
    const char*           path     = km_mcp_arg_str(args, "path");
    char                  err[128] = {0};
    bool                  ok       = sim_save_file(st, path, err, sizeof(err));
    *is_err                        = !ok;
    snprintf(out, cap, ok ? "saved %.255s" : "%s", ok ? st->file_path : err);
    return true;
}

void simplogic_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix) {
    if (!srv || !state)
        return;
    const char* pfx = (prefix && *prefix) ? prefix : "simplogic";
    struct {
        const char* sub;
        const char* desc;
        const char* schema;
        KmMcpToolFn fn;
    } const TOOLS[] = {
        {"info", "Inspect gate count and simulation ticks.", "{\"type\":\"object\"}", sim_mcp_info},
        {"add_gate",
         "Add logic gate (INPUT/CLOCK/AND/OR/NOT/XOR/NAND/LED).",
         "{\"type\":\"object\",\"properties\":{\"kind\":{\"type\":\"string\"},\"x\":{\"type\":\"number\"},\"y\":{"
         "\"type\":\"number\"}}}",
         sim_mcp_add_gate},
        {"connect",
         "Connect gate output to destination gate input slot.",
         "{\"type\":\"object\",\"properties\":{\"from\":{\"type\":\"integer\"},\"to\":{\"type\":\"integer\"},\"slot\":"
         "{\"type\":\"integer\"}}}",
         sim_mcp_connect},
        {"set_input",
         "Set INPUT gate boolean level and propagate.",
         "{\"type\":\"object\",\"properties\":{\"gate\":{\"type\":\"integer\"},\"value\":{\"type\":\"boolean\"}}}",
         sim_mcp_set_input},
        {"step", "Step combinational and clocked circuit propagation.", "{\"type\":\"object\"}", sim_mcp_step},
        {"save_dron",
         "Save circuit netlist as .circuit.dron.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         sim_mcp_save_dron},
    };
    for (size_t i = 0; i < sizeof(TOOLS) / sizeof(TOOLS[0]); ++i) {
        char name[64];
        snprintf(name, sizeof(name), "%.20s/%.40s", pfx, TOOLS[i].sub);
        km_mcp_register_tool(srv, name, TOOLS[i].desc, TOOLS[i].schema, TOOLS[i].fn, state);
    }
}

static const KmAppKernelVTable SIMPLOGIC_VTABLE = {
    .name             = "simplogic",
    .display_name     = "Simplogic",
    .extension        = ".circuit.dron",
    .thread_policy    = KM_KERNEL_THREAD_MAIN_ONLY,
    .create           = sim_create,
    .destroy          = sim_destroy,
    .open_file        = sim_open_file,
    .save_file        = sim_save_file,
    .serialize_dron   = sim_serialize,
    .deserialize_dron = sim_deserialize,
    .tick_and_draw    = sim_tick_and_draw,
    .on_asset_event   = nullptr,
    .register_mcp     = simplogic_kernel_register_mcp,
    .register_scheme  = sim_register_scheme,
};

const KmAppKernelVTable* simplogic_kernel_vtable(void) {
    return &SIMPLOGIC_VTABLE;
}
