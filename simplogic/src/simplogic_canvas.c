#include <math.h>
#include <simplogic/simplogic_canvas.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    SL_KIND_INPUT  = 0,
    SL_KIND_CLOCK  = 1,
    SL_KIND_OUTPUT = 2,
    SL_KIND_DELAY  = 3,
    SL_KIND_NOT    = 4,
    SL_KIND_BUFFER = 5,
    SL_KIND_AND    = 6,
    SL_KIND_OR     = 7,
    SL_KIND_NAND   = 8,
    SL_KIND_NOR    = 9,
    SL_KIND_XOR    = 10,
    SL_KIND_XNOR   = 11,
    SL_KIND_MUX2   = 12,
    SL_KIND_MUX4   = 13,
    SL_KIND_DEC2   = 14,
    SL_KIND_DEC3   = 15,
    SL_KIND_RAM    = 16,
    SL_KIND_DFF    = 17,
    SL_KIND_IC     = 18,
    SL_KIND_COUNT  = 19,
} SimplogicNodeKind;

typedef enum {
    SL_RADIX_BIN = 0,
    SL_RADIX_OCT = 1,
    SL_RADIX_HEX = 2,
} SimplogicRadix;

typedef enum {
    SL_DRAG_NONE        = 0,
    SL_DRAG_PAN         = 1,
    SL_DRAG_PALETTE     = 2,
    SL_DRAG_NODE        = 3,
    SL_DRAG_WIRE_CREATE = 4,
    SL_DRAG_WIRE_HANDLE = 5,
    SL_DRAG_MARQUEE     = 6,
} SimplogicDragMode;

typedef struct {
    int32_t  id;
    int32_t  delay;
    int32_t  clock_period;
    int32_t  pipe_len;
    uint8_t  kind;
    uint8_t  ram_radix;
    uint8_t  in_count;
    uint8_t  out_count;
    bool     ram_ro;
    bool     ram_addr12;
    bool     state_bit;
    double   x;
    double   y;
    double   w;
    double   h;
    size_t   label_off;
    size_t   label_len;
    size_t   ic_def_off;
    size_t   ic_def_len;
    size_t   ic_in_names_off;
    size_t   ic_out_names_off;
    size_t   in_off;
    size_t   out_off;
    size_t   pipe_off;
    uint16_t ram_addr;
    uint16_t ram_words[4];
} SimplogicNodeSnap;

typedef struct {
    int32_t id;
    int32_t from_node;
    int32_t from_pin;
    int32_t to_node;
    int32_t to_pin;
    int32_t delay;
    size_t  pt_off;
    size_t  pt_count;
    size_t  pipe_off;
    double  min_x;
    double  min_y;
    double  max_x;
    double  max_y;
    double  total_len;
    bool    signal;
} SimplogicWireSnap;

typedef struct {
    size_t  node_idx;
    int32_t pin_idx;
    double  wx;
    double  wy;
} SimplogicJunctionSnap;

struct SimplogicCanvasContext {
    KmEngine*              engine;
    SimplogicNodeSnap*     nodes;
    size_t                 node_count;
    size_t                 node_cap;
    SimplogicWireSnap*     wires;
    size_t                 wire_count;
    size_t                 wire_cap;
    double*                wire_pts_x;
    double*                wire_pts_y;
    size_t                 pt_count;
    size_t                 pt_cap_x;
    size_t                 pt_cap_y;
    bool*                  node_in_sigs;
    size_t                 in_sig_count;
    size_t                 in_sig_cap;
    bool*                  node_out_sigs;
    size_t                 out_sig_count;
    size_t                 out_sig_cap;
    bool*                  node_pipe_sigs;
    size_t                 node_pipe_count;
    size_t                 node_pipe_cap;
    bool*                  wire_pipe_sigs;
    size_t                 wire_pipe_count;
    size_t                 wire_pipe_cap;
    SimplogicJunctionSnap* junctions;
    size_t                 junction_count;
    size_t                 junction_cap;
    char*                  label_buf;
    size_t                 label_len;
    size_t                 label_cap;
    size_t*                pin_name_offs;
    size_t                 pin_name_count;
    size_t                 pin_name_cap;
    int32_t*               node_lut;
    size_t                 node_lut_len;
    size_t                 node_lut_cap;
    int32_t*               wire_lut;
    size_t                 wire_lut_len;
    size_t                 wire_lut_cap;
    uint32_t*              pin_fan_counts;
    size_t                 pin_fan_cap;
    uint32_t*              sel_stamps;
    size_t                 sel_stamps_cap;
    uint32_t               sel_stamp_cur;
    bool                   all_wires_orthogonal;
    SimplogicWaveform*     waveform;
};

static bool ensure_buf(void** ptr, size_t* cap, size_t need, size_t elem_size) {
    if (need <= *cap)
        return true;
    size_t next = *cap ? *cap : 64u;
    while (next < need) {
        if (next > SIZE_MAX / 2u) {
            next = need;
            break;
        }
        next *= 2u;
    }
    void* grown = realloc(*ptr, next * elem_size);
    if (!grown)
        return false;
    *ptr = grown;
    *cap = next;
    return true;
}

static bool host_val_to_double(const KmHostValue* v, double* out) {
    if (!v || !out)
        return false;
    if (v->kind == KM_HOST_FLOAT) {
        *out = v->as.floating;
        return true;
    }
    if (v->kind == KM_HOST_INT) {
        *out = (double)v->as.integer;
        return true;
    }
    return false;
}

static bool host_val_to_int(const KmHostValue* v, int64_t* out) {
    if (!v || !out)
        return false;
    if (v->kind == KM_HOST_INT) {
        *out = v->as.integer;
        return true;
    }
    if (v->kind == KM_HOST_FLOAT) {
        *out = (int64_t)v->as.floating;
        return true;
    }
    return false;
}

static bool host_val_to_bool(const KmHostValue* v) {
    if (!v)
        return false;
    if (v->kind == KM_HOST_BOOL)
        return v->as.boolean;
    return v->kind != KM_HOST_NIL;
}

double simplogic_canvas_ic_height(uint8_t in_count, uint8_t out_count) {
    uint8_t rows = in_count > out_count ? in_count : out_count;
    if (rows < 1u)
        rows = 1u;
    return 40.0 + (double)rows * 20.0;
}

size_t simplogic_canvas_node_count(const SimplogicCanvasContext* ctx) {
    return ctx ? ctx->node_count : 0u;
}

size_t simplogic_canvas_ic_node_count(const SimplogicCanvasContext* ctx) {
    if (!ctx)
        return 0u;
    size_t cnt = 0u;
    for (size_t i = 0u; i < ctx->node_count; ++i) {
        if (ctx->nodes[i].kind == SL_KIND_IC)
            cnt++;
    }
    return cnt;
}

static void node_kind_dims(uint8_t kind, double* out_w, double* out_h) {
    switch (kind) {
    case SL_KIND_INPUT:
    case SL_KIND_CLOCK:
    case SL_KIND_OUTPUT:
    case SL_KIND_DELAY:
    case SL_KIND_NOT:
    case SL_KIND_BUFFER:
        *out_w = 80.0;
        *out_h = 40.0;
        return;
    case SL_KIND_AND:
    case SL_KIND_OR:
    case SL_KIND_NAND:
    case SL_KIND_NOR:
    case SL_KIND_XOR:
    case SL_KIND_XNOR:
    case SL_KIND_DFF:
        *out_w = 80.0;
        *out_h = 80.0;
        return;
    case SL_KIND_MUX2:
        *out_w = 100.0;
        *out_h = 80.0;
        return;
    case SL_KIND_MUX4:
        *out_w = 100.0;
        *out_h = 140.0;
        return;
    case SL_KIND_DEC2:
        *out_w = 100.0;
        *out_h = 100.0;
        return;
    case SL_KIND_DEC3:
        *out_w = 120.0;
        *out_h = 180.0;
        return;
    case SL_KIND_RAM:
        *out_w = 180.0;
        *out_h = 560.0;
        return;
    case SL_KIND_IC:
        *out_w = SIMPLOGIC_IC_NODE_WIDTH;
        *out_h = 80.0;
        return;
    default:
        *out_w = 80.0;
        *out_h = 60.0;
        return;
    }
}

static uint8_t node_kind_in_count(uint8_t kind) {
    switch (kind) {
    case SL_KIND_INPUT:
    case SL_KIND_CLOCK:
    case SL_KIND_IC:
        return 0;
    case SL_KIND_OUTPUT:
    case SL_KIND_DELAY:
    case SL_KIND_NOT:
    case SL_KIND_BUFFER:
        return 1;
    case SL_KIND_AND:
    case SL_KIND_OR:
    case SL_KIND_NAND:
    case SL_KIND_NOR:
    case SL_KIND_XOR:
    case SL_KIND_XNOR:
    case SL_KIND_DFF:
        return 2;
    case SL_KIND_MUX2:
    case SL_KIND_DEC2:
        return 3;
    case SL_KIND_DEC3:
        return 4;
    case SL_KIND_MUX4:
        return 6;
    case SL_KIND_RAM:
        return 25;
    default:
        return 0;
    }
}

static uint8_t node_kind_out_count(uint8_t kind) {
    switch (kind) {
    case SL_KIND_OUTPUT:
    case SL_KIND_IC:
        return 0;
    case SL_KIND_DFF:
        return 2;
    case SL_KIND_DEC2:
        return 4;
    case SL_KIND_DEC3:
        return 8;
    case SL_KIND_RAM:
        return 16;
    default:
        return 1;
    }
}

static void node_in_pin_local(uint8_t kind, int32_t idx, double* ox, double* oy) {
    *ox = 0.0;
    switch (kind) {
    case SL_KIND_OUTPUT:
    case SL_KIND_DELAY:
    case SL_KIND_NOT:
    case SL_KIND_BUFFER:
        *oy = 20.0;
        return;
    case SL_KIND_AND:
    case SL_KIND_OR:
    case SL_KIND_NAND:
    case SL_KIND_NOR:
    case SL_KIND_XOR:
    case SL_KIND_XNOR:
    case SL_KIND_DFF:
        *oy = (idx == 0) ? 20.0 : 60.0;
        return;
    case SL_KIND_MUX2:
    case SL_KIND_MUX4:
        *oy = (double)(idx + 1) * 20.0;
        return;
    case SL_KIND_DEC2:
        *oy = (idx == 0) ? 20.0 : ((idx == 1) ? 40.0 : 80.0);
        return;
    case SL_KIND_DEC3:
        *oy = (idx < 3) ? ((double)(idx + 1) * 20.0) : 140.0;
        return;
    case SL_KIND_RAM:
    case SL_KIND_IC:
        *oy = 40.0 + (double)idx * 20.0;
        return;
    default:
        *oy = 20.0;
        return;
    }
}

static void node_out_pin_local(uint8_t kind, double node_w, int32_t idx, double* ox, double* oy) {
    *ox = node_w;
    switch (kind) {
    case SL_KIND_INPUT:
    case SL_KIND_CLOCK:
    case SL_KIND_DELAY:
    case SL_KIND_NOT:
    case SL_KIND_BUFFER:
        *oy = 20.0;
        return;
    case SL_KIND_AND:
    case SL_KIND_OR:
    case SL_KIND_NAND:
    case SL_KIND_NOR:
    case SL_KIND_XOR:
    case SL_KIND_XNOR:
    case SL_KIND_MUX2:
        *oy = 40.0;
        return;
    case SL_KIND_DFF:
        *oy = (idx == 0) ? 20.0 : 60.0;
        return;
    case SL_KIND_MUX4:
        *oy = 80.0;
        return;
    case SL_KIND_DEC2:
    case SL_KIND_DEC3:
        *oy = (double)(idx + 1) * 20.0;
        return;
    case SL_KIND_RAM:
    case SL_KIND_IC:
        *oy = 40.0 + (double)idx * 20.0;
        return;
    default:
        *oy = 20.0;
        return;
    }
}

static const char* node_in_pin_name(const SimplogicCanvasContext* ctx, const SimplogicNodeSnap* sn, int32_t idx) {
    static const char* const DFF_NAMES[2]  = {"D", "CLK"};
    static const char* const MUX2_NAMES[3] = {"D0", "D1", "S"};
    static const char* const MUX4_NAMES[6] = {"D0", "D1", "D2", "D3", "S0", "S1"};
    static const char* const DEC2_NAMES[3] = {"A0", "A1", "EN"};
    static const char* const DEC3_NAMES[4] = {"A0", "A1", "A2", "EN"};
    static const char* const RAM_NAMES[29] = {
        "A0",  "A1",  "A2",  "A3",   "A4",   "A5",   "A6",   "A7",   "DI0",  "DI1", "DI2", "DI3", "DI4", "DI5", "DI6",
        "DI7", "DI8", "DI9", "DI10", "DI11", "DI12", "DI13", "DI14", "DI15", "WE",  "A8",  "A9",  "A10", "A11",
    };
    if (!sn || idx < 0)
        return "";
    switch (sn->kind) {
    case SL_KIND_DFF:
        return idx < 2 ? DFF_NAMES[idx] : "";
    case SL_KIND_MUX2:
        return idx < 3 ? MUX2_NAMES[idx] : "";
    case SL_KIND_MUX4:
        return idx < 6 ? MUX4_NAMES[idx] : "";
    case SL_KIND_DEC2:
        return idx < 3 ? DEC2_NAMES[idx] : "";
    case SL_KIND_DEC3:
        return idx < 4 ? DEC3_NAMES[idx] : "";
    case SL_KIND_RAM:
        return idx < 29 ? RAM_NAMES[idx] : "";
    case SL_KIND_IC:
        if (ctx && (uint32_t)idx < sn->in_count && sn->ic_in_names_off + (size_t)idx < ctx->pin_name_count) {
            size_t off = ctx->pin_name_offs[sn->ic_in_names_off + (size_t)idx];
            if (off < ctx->label_len)
                return ctx->label_buf + off;
        }
        return "";
    default:
        return "";
    }
}

static const char* node_out_pin_name(const SimplogicCanvasContext* ctx, const SimplogicNodeSnap* sn, int32_t idx) {
    static const char* const DFF_NAMES[2]  = {"Q", "Q~"};
    static const char* const DEC_NAMES[8]  = {"Y0", "Y1", "Y2", "Y3", "Y4", "Y5", "Y6", "Y7"};
    static const char* const RAM_NAMES[16] = {
        "DO0",
        "DO1",
        "DO2",
        "DO3",
        "DO4",
        "DO5",
        "DO6",
        "DO7",
        "DO8",
        "DO9",
        "DO10",
        "DO11",
        "DO12",
        "DO13",
        "DO14",
        "DO15",
    };
    if (!sn || idx < 0)
        return "";
    switch (sn->kind) {
    case SL_KIND_DFF:
        return idx < 2 ? DFF_NAMES[idx] : "";
    case SL_KIND_DEC2:
        return idx < 4 ? DEC_NAMES[idx] : "";
    case SL_KIND_DEC3:
        return idx < 8 ? DEC_NAMES[idx] : "";
    case SL_KIND_RAM:
        return idx < 16 ? RAM_NAMES[idx] : "";
    case SL_KIND_IC:
        if (ctx && (uint32_t)idx < sn->out_count && sn->ic_out_names_off + (size_t)idx < ctx->pin_name_count) {
            size_t off = ctx->pin_name_offs[sn->ic_out_names_off + (size_t)idx];
            if (off < ctx->label_len)
                return ctx->label_buf + off;
        }
        return "";
    default:
        return "";
    }
}

static int32_t find_node_index_by_id(const SimplogicCanvasContext* ctx, int32_t id) {
    if (id >= 0 && (size_t)id < ctx->node_lut_len) {
        return ctx->node_lut[id];
    }
    for (size_t i = 0; i < ctx->node_count; ++i) {
        if (ctx->nodes[i].id == id)
            return (int32_t)i;
    }
    return -1;
}

static int32_t find_wire_index_by_id(const SimplogicCanvasContext* ctx, int32_t id) {
    if (id >= 0 && (size_t)id < ctx->wire_lut_len) {
        return ctx->wire_lut[id];
    }
    for (size_t i = 0; i < ctx->wire_count; ++i) {
        if (ctx->wires[i].id == id)
            return (int32_t)i;
    }
    return -1;
}

static KmColor sig_color(bool sig) {
    return sig ? km_color_rgba(46, 235, 168, 255) : km_color_rgba(74, 90, 122, 255);
}

static double world_to_screen_x(double cx, double cam_x, double zoom, double wx) {
    return cx + (wx - cam_x) * zoom;
}

static double world_to_screen_y(double cy, double cam_y, double zoom, double wy) {
    return cy + (wy - cam_y) * zoom;
}

static double screen_to_world_x(double cx, double cam_x, double zoom, double sx) {
    return cam_x + (sx - cx) / zoom;
}

static double screen_to_world_y(double cy, double cam_y, double zoom, double sy) {
    return cam_y + (sy - cy) / zoom;
}

static void wire_point_at_fraction(
    const SimplogicCanvasContext* ctx, const SimplogicWireSnap* w, double t, double* out_x, double* out_y) {
    if (!w || w->pt_count == 0) {
        *out_x = 0.0;
        *out_y = 0.0;
        return;
    }
    size_t        base = w->pt_off;
    const double* px   = ctx->wire_pts_x + base;
    const double* py   = ctx->wire_pts_y + base;
    if (w->pt_count == 1 || w->total_len <= 1e-6) {
        *out_x = px[0];
        *out_y = py[0];
        return;
    }
    double clamped = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
    double target  = clamped * w->total_len;
    double walked  = 0.0;
    for (size_t i = 0; i + 1u < w->pt_count; ++i) {
        double dx  = px[i + 1u] - px[i];
        double dy  = py[i + 1u] - py[i];
        double len = sqrt(dx * dx + dy * dy);
        if (target <= walked + len || i + 2u == w->pt_count) {
            double u = 0.0;
            if (len > 1e-6) {
                u = (target - walked) / len;
                if (u < 0.0)
                    u = 0.0;
                if (u > 1.0)
                    u = 1.0;
            }
            *out_x = px[i] + u * dx;
            *out_y = py[i] + u * dy;
            return;
        }
        walked += len;
    }
    *out_x = px[w->pt_count - 1u];
    *out_y = py[w->pt_count - 1u];
}

static void draw_polyline_pts(KmDrawList*   dl,
                              const double* xs,
                              const double* ys,
                              size_t        count,
                              double        cx,
                              double        cy,
                              double        cam_x,
                              double        cam_y,
                              double        zoom,
                              double        thick,
                              KmColor       col) {
    if (count < 2u)
        return;
    float fthick     = (float)thick;
    bool  draw_joint = thick > 2.2;
    float jrad       = (float)(0.5 * thick);
    for (size_t i = 0; i + 1u < count; ++i) {
        float sx0 = (float)world_to_screen_x(cx, cam_x, zoom, xs[i]);
        float sy0 = (float)world_to_screen_y(cy, cam_y, zoom, ys[i]);
        float sx1 = (float)world_to_screen_x(cx, cam_x, zoom, xs[i + 1u]);
        float sy1 = (float)world_to_screen_y(cy, cam_y, zoom, ys[i + 1u]);
        km_draw_line(dl, sx0, sy0, sx1, sy1, fthick, col);
        if (draw_joint)
            km_draw_circle(dl, sx1, sy1, jrad, col);
    }
}

static void format_mem_word(uint16_t word, uint8_t radix, char out[24]) {
    uint32_t w = (uint32_t)word & 0xFFFFu;
    if (radix == SL_RADIX_BIN) {
        for (int i = 0; i < 16; ++i) {
            out[i] = ((w >> (15 - i)) & 1u) ? '1' : '0';
        }
        out[16] = '\0';
    } else if (radix == SL_RADIX_OCT) {
        snprintf(out, 24, "%06o", (unsigned)w);
    } else {
        snprintf(out, 24, "%04X", (unsigned)w);
    }
}

static const char* radix_label_str(uint8_t radix) {
    if (radix == SL_RADIX_OCT)
        return "OCT";
    if (radix == SL_RADIX_HEX)
        return "HEX";
    return "BIN";
}

static double point_seg_dist_sq(double px, double py, double x0, double y0, double x1, double y1) {
    double vx   = x1 - x0;
    double vy   = y1 - y0;
    double len2 = vx * vx + vy * vy;
    if (len2 <= 1e-8) {
        double dx = px - x0;
        double dy = py - y0;
        return dx * dx + dy * dy;
    }
    double t = ((px - x0) * vx + (py - y0) * vy) / len2;
    if (t < 0.0)
        t = 0.0;
    else if (t > 1.0)
        t = 1.0;
    double cx = x0 + t * vx;
    double cy = y0 + t * vy;
    double dx = px - cx;
    double dy = py - cy;
    return dx * dx + dy * dy;
}

static bool wire_hit_test_pts(
    const SimplogicCanvasContext* ctx, const SimplogicWireSnap* w, double px, double py, double tol, double tol2) {
    if (w->pt_count < 2u)
        return false;
    if (px < w->min_x - tol || px > w->max_x + tol || py < w->min_y - tol || py > w->max_y + tol)
        return false;
    const double* xs = ctx->wire_pts_x + w->pt_off;
    const double* ys = ctx->wire_pts_y + w->pt_off;
    for (size_t i = 0; i + 1u < w->pt_count; ++i) {
        if (point_seg_dist_sq(px, py, xs[i], ys[i], xs[i + 1u], ys[i + 1u]) <= tol2)
            return true;
    }
    return false;
}

static bool wire_hit_handle_pts(const SimplogicCanvasContext* ctx,
                                const SimplogicWireSnap*      w,
                                double                        px,
                                double                        py,
                                double                        tol,
                                double                        tol2,
                                int32_t*                      out_seg,
                                int32_t*                      out_orient,
                                double*                       out_hx,
                                double*                       out_hy) {
    if (w->pt_count < 2u)
        return false;
    if (px < w->min_x - tol || px > w->max_x + tol || py < w->min_y - tol || py > w->max_y + tol)
        return false;
    const double* xs      = ctx->wire_pts_x + w->pt_off;
    const double* ys      = ctx->wire_pts_y + w->pt_off;
    bool          found   = false;
    double        best_d2 = tol2;
    for (size_t i = 0; i + 1u < w->pt_count; ++i) {
        double dx = fabs(xs[i + 1u] - xs[i]);
        double dy = fabs(ys[i + 1u] - ys[i]);
        if (dx <= 1e-4 && dy <= 1e-4)
            continue;
        double hx  = 0.5 * (xs[i] + xs[i + 1u]);
        double hy  = 0.5 * (ys[i] + ys[i + 1u]);
        double ddx = px - hx;
        double ddy = py - hy;
        double d2  = ddx * ddx + ddy * ddy;
        if (d2 <= best_d2) {
            best_d2     = d2;
            found       = true;
            *out_seg    = (int32_t)i;
            *out_orient = (dx >= dy) ? 0 : 1;
            *out_hx     = hx;
            *out_hy     = hy;
        }
    }
    return found;
}

/* ── Host Native Callbacks ───────────────────────────────────────────────── */

static bool host_sync_topology(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || (argc != 3 && argc != 4) || argv[0].kind != KM_HOST_LIST || argv[1].kind != KM_HOST_LIST ||
        argv[2].kind != KM_HOST_LIST || (argc == 4 && argv[3].kind != KM_HOST_LIST)) {
        snprintf(err_buf, err_cap, "simplogic/sync-topology! expects (node-flat wire-meta wire-pts [ic-meta])");
        return false;
    }
    const KmHostValue* nflat   = &argv[0];
    const KmHostValue* wmeta   = &argv[1];
    const KmHostValue* wpts    = &argv[2];
    const KmHostValue* ic_meta = (argc == 4) ? &argv[3] : nullptr;

    if (nflat->as.list.count % 9u != 0u || wmeta->as.list.count % 7u != 0u || wpts->as.list.count % 2u != 0u) {
        snprintf(err_buf, err_cap, "simplogic/sync-topology! invalid stride");
        return false;
    }

    size_t  ncnt    = nflat->as.list.count / 9u;
    size_t  wcnt    = wmeta->as.list.count / 7u;
    size_t  pt_tot  = wpts->as.list.count / 2u;
    size_t  in_tot  = 0;
    size_t  out_tot = 0;
    size_t  np_tot  = 0;
    size_t  wp_tot  = 0;
    size_t  lbl_tot = 0;
    int32_t max_id  = 0;

    if (!ensure_buf((void**)&ctx->nodes, &ctx->node_cap, ncnt, sizeof(SimplogicNodeSnap)) ||
        !ensure_buf((void**)&ctx->wires, &ctx->wire_cap, wcnt, sizeof(SimplogicWireSnap)) ||
        !ensure_buf((void**)&ctx->wire_pts_x, &ctx->pt_cap_x, pt_tot, sizeof(double)) ||
        !ensure_buf((void**)&ctx->wire_pts_y, &ctx->pt_cap_y, pt_tot, sizeof(double)) ||
        !ensure_buf((void**)&ctx->sel_stamps, &ctx->sel_stamps_cap, ncnt, sizeof(uint32_t))) {
        snprintf(err_buf, err_cap, "simplogic/sync-topology! out of memory");
        return false;
    }
    if (ctx->sel_stamps && ncnt > 0u) {
        memset(ctx->sel_stamps, 0, ncnt * sizeof(uint32_t));
    }

    ctx->node_count     = ncnt;
    ctx->wire_count     = wcnt;
    ctx->pt_count       = pt_tot;
    ctx->label_len      = 0;
    ctx->pin_name_count = 0;
    ctx->junction_count = 0;

    for (size_t i = 0; i < ncnt; ++i) {
        const KmHostValue* row = &nflat->as.list.items[i * 9u];
        int64_t            id = 0, kind = 0, delay = 0, cp = 4, rad = 0;
        double             nx = 0.0, ny = 0.0;
        if (!host_val_to_int(&row[0], &id) || !host_val_to_int(&row[1], &kind) || !host_val_to_double(&row[2], &nx) ||
            !host_val_to_double(&row[3], &ny) || row[4].kind != KM_HOST_STRING || !host_val_to_int(&row[5], &delay) ||
            !host_val_to_int(&row[6], &cp) || !host_val_to_int(&row[8], &rad)) {
            snprintf(err_buf, err_cap, "simplogic/sync-topology! invalid node entry");
            return false;
        }
        uint8_t k          = (kind >= 0 && kind < SL_KIND_COUNT) ? (uint8_t)kind : SL_KIND_INPUT;
        bool    ram_addr12 = (k == SL_KIND_RAM) && ((rad & 4) != 0);
        int64_t rad_val    = rad & 3;
        double  w          = 80.0;
        double  h          = 40.0;
        node_kind_dims(k, &w, &h);
        uint8_t inc = node_kind_in_count(k);
        if (ram_addr12) {
            inc = 29;
            h   = 640.0;
        }
        uint8_t     outc = node_kind_out_count(k);
        int32_t     plen = delay > 1 ? (int32_t)(delay - 1) : 0;
        const char* lbl  = row[4].as.string ? row[4].as.string : "";
        size_t      llen = strlen(lbl);

        if (!ensure_buf((void**)&ctx->label_buf, &ctx->label_cap, lbl_tot + llen + 1u, sizeof(char))) {
            snprintf(err_buf, err_cap, "simplogic/sync-topology! label OOM");
            return false;
        }
        memcpy(ctx->label_buf + lbl_tot, lbl, llen + 1u);

        SimplogicNodeSnap* sn = &ctx->nodes[i];
        memset(sn, 0, sizeof(*sn));
        sn->id           = (int32_t)id;
        sn->kind         = k;
        sn->x            = nx;
        sn->y            = ny;
        sn->w            = w;
        sn->h            = h;
        sn->label_off    = lbl_tot;
        sn->label_len    = llen;
        sn->delay        = (int32_t)(delay < 0 ? 0 : delay);
        sn->clock_period = (int32_t)(cp < 1 ? 1 : cp);
        sn->ram_ro       = host_val_to_bool(&row[7]);
        sn->ram_addr12   = ram_addr12;
        sn->ram_radix    = (uint8_t)(rad_val >= 0 && rad_val <= 2 ? rad_val : 0);
        sn->in_count     = inc;
        sn->out_count    = outc;
        sn->pipe_len     = plen;

        if (sn->id > max_id && sn->id <= 65536)
            max_id = sn->id;

        lbl_tot += llen + 1u;
    }

    if (ic_meta) {
        for (size_t i = 0u; i < ic_meta->as.list.count; ++i) {
            const KmHostValue* entry = &ic_meta->as.list.items[i];
            if (entry->kind != KM_HOST_LIST || entry->as.list.count < 4u)
                continue;
            int64_t nidx = -1;
            if (!host_val_to_int(&entry->as.list.items[0], &nidx) || nidx < 0 || (size_t)nidx >= ncnt)
                continue;
            SimplogicNodeSnap* sn = &ctx->nodes[nidx];
            if (sn->kind != SL_KIND_IC)
                continue;
            const char* def_name =
                (entry->as.list.items[1].kind == KM_HOST_STRING && entry->as.list.items[1].as.string)
                    ? entry->as.list.items[1].as.string
                    : "IC";
            size_t dlen = strlen(def_name);
            if (!ensure_buf((void**)&ctx->label_buf, &ctx->label_cap, lbl_tot + dlen + 1u, sizeof(char))) {
                snprintf(err_buf, err_cap, "simplogic/sync-topology! ic def name OOM");
                return false;
            }
            memcpy(ctx->label_buf + lbl_tot, def_name, dlen + 1u);
            sn->ic_def_off = lbl_tot;
            sn->ic_def_len = dlen;
            lbl_tot += dlen + 1u;

            const KmHostValue* in_list  = &entry->as.list.items[2];
            const KmHostValue* out_list = &entry->as.list.items[3];
            size_t             ic_inc   = (in_list->kind == KM_HOST_LIST) ? in_list->as.list.count : 0u;
            size_t             ic_outc  = (out_list->kind == KM_HOST_LIST) ? out_list->as.list.count : 0u;
            if (ic_inc > 255u)
                ic_inc = 255u;
            if (ic_outc > 255u)
                ic_outc = 255u;

            if (!ensure_buf((void**)&ctx->pin_name_offs,
                            &ctx->pin_name_cap,
                            ctx->pin_name_count + ic_inc + ic_outc,
                            sizeof(size_t))) {
                snprintf(err_buf, err_cap, "simplogic/sync-topology! pin name OOM");
                return false;
            }

            sn->ic_in_names_off = ctx->pin_name_count;
            for (size_t p = 0u; p < ic_inc; ++p) {
                const KmHostValue* pv   = &in_list->as.list.items[p];
                const char*        pstr = (pv->kind == KM_HOST_STRING && pv->as.string) ? pv->as.string : "";
                size_t             plen = strlen(pstr);
                if (!ensure_buf((void**)&ctx->label_buf, &ctx->label_cap, lbl_tot + plen + 1u, sizeof(char))) {
                    snprintf(err_buf, err_cap, "simplogic/sync-topology! pin str OOM");
                    return false;
                }
                memcpy(ctx->label_buf + lbl_tot, pstr, plen + 1u);
                ctx->pin_name_offs[ctx->pin_name_count++] = lbl_tot;
                lbl_tot += plen + 1u;
            }

            sn->ic_out_names_off = ctx->pin_name_count;
            for (size_t p = 0u; p < ic_outc; ++p) {
                const KmHostValue* pv   = &out_list->as.list.items[p];
                const char*        pstr = (pv->kind == KM_HOST_STRING && pv->as.string) ? pv->as.string : "";
                size_t             plen = strlen(pstr);
                if (!ensure_buf((void**)&ctx->label_buf, &ctx->label_cap, lbl_tot + plen + 1u, sizeof(char))) {
                    snprintf(err_buf, err_cap, "simplogic/sync-topology! pin str OOM");
                    return false;
                }
                memcpy(ctx->label_buf + lbl_tot, pstr, plen + 1u);
                ctx->pin_name_offs[ctx->pin_name_count++] = lbl_tot;
                lbl_tot += plen + 1u;
            }

            sn->in_count  = (uint8_t)ic_inc;
            sn->out_count = (uint8_t)ic_outc;
            sn->w         = SIMPLOGIC_IC_NODE_WIDTH;
            sn->h         = simplogic_canvas_ic_height(sn->in_count, sn->out_count);
        }
    }

    for (size_t i = 0u; i < ncnt; ++i) {
        SimplogicNodeSnap* sn = &ctx->nodes[i];
        sn->in_off            = in_tot;
        sn->out_off           = out_tot;
        sn->pipe_off          = np_tot;
        in_tot += sn->in_count;
        out_tot += sn->out_count;
        np_tot += (size_t)sn->pipe_len;
    }
    ctx->label_len = lbl_tot;

    size_t lut_len = (size_t)(max_id + 1);
    if (!ensure_buf((void**)&ctx->node_lut, &ctx->node_lut_cap, lut_len, sizeof(int32_t))) {
        snprintf(err_buf, err_cap, "simplogic/sync-topology! lut OOM");
        return false;
    }
    ctx->node_lut_len = lut_len;
    for (size_t i = 0; i < lut_len; ++i)
        ctx->node_lut[i] = -1;
    for (size_t i = 0; i < ncnt; ++i) {
        int32_t nid = ctx->nodes[i].id;
        if (nid >= 0 && (size_t)nid < lut_len)
            ctx->node_lut[nid] = (int32_t)i;
    }

    for (size_t i = 0; i < pt_tot; ++i) {
        double px = 0.0, py = 0.0;
        if (!host_val_to_double(&wpts->as.list.items[i * 2u], &px) ||
            !host_val_to_double(&wpts->as.list.items[i * 2u + 1u], &py)) {
            snprintf(err_buf, err_cap, "simplogic/sync-topology! invalid point");
            return false;
        }
        ctx->wire_pts_x[i] = px;
        ctx->wire_pts_y[i] = py;
    }

    bool    all_ortho = true;
    size_t  pt_cursor = 0;
    int32_t max_wid   = 0;
    for (size_t i = 0; i < wcnt; ++i) {
        const KmHostValue* row = &wmeta->as.list.items[i * 7u];
        int64_t            id = 0, fn = 0, fp = 0, tn = 0, tp = 0, wd = 0, pc = 0;
        if (!host_val_to_int(&row[0], &id) || !host_val_to_int(&row[1], &fn) || !host_val_to_int(&row[2], &fp) ||
            !host_val_to_int(&row[3], &tn) || !host_val_to_int(&row[4], &tp) || !host_val_to_int(&row[5], &wd) ||
            !host_val_to_int(&row[6], &pc)) {
            snprintf(err_buf, err_cap, "simplogic/sync-topology! invalid wire entry");
            return false;
        }
        if (pc < 0 || pt_cursor + (size_t)pc > pt_tot) {
            snprintf(err_buf, err_cap, "simplogic/sync-topology! wire point count mismatch");
            return false;
        }

        SimplogicWireSnap* ws = &ctx->wires[i];
        ws->id                = (int32_t)id;
        if (ws->id > max_wid && ws->id <= 65536)
            max_wid = ws->id;
        ws->from_node = (int32_t)fn;
        ws->from_pin  = (int32_t)fp;
        ws->to_node   = (int32_t)tn;
        ws->to_pin    = (int32_t)tp;
        ws->delay     = (int32_t)(wd < 0 ? 0 : wd);
        ws->pt_off    = pt_cursor;
        ws->pt_count  = (size_t)pc;
        ws->pipe_off  = wp_tot;
        ws->signal    = false;
        wp_tot += (size_t)ws->delay;

        if (ws->pt_count < 2u)
            all_ortho = false;
        if (ws->pt_count > 0u) {
            const double* xs   = ctx->wire_pts_x + pt_cursor;
            const double* ys   = ctx->wire_pts_y + pt_cursor;
            double        minx = xs[0], miny = ys[0], maxx = xs[0], maxy = ys[0];
            double        total_len = 0.0;
            for (size_t k = 1; k < ws->pt_count; ++k) {
                if (xs[k] < minx)
                    minx = xs[k];
                if (xs[k] > maxx)
                    maxx = xs[k];
                if (ys[k] < miny)
                    miny = ys[k];
                if (ys[k] > maxy)
                    maxy = ys[k];
                double dx = xs[k] - xs[k - 1u];
                double dy = ys[k] - ys[k - 1u];
                if (fabs(dx) > 1e-4 && fabs(dy) > 1e-4)
                    all_ortho = false;
                total_len += sqrt(dx * dx + dy * dy);
            }
            ws->min_x     = minx;
            ws->min_y     = miny;
            ws->max_x     = maxx;
            ws->max_y     = maxy;
            ws->total_len = total_len;
        } else {
            ws->min_x = ws->min_y = ws->max_x = ws->max_y = ws->total_len = 0.0;
        }
        pt_cursor += (size_t)pc;
    }

    if (!ensure_buf((void**)&ctx->node_in_sigs, &ctx->in_sig_cap, in_tot, sizeof(bool)) ||
        !ensure_buf((void**)&ctx->node_out_sigs, &ctx->out_sig_cap, out_tot, sizeof(bool)) ||
        !ensure_buf((void**)&ctx->node_pipe_sigs, &ctx->node_pipe_cap, np_tot, sizeof(bool)) ||
        !ensure_buf((void**)&ctx->wire_pipe_sigs, &ctx->wire_pipe_cap, wp_tot, sizeof(bool)) ||
        !ensure_buf((void**)&ctx->pin_fan_counts, &ctx->pin_fan_cap, out_tot, sizeof(uint32_t))) {
        snprintf(err_buf, err_cap, "simplogic/sync-topology! signal buffer OOM");
        return false;
    }
    ctx->in_sig_count    = in_tot;
    ctx->out_sig_count   = out_tot;
    ctx->node_pipe_count = np_tot;
    ctx->wire_pipe_count = wp_tot;
    if (in_tot > 0)
        memset(ctx->node_in_sigs, 0, in_tot * sizeof(bool));
    if (out_tot > 0) {
        memset(ctx->node_out_sigs, 0, out_tot * sizeof(bool));
        memset(ctx->pin_fan_counts, 0, out_tot * sizeof(uint32_t));
    }
    if (np_tot > 0)
        memset(ctx->node_pipe_sigs, 0, np_tot * sizeof(bool));
    if (wp_tot > 0)
        memset(ctx->wire_pipe_sigs, 0, wp_tot * sizeof(bool));

    for (size_t i = 0; i < wcnt; ++i) {
        const SimplogicWireSnap* ws  = &ctx->wires[i];
        int32_t                  idx = find_node_index_by_id(ctx, ws->from_node);
        if (idx >= 0) {
            const SimplogicNodeSnap* sn = &ctx->nodes[idx];
            if (ws->from_pin >= 0 && ws->from_pin < sn->out_count) {
                ctx->pin_fan_counts[sn->out_off + (size_t)ws->from_pin]++;
            }
        }
    }

    for (size_t i = 0; i < ncnt; ++i) {
        const SimplogicNodeSnap* sn = &ctx->nodes[i];
        for (int32_t p = 0; p < (int32_t)sn->out_count; ++p) {
            if (ctx->pin_fan_counts[sn->out_off + (size_t)p] >= 2u) {
                if (!ensure_buf((void**)&ctx->junctions,
                                &ctx->junction_cap,
                                ctx->junction_count + 1u,
                                sizeof(SimplogicJunctionSnap))) {
                    snprintf(err_buf, err_cap, "simplogic/sync-topology! junction OOM");
                    return false;
                }
                double ox = 0.0, oy = 0.0;
                node_out_pin_local(sn->kind, sn->w, p, &ox, &oy);
                ctx->junctions[ctx->junction_count++] = (SimplogicJunctionSnap){
                    .node_idx = i,
                    .pin_idx  = p,
                    .wx       = sn->x + ox,
                    .wy       = sn->y + oy,
                };
            }
        }
    }

    size_t wlut_len = (size_t)(max_wid + 1);
    if (!ensure_buf((void**)&ctx->wire_lut, &ctx->wire_lut_cap, wlut_len, sizeof(int32_t))) {
        snprintf(err_buf, err_cap, "simplogic/sync-topology! wire lut OOM");
        return false;
    }
    ctx->wire_lut_len = wlut_len;
    for (size_t i = 0; i < wlut_len; ++i)
        ctx->wire_lut[i] = -1;
    for (size_t i = 0; i < wcnt; ++i) {
        int32_t wid = ctx->wires[i].id;
        if (wid >= 0 && (size_t)wid < wlut_len)
            ctx->wire_lut[wid] = (int32_t)i;
    }

    ctx->all_wires_orthogonal = all_ortho;
    *out                      = km_host_bool(all_ortho);
    return true;
}

static bool host_sync_signals(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || argc != 7 || argv[0].kind != KM_HOST_LIST || argv[1].kind != KM_HOST_LIST ||
        argv[2].kind != KM_HOST_LIST || argv[3].kind != KM_HOST_LIST || argv[4].kind != KM_HOST_LIST ||
        argv[5].kind != KM_HOST_LIST || argv[6].kind != KM_HOST_LIST) {
        snprintf(err_buf, err_cap, "simplogic/sync-signals! expects 7 lists/vectors");
        return false;
    }
    const KmHostValue* in_vecs   = &argv[0];
    const KmHostValue* out_vecs  = &argv[1];
    const KmHostValue* wsigs     = &argv[2];
    const KmHostValue* istates   = &argv[3];
    const KmHostValue* npipes    = &argv[4];
    const KmHostValue* wpipes    = &argv[5];
    const KmHostValue* rpreviews = &argv[6];

    size_t n_in = in_vecs->as.list.count < ctx->node_count ? in_vecs->as.list.count : ctx->node_count;
    for (size_t i = 0; i < n_in; ++i) {
        const KmHostValue* iv = &in_vecs->as.list.items[i];
        if (iv->kind != KM_HOST_LIST)
            continue;
        size_t off = ctx->nodes[i].in_off;
        size_t lim = iv->as.list.count < ctx->nodes[i].in_count ? iv->as.list.count : ctx->nodes[i].in_count;
        for (size_t k = 0; k < lim; ++k) {
            ctx->node_in_sigs[off + k] = host_val_to_bool(&iv->as.list.items[k]);
        }
    }

    size_t n_out = out_vecs->as.list.count < ctx->node_count ? out_vecs->as.list.count : ctx->node_count;
    for (size_t i = 0; i < n_out; ++i) {
        const KmHostValue* ov = &out_vecs->as.list.items[i];
        if (ov->kind != KM_HOST_LIST)
            continue;
        size_t off = ctx->nodes[i].out_off;
        size_t lim = ov->as.list.count < ctx->nodes[i].out_count ? ov->as.list.count : ctx->nodes[i].out_count;
        for (size_t k = 0; k < lim; ++k) {
            ctx->node_out_sigs[off + k] = host_val_to_bool(&ov->as.list.items[k]);
        }
    }

    size_t n_w = wsigs->as.list.count < ctx->wire_count ? wsigs->as.list.count : ctx->wire_count;
    for (size_t i = 0; i < n_w; ++i) {
        ctx->wires[i].signal = host_val_to_bool(&wsigs->as.list.items[i]);
    }

    for (size_t i = 0; i + 1u < istates->as.list.count; i += 2u) {
        int64_t idx = -1;
        if (host_val_to_int(&istates->as.list.items[i], &idx) && idx >= 0 && (size_t)idx < ctx->node_count) {
            ctx->nodes[idx].state_bit = host_val_to_bool(&istates->as.list.items[i + 1u]);
        }
    }

    for (size_t i = 0; i + 1u < npipes->as.list.count;) {
        int64_t idx = -1, plen = 0;
        if (!host_val_to_int(&npipes->as.list.items[i], &idx) ||
            !host_val_to_int(&npipes->as.list.items[i + 1u], &plen) || plen < 0) {
            break;
        }
        i += 2u;
        size_t count = (size_t)plen;
        if (i + count > npipes->as.list.count)
            break;
        if (idx >= 0 && (size_t)idx < ctx->node_count) {
            const SimplogicNodeSnap* sn  = &ctx->nodes[idx];
            size_t                   lim = count < (size_t)sn->pipe_len ? count : (size_t)sn->pipe_len;
            for (size_t k = 0; k < lim; ++k) {
                ctx->node_pipe_sigs[sn->pipe_off + k] = host_val_to_bool(&npipes->as.list.items[i + k]);
            }
        }
        i += count;
    }

    for (size_t i = 0; i + 1u < wpipes->as.list.count;) {
        int64_t idx = -1, plen = 0;
        if (!host_val_to_int(&wpipes->as.list.items[i], &idx) ||
            !host_val_to_int(&wpipes->as.list.items[i + 1u], &plen) || plen < 0) {
            break;
        }
        i += 2u;
        size_t count = (size_t)plen;
        if (i + count > wpipes->as.list.count)
            break;
        if (idx >= 0 && (size_t)idx < ctx->wire_count) {
            const SimplogicWireSnap* ws  = &ctx->wires[idx];
            size_t                   lim = count < (size_t)ws->delay ? count : (size_t)ws->delay;
            for (size_t k = 0; k < lim; ++k) {
                ctx->wire_pipe_sigs[ws->pipe_off + k] = host_val_to_bool(&wpipes->as.list.items[i + k]);
            }
        }
        i += count;
    }

    for (size_t i = 0; i + 5u < rpreviews->as.list.count; i += 6u) {
        int64_t idx = -1, addr = 0, w0 = 0, w1 = 0, w2 = 0, w3 = 0;
        if (host_val_to_int(&rpreviews->as.list.items[i], &idx) && idx >= 0 && (size_t)idx < ctx->node_count &&
            host_val_to_int(&rpreviews->as.list.items[i + 1u], &addr) &&
            host_val_to_int(&rpreviews->as.list.items[i + 2u], &w0) &&
            host_val_to_int(&rpreviews->as.list.items[i + 3u], &w1) &&
            host_val_to_int(&rpreviews->as.list.items[i + 4u], &w2) &&
            host_val_to_int(&rpreviews->as.list.items[i + 5u], &w3)) {
            SimplogicNodeSnap* sn        = &ctx->nodes[idx];
            uint16_t           addr_mask = sn->ram_addr12 ? 0x0FFFu : 0x00FFu;
            sn->ram_addr                 = (uint16_t)(addr & addr_mask);
            sn->ram_words[0]             = (uint16_t)(w0 & 0xFFFF);
            sn->ram_words[1]             = (uint16_t)(w1 & 0xFFFF);
            sn->ram_words[2]             = (uint16_t)(w2 & 0xFFFF);
            sn->ram_words[3]             = (uint16_t)(w3 & 0xFFFF);
        }
    }

    *out = km_host_bool(true);
    return true;
}

static bool host_draw_canvas(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->engine || argc != 22 || argv[7].kind != KM_HOST_LIST || argv[16].kind != KM_HOST_LIST) {
        snprintf(err_buf, err_cap, "simplogic/draw-canvas! expects 22 arguments");
        return false;
    }

    double  cx = 0, cy = 0, cw = 0, ch = 0, cam_x = 0, cam_y = 0, cam_zoom = 1.0;
    int64_t sel_wire_id = -1, hover_wire_id = -1, hover_pin_node = -1, hover_pin_dir = -1, hover_pin_idx = -1;
    int64_t drag_mode = 0, drag_wire_id = -1, drag_handle_seg = 0;
    double  mx0 = 0, my0 = 0, mx1 = 0, my1 = 0;

    if (!host_val_to_double(&argv[0], &cx) || !host_val_to_double(&argv[1], &cy) ||
        !host_val_to_double(&argv[2], &cw) || !host_val_to_double(&argv[3], &ch) ||
        !host_val_to_double(&argv[4], &cam_x) || !host_val_to_double(&argv[5], &cam_y) ||
        !host_val_to_double(&argv[6], &cam_zoom) || !host_val_to_int(&argv[8], &sel_wire_id) ||
        !host_val_to_int(&argv[9], &hover_wire_id) || !host_val_to_int(&argv[10], &hover_pin_node) ||
        !host_val_to_int(&argv[11], &hover_pin_dir) || !host_val_to_int(&argv[12], &hover_pin_idx) ||
        !host_val_to_int(&argv[13], &drag_mode) || !host_val_to_int(&argv[14], &drag_wire_id) ||
        !host_val_to_int(&argv[15], &drag_handle_seg) || !host_val_to_double(&argv[18], &mx0) ||
        !host_val_to_double(&argv[19], &my0) || !host_val_to_double(&argv[20], &mx1) ||
        !host_val_to_double(&argv[21], &my1)) {
        snprintf(err_buf, err_cap, "simplogic/draw-canvas! invalid scalar argument");
        return false;
    }
    bool marquee_active = host_val_to_bool(&argv[17]);
    if (cam_zoom <= 1e-6)
        cam_zoom = 1e-6;

    ctx->sel_stamp_cur++;
    if (ctx->sel_stamp_cur == 0 && ctx->sel_stamps && ctx->node_count > 0) {
        memset(ctx->sel_stamps, 0, ctx->node_count * sizeof(uint32_t));
        ctx->sel_stamp_cur = 1;
    }
    const KmHostValue* sel_nodes = &argv[7];
    for (size_t i = 0; i < sel_nodes->as.list.count; ++i) {
        int64_t sid = -1;
        if (host_val_to_int(&sel_nodes->as.list.items[i], &sid)) {
            int32_t idx = find_node_index_by_id(ctx, (int32_t)sid);
            if (idx >= 0 && (size_t)idx < ctx->node_count)
                ctx->sel_stamps[idx] = ctx->sel_stamp_cur;
        }
    }

    KmDrawList* dl = &ctx->engine->draw;

    /* Canvas background & clip */
    km_draw_rect(dl, (KmRect){(float)cx, (float)cy, (float)cw, (float)ch}, km_color_rgba(20, 24, 34, 255));
    km_draw_push_clip(dl, (KmRect){(float)cx, (float)cy, (float)cw, (float)ch});

    /* Grid */
    double step = cam_zoom < 0.55 ? 100.0 : 20.0;
    double wx0  = screen_to_world_x(cx, cam_x, cam_zoom, cx);
    double wy0  = screen_to_world_y(cy, cam_y, cam_zoom, cy);
    double wx1  = screen_to_world_x(cx, cam_x, cam_zoom, cx + cw);
    double wy1  = screen_to_world_y(cy, cam_y, cam_zoom, cy + ch);
    double gx0  = floor(wx0 / step) * step;
    double gy0  = floor(wy0 / step) * step;

    for (int g = 0; g < 240; ++g) {
        double x = gx0 + (double)g * step;
        if (x > wx1)
            break;
        float     sx    = (float)world_to_screen_x(cx, cam_x, cam_zoom, x);
        long long rx    = llround(x);
        bool      major = llabs(rx % 100LL) < 1LL;
        km_draw_line(dl,
                     sx,
                     (float)cy,
                     sx,
                     (float)(cy + ch),
                     1.0f,
                     major ? km_color_rgba(38, 46, 66, 255) : km_color_rgba(27, 32, 45, 255));
    }
    for (int g = 0; g < 240; ++g) {
        double y = gy0 + (double)g * step;
        if (y > wy1)
            break;
        float     sy    = (float)world_to_screen_y(cy, cam_y, cam_zoom, y);
        long long ry    = llround(y);
        bool      major = llabs(ry % 100LL) < 1LL;
        km_draw_line(dl,
                     (float)cx,
                     sy,
                     (float)(cx + cw),
                     sy,
                     1.0f,
                     major ? km_color_rgba(38, 46, 66, 255) : km_color_rgba(27, 32, 45, 255));
    }
    float ox = (float)world_to_screen_x(cx, cam_x, cam_zoom, 0.0);
    float oy = (float)world_to_screen_y(cy, cam_y, cam_zoom, 0.0);
    km_draw_line(dl, ox, (float)cy, ox, (float)(cy + ch), 1.2f, km_color_rgba(58, 72, 104, 255));
    km_draw_line(dl, (float)cx, oy, (float)(cx + cw), oy, 1.2f, km_color_rgba(58, 72, 104, 255));

    double margin = 24.0 / cam_zoom;
    double cwx0   = wx0 - margin;
    double cwy0   = wy0 - margin;
    double cwx1   = wx1 + margin;
    double cwy1   = wy1 + margin;

    /* Visible wires */
    for (size_t i = 0; i < ctx->wire_count; ++i) {
        const SimplogicWireSnap* w = &ctx->wires[i];
        if (w->pt_count == 0u || w->min_x > cwx1 || w->max_x < cwx0 || w->min_y > cwy1 || w->max_y < cwy0)
            continue;
        bool          sel   = (sel_wire_id >= 0 && sel_wire_id == w->id);
        bool          hov   = (hover_wire_id >= 0 && hover_wire_id == w->id);
        double        thick = fmax(1.5, ((sel || hov) ? 3.2 : 2.4) * cam_zoom);
        const double* xs    = ctx->wire_pts_x + w->pt_off;
        const double* ys    = ctx->wire_pts_y + w->pt_off;

        if (w->signal) {
            draw_polyline_pts(dl,
                              xs,
                              ys,
                              w->pt_count,
                              cx,
                              cy,
                              cam_x,
                              cam_y,
                              cam_zoom,
                              thick + 4.0 * cam_zoom,
                              km_color_rgba(46, 235, 168, 55));
        }
        if (sel) {
            draw_polyline_pts(dl,
                              xs,
                              ys,
                              w->pt_count,
                              cx,
                              cy,
                              cam_x,
                              cam_y,
                              cam_zoom,
                              thick + 3.0 * cam_zoom,
                              km_color_rgba(255, 204, 72, 160));
        }
        draw_polyline_pts(dl, xs, ys, w->pt_count, cx, cy, cam_x, cam_y, cam_zoom, thick, sig_color(w->signal));

        if (w->delay > 0) {
            double mid_x = 0.0, mid_y = 0.0;
            wire_point_at_fraction(ctx, w, 0.5, &mid_x, &mid_y);
            float msx = (float)world_to_screen_x(cx, cam_x, cam_zoom, mid_x);
            float msy = (float)world_to_screen_y(cy, cam_y, cam_zoom, mid_y);
            km_draw_rect(dl, (KmRect){msx - 14.0f, msy - 18.0f, 28.0f, 13.0f}, km_color_rgba(24, 30, 44, 230));
            km_draw_rect_lines(
                dl, (KmRect){msx - 14.0f, msy - 18.0f, 28.0f, 13.0f}, 1.0f, km_color_rgba(245, 170, 66, 255));
            char dbuf[32];
            snprintf(dbuf, sizeof(dbuf), "d:%d", w->delay);
            km_draw_text(dl, dbuf, msx - 11.0f, msy - 15.0f, 1.0f, km_color_rgba(255, 215, 120, 255));
            float pip_r = fmaxf(2.5f, (float)(3.6 * cam_zoom));
            for (int32_t idx = 0; idx < w->delay; ++idx) {
                double frac = (double)(idx + 1) / (double)(w->delay + 1);
                double pxw = 0.0, pyw = 0.0;
                wire_point_at_fraction(ctx, w, frac, &pxw, &pyw);
                float px = (float)world_to_screen_x(cx, cam_x, cam_zoom, pxw);
                float py = (float)world_to_screen_y(cy, cam_y, cam_zoom, pyw);
                bool  on = ctx->wire_pipe_sigs[w->pipe_off + (size_t)idx];
                km_draw_circle(
                    dl, px, py, pip_r, on ? km_color_rgba(255, 220, 80, 255) : km_color_rgba(48, 56, 78, 255));
            }
        }

        if (sel || hov || (drag_mode == SL_DRAG_WIRE_HANDLE && drag_wire_id == w->id)) {
            for (size_t sidx = 0; sidx + 1u < w->pt_count; ++sidx) {
                double dx = fabs(xs[sidx + 1u] - xs[sidx]);
                double dy = fabs(ys[sidx + 1u] - ys[sidx]);
                if (dx <= 1e-4 && dy <= 1e-4)
                    continue;
                bool  horiz = dx >= dy;
                float hx    = (float)world_to_screen_x(cx, cam_x, cam_zoom, 0.5 * (xs[sidx] + xs[sidx + 1u]));
                float hy    = (float)world_to_screen_y(cy, cam_y, cam_zoom, 0.5 * (ys[sidx] + ys[sidx + 1u]));
                bool  active =
                    (drag_mode == SL_DRAG_WIRE_HANDLE && drag_wire_id == w->id && drag_handle_seg == (int64_t)sidx);
                float rad = active ? 6.5f : 5.2f;
                km_draw_circle(
                    dl, hx, hy, rad, active ? km_color_rgba(255, 220, 90, 255) : km_color_rgba(245, 185, 66, 255));
                km_draw_circle_lines(dl, hx, hy, rad, 1.3f, km_color_rgba(18, 22, 32, 255));
                if (horiz) {
                    km_draw_line(dl, hx, hy - 2.5f, hx, hy + 2.5f, 1.4f, km_color_rgba(18, 22, 32, 255));
                } else {
                    km_draw_line(dl, hx - 2.5f, hy, hx + 2.5f, hy, 1.4f, km_color_rgba(18, 22, 32, 255));
                }
            }
        }
    }

    /* Fan-out junction dots */
    float jdot_r = fmaxf(3.5f, (float)(4.8 * cam_zoom));
    for (size_t i = 0; i < ctx->junction_count; ++i) {
        const SimplogicJunctionSnap* j = &ctx->junctions[i];
        if (j->wx < cwx0 || j->wx > cwx1 || j->wy < cwy0 || j->wy > cwy1)
            continue;
        float sx  = (float)world_to_screen_x(cx, cam_x, cam_zoom, j->wx);
        float sy  = (float)world_to_screen_y(cy, cam_y, cam_zoom, j->wy);
        bool  sig = ctx->node_out_sigs[ctx->nodes[j->node_idx].out_off + (size_t)j->pin_idx];
        km_draw_circle(dl, sx, sy, jdot_r, sig_color(sig));
    }

    /* Visible nodes */
    float zf = (float)cam_zoom;
    for (size_t i = 0; i < ctx->node_count; ++i) {
        const SimplogicNodeSnap* n = &ctx->nodes[i];
        if (n->x > cwx1 || (n->x + n->w) < cwx0 || n->y > cwy1 || (n->y + n->h) < cwy0)
            continue;
        float sx     = (float)world_to_screen_x(cx, cam_x, cam_zoom, n->x);
        float sy     = (float)world_to_screen_y(cy, cam_y, cam_zoom, n->y);
        float sw     = (float)(n->w * cam_zoom);
        float sh     = (float)(n->h * cam_zoom);
        bool  sel    = (ctx->sel_stamps && ctx->sel_stamps[i] == ctx->sel_stamp_cur);
        bool  ram    = (n->kind == SL_KIND_RAM);
        bool  ram_ro = ram && n->ram_ro;
        bool  ram_we = ram && !ram_ro && n->in_count > 24 && ctx->node_in_sigs[n->in_off + 24u];
        bool  is_ic  = (n->kind == SL_KIND_IC);
        bool  is_dff = (n->kind == SL_KIND_DFF);
        bool  high   = false;
        if (n->kind == SL_KIND_OUTPUT) {
            high = (n->in_count > 0) && ctx->node_in_sigs[n->in_off];
        } else if (ram) {
            high = ram_we || (n->ram_words[0] > 0);
        } else if (is_ic) {
            for (uint8_t p = 0u; p < n->out_count; ++p) {
                if (ctx->node_out_sigs[n->out_off + p]) {
                    high = true;
                    break;
                }
            }
        } else if (n->out_count > 0) {
            high = ctx->node_out_sigs[n->out_off];
        }

        KmColor fill = km_color_rgba(30, 36, 50, 245);
        if (n->kind == SL_KIND_DELAY)
            fill = km_color_rgba(42, 34, 40, 245);
        else if (is_dff)
            fill = km_color_rgba(26, 36, 56, 245);
        else if (is_ic)
            fill = km_color_rgba(20, 26, 40, 250);
        else if (ram_ro)
            fill = km_color_rgba(44, 30, 56, 245);
        else if (ram)
            fill = km_color_rgba(24, 44, 52, 245);
        km_draw_rect(dl, (KmRect){sx, sy, sw, sh}, fill);

        KmColor border = km_color_rgba(84, 96, 124, 255);
        if (sel) {
            border = km_color_rgba(255, 209, 102, 255);
        } else if (is_ic) {
            border = high ? km_color_rgba(56, 232, 184, 255) : km_color_rgba(82, 178, 248, 255);
        } else if (ram_ro) {
            border = high ? km_color_rgba(235, 170, 78, 255) : km_color_rgba(150, 105, 210, 255);
        } else if (ram) {
            if (ram_we)
                border = km_color_rgba(255, 185, 72, 255);
            else if (high)
                border = km_color_rgba(72, 218, 220, 255);
            else
                border = km_color_rgba(80, 165, 190, 255);
        } else if (high) {
            border = km_color_rgba(46, 215, 160, 255);
        }
        km_draw_rect_lines(dl, (KmRect){sx, sy, sw, sh}, sel ? 2.2f : ((ram || is_ic) ? 1.7f : 1.2f), border);

        switch (n->kind) {
        case SL_KIND_INPUT: {
            KmRect box = {sx + 8.0f * zf, sy + 8.0f * zf, 32.0f * zf, 24.0f * zf};
            km_draw_rect(dl, box, high ? km_color_rgba(38, 210, 148, 255) : km_color_rgba(46, 52, 68, 255));
            km_draw_rect_lines(dl, box, 1.0f, km_color_rgba(210, 225, 240, 200));
            break;
        }
        case SL_KIND_OUTPUT: {
            float lx  = sx + 56.0f * zf;
            float ly  = sy + 20.0f * zf;
            float rad = 10.0f * zf;
            if (high)
                km_draw_circle(dl, lx, ly, 15.0f * zf, km_color_rgba(46, 245, 168, 70));
            km_draw_circle(dl, lx, ly, rad, high ? km_color_rgba(52, 245, 170, 255) : km_color_rgba(44, 50, 64, 255));
            km_draw_circle_lines(dl, lx, ly, rad, 1.3f, km_color_rgba(200, 220, 245, 220));
            break;
        }
        case SL_KIND_CLOCK: {
            float   cx0 = sx + 18.0f * zf;
            float   cy0 = sy + 20.0f * zf;
            KmColor cc  = km_color_rgba(92, 184, 255, 255);
            km_draw_line(dl, cx0 - 8.0f * zf, cy0 + 5.0f * zf, cx0 - 2.0f * zf, cy0 + 5.0f * zf, 1.5f, cc);
            km_draw_line(dl, cx0 - 2.0f * zf, cy0 + 5.0f * zf, cx0 - 2.0f * zf, cy0 - 5.0f * zf, 1.5f, cc);
            km_draw_line(dl, cx0 - 2.0f * zf, cy0 - 5.0f * zf, cx0 + 5.0f * zf, cy0 - 5.0f * zf, 1.5f, cc);
            break;
        }
        case SL_KIND_DELAY: {
            KmColor tc = high ? km_color_rgba(255, 95, 45, 255) : km_color_rgba(180, 45, 45, 255);
            km_draw_line(dl,
                         sx + 12.0f * zf,
                         sy + 20.0f * zf,
                         sx + 68.0f * zf,
                         sy + 20.0f * zf,
                         fmaxf(2.0f, 3.0f * zf),
                         km_color_rgba(155, 44, 44, 255));
            km_draw_circle(dl, sx + 20.0f * zf, sy + 20.0f * zf, 4.5f * zf, tc);
            km_draw_circle(dl, sx + 60.0f * zf, sy + 20.0f * zf, 4.5f * zf, tc);
            break;
        }
        case SL_KIND_NOT:
        case SL_KIND_NAND:
        case SL_KIND_NOR:
        case SL_KIND_XNOR: {
            double ox_l = 0.0, oy_l = 0.0;
            node_out_pin_local(n->kind, n->w, 0, &ox_l, &oy_l);
            float bx = sx + sw - 3.5f * zf;
            float by = sy + (float)oy_l * zf;
            km_draw_circle(dl, bx, by, 3.5f * zf, km_color_rgba(30, 36, 50, 255));
            km_draw_circle_lines(dl, bx, by, 3.5f * zf, 1.2f, km_color_rgba(190, 215, 245, 255));
            break;
        }
        case SL_KIND_MUX2:
        case SL_KIND_MUX4: {
            float   x0     = sx + 14.0f * zf;
            float   x1     = sx + sw - 14.0f * zf;
            float   y0     = sy + 8.0f * zf;
            float   y1     = sy + sh - 8.0f * zf;
            float   in_pad = 14.0f * zf;
            KmColor mc     = km_color_rgba(120, 155, 215, 180);
            km_draw_line(dl, x0, y0, x1, y0 + in_pad, 1.2f, mc);
            km_draw_line(dl, x1, y0 + in_pad, x1, y1 - in_pad, 1.2f, mc);
            km_draw_line(dl, x1, y1 - in_pad, x0, y1, 1.2f, mc);
            km_draw_line(dl, x0, y1, x0, y0, 1.2f, mc);
            break;
        }
        case SL_KIND_RAM: {
            float bx = sx + 32.0f * zf;
            float by = sy + 34.0f * zf;
            float bw = 116.0f * zf;
            float bh = (cam_zoom >= 0.55 ? 114.0f : 34.0f) * zf;
            km_draw_rect(dl,
                         (KmRect){bx, by, bw, bh},
                         ram_ro ? km_color_rgba(22, 16, 32, 232) : km_color_rgba(14, 24, 30, 232));
            km_draw_rect_lines(dl,
                               (KmRect){bx, by, bw, bh},
                               1.0f,
                               ram_ro ? km_color_rgba(165, 118, 220, 220) : km_color_rgba(82, 175, 198, 220));
            if (cam_zoom >= 0.32) {
                char     hdr[32];
                char     word_buf[24];
                uint32_t addr_mask = n->ram_addr12 ? 0x0FFFu : 0x00FFu;
                snprintf(hdr,
                         sizeof(hdr),
                         n->ram_addr12 ? "[%03X] %s %s" : "[%02X] %s %s",
                         (unsigned)((uint32_t)n->ram_addr & addr_mask),
                         ram_ro ? "RO" : (ram_we ? "WE" : "RD"),
                         radix_label_str(n->ram_radix));
                format_mem_word(n->ram_words[0], n->ram_radix, word_buf);
                float ts = fmaxf(1.0f, zf);
                km_draw_text(dl, hdr, bx + 5.0f * zf, by + 5.0f * zf, ts, km_color_rgba(180, 218, 238, 240));
                km_draw_text(dl, word_buf, bx + 5.0f * zf, by + 19.0f * zf, ts, km_color_rgba(255, 215, 115, 255));
            }
            if (cam_zoom >= 0.65) {
                uint32_t addr_mask = n->ram_addr12 ? 0x0FFFu : 0x00FFu;
                for (int k = 1; k <= 3; ++k) {
                    uint32_t na = ((uint32_t)n->ram_addr + (uint32_t)k) & addr_mask;
                    char     word_buf[24];
                    char     line_buf[48];
                    format_mem_word(n->ram_words[k], n->ram_radix, word_buf);
                    if (n->ram_radix == SL_RADIX_BIN) {
                        snprintf(line_buf, sizeof(line_buf), "%.23s", word_buf);
                    } else {
                        snprintf(line_buf,
                                 sizeof(line_buf),
                                 n->ram_addr12 ? "[%03X] %.20s" : "[%02X] %.20s",
                                 (unsigned)na,
                                 word_buf);
                    }
                    km_draw_text(dl,
                                 line_buf,
                                 bx + 5.0f * zf,
                                 by + (22.0f + (float)k * 18.0f) * zf,
                                 1.0f,
                                 km_color_rgba(168, 186, 208, 210));
                }
            }
            break;
        }
        case SL_KIND_DFF: {
            float   cy_clk = sy + 60.0f * zf;
            KmColor cc     = km_color_rgba(120, 195, 255, 235);
            km_draw_line(dl, sx + 1.0f, cy_clk - 5.0f * zf, sx + 8.0f * zf, cy_clk, 1.3f, cc);
            km_draw_line(dl, sx + 8.0f * zf, cy_clk, sx + 1.0f, cy_clk + 5.0f * zf, 1.3f, cc);
            break;
        }
        case SL_KIND_IC: {
            float hdr_h = 26.0f * zf;
            /* Distinct IC package header bar */
            km_draw_rect(dl,
                         (KmRect){sx + 1.0f, sy + 1.0f, fmaxf(1.0f, sw - 2.0f), fmaxf(1.0f, hdr_h - 1.0f)},
                         km_color_rgba(30, 52, 86, 255));
            km_draw_line(dl, sx + 1.0f, sy + hdr_h, sx + sw - 1.0f, sy + hdr_h, 1.2f, border);
            /* Subtle inner package frame */
            if (sw > 12.0f && sh > hdr_h + 10.0f) {
                km_draw_rect_lines(dl,
                                   (KmRect){sx + 3.0f * zf,
                                            sy + hdr_h + 3.0f * zf,
                                            fmaxf(1.0f, sw - 6.0f * zf),
                                            fmaxf(1.0f, sh - hdr_h - 6.0f * zf)},
                                   1.0f,
                                   km_color_rgba(52, 74, 108, 175));
            }
            /* Classic DIP IC orientation notch at top center */
            km_draw_push_clip(dl, (KmRect){sx, sy, sw, hdr_h});
            float notch_r = fmaxf(3.0f, 6.5f * zf);
            float notch_x = sx + 0.5f * sw;
            km_draw_circle(dl, notch_x, sy + 1.0f, notch_r, km_color_rgba(20, 24, 34, 255));
            km_draw_circle_lines(dl, notch_x, sy + 1.0f, notch_r, 1.2f, border);
            km_draw_pop_clip(dl);
            /* Pin-1 dot indicator */
            km_draw_circle(
                dl, sx + 8.0f * zf, sy + hdr_h + 7.0f * zf, fmaxf(1.5f, 2.2f * zf), km_color_rgba(92, 200, 255, 220));
            /* Subtle IC badge at bottom center */
            if (cam_zoom >= 0.65 && n->ic_def_len > 0u) {
                const char* raw_lbl = ctx->label_buf + n->label_off;
                const char* def_lbl = ctx->label_buf + n->ic_def_off;
                char        sub_buf[64];
                if (strcmp(raw_lbl, def_lbl) != 0) {
                    snprintf(sub_buf, sizeof(sub_buf), "[%.48s]", def_lbl);
                } else {
                    snprintf(sub_buf, sizeof(sub_buf), "IC");
                }
                KmVec2 ssz = km_measure_text(sub_buf, 1.0f);
                if (ssz.x < sw - 12.0f) {
                    km_draw_text(dl,
                                 sub_buf,
                                 sx + 0.5f * (sw - ssz.x),
                                 sy + sh - 12.0f * zf,
                                 1.0f,
                                 km_color_rgba(128, 176, 224, 210));
                }
            }
            break;
        }
        default:
            break;
        }

        if (cam_zoom >= 0.35) {
            float       tscale = is_ic ? fmaxf(1.0f, fminf(1.5f, 1.15f * zf)) : fmaxf(1.0f, fminf(2.0f, 1.35f * zf));
            const char* raw    = ctx->label_buf + n->label_off;
            char        lbuf[128];
            const char* lbl = raw;
            if (n->kind == SL_KIND_CLOCK) {
                snprintf(lbuf, sizeof(lbuf), "CLK P:%d", n->clock_period);
                lbl = lbuf;
            } else if (n->kind == SL_KIND_INPUT) {
                snprintf(lbuf, sizeof(lbuf), "%.96s:%c", raw, n->state_bit ? '1' : '0');
                lbl = lbuf;
            } else if (ram_ro) {
                snprintf(lbuf, sizeof(lbuf), "%.96s [RO]", raw);
                lbl = lbuf;
            }
            if (is_ic) {
                km_draw_push_clip(dl, (KmRect){sx + 4.0f, sy + 2.0f, fmaxf(1.0f, sw - 8.0f), 23.0f * zf});
                km_draw_text(dl, lbl, sx + 8.0f * zf, sy + 9.0f * zf, tscale, km_color_rgba(235, 245, 255, 255));
                km_draw_pop_clip(dl);
            } else {
                km_draw_text(dl, lbl, sx + 10.0f * zf, sy + 6.0f * zf, tscale, km_color_rgba(232, 238, 248, 255));
            }
        }

        if (n->delay > 0 && cam_zoom >= 0.5) {
            char dbuf[32];
            snprintf(dbuf, sizeof(dbuf), "d:%d", n->delay);
            km_draw_text(dl, dbuf, sx + 6.0f * zf, sy + sh - 11.0f * zf, 1.0f, km_color_rgba(255, 206, 112, 235));
            for (int32_t idx = 0; idx < n->pipe_len; ++idx) {
                bool on = ctx->node_pipe_sigs[n->pipe_off + (size_t)idx];
                km_draw_circle(dl,
                               sx + (32.0f + (float)idx * 9.0f) * zf,
                               sy + sh - 6.5f * zf,
                               2.8f * zf,
                               on ? km_color_rgba(255, 200, 72, 255) : km_color_rgba(62, 72, 95, 255));
            }
        }

        bool show_in_names = (is_ic && cam_zoom >= 0.55) ||
                             ((n->kind == SL_KIND_DFF || n->kind == SL_KIND_MUX2 || n->kind == SL_KIND_MUX4 ||
                               n->kind == SL_KIND_DEC2 || n->kind == SL_KIND_DEC3 || n->kind == SL_KIND_RAM) &&
                              cam_zoom >= 0.7);
        for (int32_t p = 0; p < (int32_t)n->in_count; ++p) {
            double lx = 0.0, ly = 0.0;
            node_in_pin_local(n->kind, p, &lx, &ly);
            float px  = (float)world_to_screen_x(cx, cam_x, cam_zoom, n->x + lx);
            float py  = (float)world_to_screen_y(cy, cam_y, cam_zoom, n->y + ly);
            bool  sig = ctx->node_in_sigs[n->in_off + (size_t)p];
            bool  hov = (hover_pin_node == n->id && hover_pin_dir == 0 && hover_pin_idx == p);
            float rad = fmaxf(3.0f, (hov ? 6.2f : 4.6f) * zf);
            if (is_ic) {
                km_draw_line(dl, px, py, px + 6.0f * zf, py, fmaxf(1.5f, 2.0f * zf), sig_color(sig));
            }
            km_draw_circle(dl, px, py, rad, sig_color(sig));
            if (hov || cam_zoom >= 0.45) {
                km_draw_circle_lines(
                    dl, px, py, rad, 1.1f, hov ? km_color_rgba(255, 230, 100, 255) : km_color_rgba(18, 22, 32, 255));
            }
            if (show_in_names) {
                const char* pname = node_in_pin_name(ctx, n, p);
                if (pname[0] != '\0') {
                    km_draw_text(dl,
                                 pname,
                                 px + (is_ic ? 9.0f : 6.0f),
                                 py - 4.0f,
                                 1.0f,
                                 is_ic ? km_color_rgba(195, 218, 245, 235) : km_color_rgba(175, 190, 218, 220));
                }
            }
        }

        bool show_out_names = (is_ic && cam_zoom >= 0.55) || ((n->kind == SL_KIND_DFF || n->kind == SL_KIND_DEC2 ||
                                                               n->kind == SL_KIND_DEC3 || n->kind == SL_KIND_RAM) &&
                                                              cam_zoom >= 0.7);
        for (int32_t p = 0; p < (int32_t)n->out_count; ++p) {
            double lx = 0.0, ly = 0.0;
            node_out_pin_local(n->kind, n->w, p, &lx, &ly);
            float px  = (float)world_to_screen_x(cx, cam_x, cam_zoom, n->x + lx);
            float py  = (float)world_to_screen_y(cy, cam_y, cam_zoom, n->y + ly);
            bool  sig = ctx->node_out_sigs[n->out_off + (size_t)p];
            bool  hov = (hover_pin_node == n->id && hover_pin_dir == 1 && hover_pin_idx == p);
            float rad = fmaxf(3.0f, (hov ? 6.2f : 4.6f) * zf);
            if (is_ic) {
                km_draw_line(dl, px - 6.0f * zf, py, px, py, fmaxf(1.5f, 2.0f * zf), sig_color(sig));
            }
            km_draw_circle(dl, px, py, rad, sig_color(sig));
            if (hov || cam_zoom >= 0.45) {
                km_draw_circle_lines(
                    dl, px, py, rad, 1.1f, hov ? km_color_rgba(255, 230, 100, 255) : km_color_rgba(18, 22, 32, 255));
            }
            if (show_out_names) {
                const char* oname = node_out_pin_name(ctx, n, p);
                if (oname[0] != '\0') {
                    KmVec2 tsz  = km_measure_text(oname, 1.0f);
                    float  xoff = tsz.x + (is_ic ? 10.0f : 7.0f);
                    km_draw_text(dl,
                                 oname,
                                 px - xoff,
                                 py - 4.0f,
                                 1.0f,
                                 is_ic ? km_color_rgba(195, 218, 245, 235) : km_color_rgba(175, 190, 218, 220));
                }
            }
        }
    }

    /* Live wire creation preview */
    const KmHostValue* ppts = &argv[16];
    if (ppts->as.list.count >= 4u && ppts->as.list.count % 2u == 0u) {
        size_t  pc       = ppts->as.list.count / 2u;
        double  thick    = fmax(2.0, 2.6 * cam_zoom);
        KmColor prev_col = km_color_rgba(92, 204, 255, 220);
        double  prev_sx = 0.0, prev_sy = 0.0;
        for (size_t i = 0; i < pc; ++i) {
            double wx = 0.0, wy = 0.0;
            if (!host_val_to_double(&ppts->as.list.items[i * 2u], &wx) ||
                !host_val_to_double(&ppts->as.list.items[i * 2u + 1u], &wy))
                break;
            double sx = world_to_screen_x(cx, cam_x, cam_zoom, wx);
            double sy = world_to_screen_y(cy, cam_y, cam_zoom, wy);
            if (i > 0u) {
                km_draw_line(dl, (float)prev_sx, (float)prev_sy, (float)sx, (float)sy, (float)thick, prev_col);
                if (thick > 2.2)
                    km_draw_circle(dl, (float)sx, (float)sy, (float)(0.5 * thick), prev_col);
            }
            prev_sx = sx;
            prev_sy = sy;
        }
    }

    /* Marquee box preview */
    if (marquee_active) {
        double minx = mx0 < mx1 ? mx0 : mx1;
        double miny = my0 < my1 ? my0 : my1;
        double maxx = mx0 > mx1 ? mx0 : mx1;
        double maxy = my0 > my1 ? my0 : my1;
        float  sx0  = (float)world_to_screen_x(cx, cam_x, cam_zoom, minx);
        float  sy0  = (float)world_to_screen_y(cy, cam_y, cam_zoom, miny);
        float  sx1  = (float)world_to_screen_x(cx, cam_x, cam_zoom, maxx);
        float  sy1  = (float)world_to_screen_y(cy, cam_y, cam_zoom, maxy);
        float  mw   = fmaxf(1.0f, sx1 - sx0);
        float  mh   = fmaxf(1.0f, sy1 - sy0);
        km_draw_rect(dl, (KmRect){sx0, sy0, mw, mh}, km_color_rgba(92, 184, 255, 35));
        km_draw_rect_lines(dl, (KmRect){sx0, sy0, mw, mh}, 1.0f, km_color_rgba(92, 184, 255, 220));
    }

    km_draw_pop_clip(dl);
    km_draw_rect_lines(dl, (KmRect){(float)cx, (float)cy, (float)cw, (float)ch}, 1.2f, km_color_rgba(66, 75, 92, 255));

    *out = km_host_bool(true);
    return true;
}

static bool host_draw_overlay(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->engine || (argc != 9 && argc != 10) || argv[2].kind != KM_HOST_STRING ||
        argv[8].kind != KM_HOST_STRING || (argc == 10 && argv[9].kind != KM_HOST_STRING)) {
        snprintf(err_buf,
                 err_cap,
                 "simplogic/draw-overlay! expects (cx zoom preset ghost? gx gy gw gh ghost-label [breadcrumb])");
        return false;
    }
    double cx = 0.0, zoom = 1.0, gx = 0.0, gy = 0.0, gw = 0.0, gh = 0.0;
    if (!host_val_to_double(&argv[0], &cx) || !host_val_to_double(&argv[1], &zoom) ||
        !host_val_to_double(&argv[4], &gx) || !host_val_to_double(&argv[5], &gy) ||
        !host_val_to_double(&argv[6], &gw) || !host_val_to_double(&argv[7], &gh)) {
        snprintf(err_buf, err_cap, "simplogic/draw-overlay! invalid number");
        return false;
    }
    KmDrawList* dl           = &ctx->engine->draw;
    bool        ghost_active = host_val_to_bool(&argv[3]);
    if (ghost_active) {
        KmRect gr = {(float)gx, (float)gy, (float)gw, (float)gh};
        km_draw_rect(dl, gr, km_color_rgba(44, 62, 92, 160));
        km_draw_rect_lines(dl, gr, 1.5f, km_color_rgba(92, 204, 255, 240));
        km_draw_text(dl,
                     argv[8].as.string ? argv[8].as.string : "",
                     (float)(gx + 6.0),
                     (float)(gy + 6.0),
                     1.0f,
                     km_color_rgba(235, 245, 255, 240));
    }
    const char* breadcrumb =
        (argc == 10 && argv[9].as.string && argv[9].as.string[0] != '\0') ? argv[9].as.string : nullptr;
    char hdr[192];
    int  pct = (int)llround(zoom * 100.0);
    if (breadcrumb) {
        snprintf(hdr, sizeof(hdr), "SIMPLOGIC | %.96s | Zoom %d%%", breadcrumb, pct);
    } else {
        snprintf(hdr, sizeof(hdr), "SIMPLOGIC | %.64s | Zoom %d%%", argv[2].as.string ? argv[2].as.string : "", pct);
    }
    km_draw_text(dl, hdr, (float)(cx + (breadcrumb ? 78.0 : 10.0)), 15.0f, 1.5f, km_color_rgba(190, 208, 235, 220));
    *out = km_host_bool(true);
    return true;
}

static KmHostValue hit_pin_value(const SimplogicCanvasContext* ctx, double wx, double wy, double zoom) {
    double tol  = 10.0 / zoom;
    double tol2 = tol * tol;
    for (size_t i = ctx->node_count; i > 0u; --i) {
        const SimplogicNodeSnap* n = &ctx->nodes[i - 1u];
        if (wx < n->x - tol || wx > n->x + n->w + tol || wy < n->y - tol || wy > n->y + n->h + tol)
            continue;
        for (int32_t p = 0; p < (int32_t)n->out_count; ++p) {
            double ox = 0.0, oy = 0.0;
            node_out_pin_local(n->kind, n->w, p, &ox, &oy);
            double px = n->x + ox;
            double py = n->y + oy;
            double dx = wx - px;
            double dy = wy - py;
            if (dx * dx + dy * dy <= tol2) {
                KmHostValue lv = km_host_list_new(5);
                km_host_list_push(&lv, km_host_int(n->id));
                km_host_list_push(&lv, km_host_int(1));
                km_host_list_push(&lv, km_host_int(p));
                km_host_list_push(&lv, km_host_float(px));
                km_host_list_push(&lv, km_host_float(py));
                return lv;
            }
        }
        for (int32_t p = 0; p < (int32_t)n->in_count; ++p) {
            double ox = 0.0, oy = 0.0;
            node_in_pin_local(n->kind, p, &ox, &oy);
            double px = n->x + ox;
            double py = n->y + oy;
            double dx = wx - px;
            double dy = wy - py;
            if (dx * dx + dy * dy <= tol2) {
                KmHostValue lv = km_host_list_new(5);
                km_host_list_push(&lv, km_host_int(n->id));
                km_host_list_push(&lv, km_host_int(0));
                km_host_list_push(&lv, km_host_int(p));
                km_host_list_push(&lv, km_host_float(px));
                km_host_list_push(&lv, km_host_float(py));
                return lv;
            }
        }
    }
    return km_host_bool(false);
}

static KmHostValue hit_node_value(const SimplogicCanvasContext* ctx, double wx, double wy) {
    for (size_t i = ctx->node_count; i > 0u; --i) {
        const SimplogicNodeSnap* n = &ctx->nodes[i - 1u];
        if (wx >= n->x && wx < n->x + n->w && wy >= n->y && wy < n->y + n->h) {
            return km_host_int(n->id);
        }
    }
    return km_host_bool(false);
}

static KmHostValue hit_wire_value(const SimplogicCanvasContext* ctx, double wx, double wy, double zoom) {
    double tol  = 7.0 / zoom;
    double tol2 = tol * tol;
    for (size_t i = ctx->wire_count; i > 0u; --i) {
        const SimplogicWireSnap* w = &ctx->wires[i - 1u];
        if (wire_hit_test_pts(ctx, w, wx, wy, tol, tol2))
            return km_host_int(w->id);
    }
    return km_host_bool(false);
}

static KmHostValue
hit_handle_value(const SimplogicCanvasContext* ctx, double wx, double wy, double zoom, int64_t sel_wire_id) {
    double  tol  = 9.0 / zoom;
    double  tol2 = tol * tol;
    int32_t seg = 0, orient = 0;
    double  hx = 0.0, hy = 0.0;
    if (sel_wire_id >= 0) {
        for (size_t i = 0; i < ctx->wire_count; ++i) {
            const SimplogicWireSnap* w = &ctx->wires[i];
            if (w->id == sel_wire_id) {
                if (wire_hit_handle_pts(ctx, w, wx, wy, tol, tol2, &seg, &orient, &hx, &hy)) {
                    KmHostValue lv = km_host_list_new(5);
                    km_host_list_push(&lv, km_host_int(w->id));
                    km_host_list_push(&lv, km_host_int(seg));
                    km_host_list_push(&lv, km_host_int(orient));
                    km_host_list_push(&lv, km_host_float(hx));
                    km_host_list_push(&lv, km_host_float(hy));
                    return lv;
                }
                break;
            }
        }
    }
    for (size_t i = 0; i < ctx->wire_count; ++i) {
        const SimplogicWireSnap* w = &ctx->wires[i];
        if (wire_hit_handle_pts(ctx, w, wx, wy, tol, tol2, &seg, &orient, &hx, &hy)) {
            KmHostValue lv = km_host_list_new(5);
            km_host_list_push(&lv, km_host_int(w->id));
            km_host_list_push(&lv, km_host_int(seg));
            km_host_list_push(&lv, km_host_int(orient));
            km_host_list_push(&lv, km_host_float(hx));
            km_host_list_push(&lv, km_host_float(hy));
            return lv;
        }
    }
    return km_host_bool(false);
}

static bool
host_hit_test(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || argc != 9) {
        snprintf(err_buf, err_cap, "simplogic/hit-test expects (mode sx sy cx cy cam-x cam-y zoom sel-wire-id)");
        return false;
    }
    int64_t mode = 0, sel_wire_id = -1;
    double  sx = 0.0, sy = 0.0, cx = 0.0, cy = 0.0, cam_x = 0.0, cam_y = 0.0, zoom = 1.0;
    if (!host_val_to_int(&argv[0], &mode) || !host_val_to_double(&argv[1], &sx) ||
        !host_val_to_double(&argv[2], &sy) || !host_val_to_double(&argv[3], &cx) ||
        !host_val_to_double(&argv[4], &cy) || !host_val_to_double(&argv[5], &cam_x) ||
        !host_val_to_double(&argv[6], &cam_y) || !host_val_to_double(&argv[7], &zoom) ||
        !host_val_to_int(&argv[8], &sel_wire_id)) {
        snprintf(err_buf, err_cap, "simplogic/hit-test invalid argument");
        return false;
    }
    if (zoom <= 1e-6)
        zoom = 1e-6;
    double wx = screen_to_world_x(cx, cam_x, zoom, sx);
    double wy = screen_to_world_y(cy, cam_y, zoom, sy);

    switch (mode) {
    case 0:
        *out = hit_pin_value(ctx, wx, wy, zoom);
        return true;
    case 1:
        *out = hit_node_value(ctx, wx, wy);
        return true;
    case 2:
        *out = hit_wire_value(ctx, wx, wy, zoom);
        return true;
    case 3:
        *out = hit_handle_value(ctx, wx, wy, zoom, sel_wire_id);
        return true;
    case 4: {
        KmHostValue lv = km_host_list_new(3);
        km_host_list_push(&lv, hit_pin_value(ctx, wx, wy, zoom));
        km_host_list_push(&lv, hit_wire_value(ctx, wx, wy, zoom));
        km_host_list_push(&lv, hit_handle_value(ctx, wx, wy, zoom, sel_wire_id));
        *out = lv;
        return true;
    }
    default:
        *out = km_host_bool(false);
        return true;
    }
}

/* ── Docked Waveform Timing Diagram Renderer & Native Bindings ───────────── */

typedef struct {
    KmRect panel;
    KmRect header;
    KmRect gutter_hdr;
    KmRect ruler;
    KmRect gutter;
    KmRect plot;
    KmRect btn_pause;
    KmRect btn_clear;
    KmRect btn_bin;
    KmRect btn_oct;
    KmRect btn_hex;
    KmRect btn_zoom_out;
    KmRect btn_zoom_in;
    KmRect btn_follow;
    KmRect btn_close;
    float  row_h;
} WavePanelLayout;

static bool rect_contains(KmRect r, double px, double py) {
    return px >= (double)r.x && px < (double)(r.x + r.w) && py >= (double)r.y && py < (double)(r.y + r.h);
}

static WavePanelLayout compute_wave_layout(float x, float y, float w, float h) {
    WavePanelLayout L       = {};
    float           hdr_h   = 26.0f;
    float           ruler_h = 18.0f;
    float           gw      = fminf(196.0f, fmaxf(120.0f, w * 0.28f));

    L.panel      = (KmRect){x, y, w, h};
    L.header     = (KmRect){x, y, w, hdr_h};
    L.gutter_hdr = (KmRect){x, y + hdr_h, gw, ruler_h};
    L.ruler      = (KmRect){x + gw, y + hdr_h, fmaxf(20.0f, w - gw - 2.0f), ruler_h};
    L.gutter     = (KmRect){x, y + hdr_h + ruler_h, gw, fmaxf(0.0f, h - hdr_h - ruler_h)};
    L.plot  = (KmRect){x + gw, y + hdr_h + ruler_h, fmaxf(20.0f, w - gw - 2.0f), fmaxf(0.0f, h - hdr_h - ruler_h)};
    L.row_h = 22.0f;

    /* Right-aligned toolbar controls */
    float by  = y + 4.0f;
    float bh  = 18.0f;
    float gap = 4.0f;
    float rx  = x + w - 6.0f;

    float cw = 22.0f;
    rx -= cw;
    L.btn_close = (KmRect){rx, by, cw, bh};
    rx -= gap;

    float fw = 42.0f;
    rx -= fw;
    L.btn_follow = (KmRect){rx, by, fw, bh};
    rx -= gap;

    float zw = 22.0f;
    rx -= zw;
    L.btn_zoom_in = (KmRect){rx, by, zw, bh};
    rx -= gap;

    rx -= zw;
    L.btn_zoom_out = (KmRect){rx, by, zw, bh};
    rx -= gap + 4.0f;

    float rw = 34.0f;
    rx -= rw;
    L.btn_hex = (KmRect){rx, by, rw, bh};
    rx -= 2.0f;

    rx -= rw;
    L.btn_oct = (KmRect){rx, by, rw, bh};
    rx -= 2.0f;

    rx -= rw;
    L.btn_bin = (KmRect){rx, by, rw, bh};
    rx -= gap + 4.0f;

    float clw = 44.0f;
    rx -= clw;
    L.btn_clear = (KmRect){rx, by, clw, bh};
    rx -= gap;

    float pw = 48.0f;
    rx -= pw;
    L.btn_pause = (KmRect){rx, by, pw, bh};

    return L;
}

static KmColor wave_trace_color(uint8_t color_idx, uint8_t alpha) {
    static const uint8_t PAL[8][3] = {
        {46, 235, 168},  /* emerald */
        {78, 205, 255},  /* sky cyan */
        {255, 198, 76},  /* amber gold */
        {184, 134, 255}, /* violet */
        {255, 118, 146}, /* coral rose */
        {142, 240, 112}, /* mint lime */
        {110, 162, 255}, /* electric blue */
        {255, 154, 86},  /* warm orange */
    };
    const uint8_t* rgb = PAL[color_idx & 7u];
    return km_color_rgba(rgb[0], rgb[1], rgb[2], alpha);
}

static void draw_wave_btn(KmDrawList* dl, KmRect r, const char* label, bool active, KmColor active_col) {
    KmColor fill   = active ? km_color_rgba(active_col.r / 3, active_col.g / 3, active_col.b / 3, 255)
                            : km_color_rgba(24, 34, 52, 255);
    KmColor border = active ? active_col : km_color_rgba(64, 90, 128, 255);
    KmColor fg     = active ? km_color_rgba(245, 250, 255, 255) : km_color_rgba(195, 214, 236, 255);
    km_draw_rect(dl, r, fill);
    km_draw_rect_lines(dl, r, 1.0f, border);
    KmVec2 sz = km_measure_text(label, 1.0f);
    float  tx = r.x + fmaxf(3.0f, 0.5f * (r.w - sz.x));
    float  ty = r.y + fmaxf(2.0f, 0.5f * (r.h - sz.y));
    km_draw_text(dl, label, tx, ty, 1.0f, fg);
}

static bool canvas_read_node_bit(const SimplogicCanvasContext* ctx, int32_t node_id, int32_t pin_idx, bool is_input) {
    int32_t idx = find_node_index_by_id(ctx, node_id);
    if (idx < 0 || (size_t)idx >= ctx->node_count)
        return false;
    const SimplogicNodeSnap* sn = &ctx->nodes[idx];
    if (is_input || sn->kind == SL_KIND_OUTPUT) {
        if (pin_idx >= 0 && (size_t)pin_idx < sn->in_count)
            return ctx->node_in_sigs[sn->in_off + (size_t)pin_idx];
        return false;
    }
    if (pin_idx >= 0 && (size_t)pin_idx < sn->out_count)
        return ctx->node_out_sigs[sn->out_off + (size_t)pin_idx];
    return false;
}

static bool canvas_read_wire_bit(const SimplogicCanvasContext* ctx, int32_t wire_id) {
    int32_t idx = find_wire_index_by_id(ctx, wire_id);
    if (idx < 0 || (size_t)idx >= ctx->wire_count)
        return false;
    return ctx->wires[idx].signal;
}

SimplogicWaveform* simplogic_canvas_waveform(SimplogicCanvasContext* ctx) {
    return ctx ? ctx->waveform : nullptr;
}

bool simplogic_canvas_sample_waveform_tick(SimplogicCanvasContext* ctx, uint64_t tick) {
    if (!ctx || !ctx->waveform || simplogic_waveform_is_paused(ctx->waveform))
        return false;
    size_t pcnt = simplogic_waveform_probe_count(ctx->waveform);
    if (pcnt == 0u)
        return false;
    if (!simplogic_waveform_begin_tick(ctx->waveform, tick))
        return false;

    for (size_t i = 0u; i < pcnt; ++i) {
        const SimplogicWaveProbe* pr  = simplogic_waveform_probe_at(ctx->waveform, i);
        uint16_t                  val = 0u;
        if (pr) {
            switch (pr->src_kind) {
            case SIMPLOGIC_PROBE_SRC_NODE_OUT:
                val = canvas_read_node_bit(ctx, pr->src_ids[0], pr->src_pins[0], false) ? 1u : 0u;
                break;
            case SIMPLOGIC_PROBE_SRC_NODE_IN:
                val = canvas_read_node_bit(ctx, pr->src_ids[0], pr->src_pins[0], true) ? 1u : 0u;
                break;
            case SIMPLOGIC_PROBE_SRC_WIRE:
                val = canvas_read_wire_bit(ctx, pr->src_ids[0]) ? 1u : 0u;
                break;
            case SIMPLOGIC_PROBE_SRC_BUS_NODES:
                for (uint8_t b = 0u; b < pr->bit_width; ++b) {
                    if (canvas_read_node_bit(ctx, pr->src_ids[b], pr->src_pins[b], false))
                        val |= (uint16_t)(1u << b);
                }
                break;
            case SIMPLOGIC_PROBE_SRC_CUSTOM:
            default:
                val = pr->last_value;
                break;
            }
        }
        simplogic_waveform_stage_value(ctx->waveform, i, val);
    }
    return simplogic_waveform_commit_tick(ctx->waveform);
}

static uint64_t choose_ruler_step(double px_per_tick) {
    static const uint64_t STEPS[] = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000};
    for (size_t i = 0u; i < sizeof(STEPS) / sizeof(STEPS[0]); ++i) {
        if ((double)STEPS[i] * px_per_tick >= 44.0)
            return STEPS[i];
    }
    return 10000u;
}

static void draw_bus_run(KmDrawList*        dl,
                         float              x0,
                         float              x1,
                         float              y_top,
                         float              y_bot,
                         float              plot_x0,
                         float              plot_x1,
                         uint16_t           val,
                         uint8_t            bit_width,
                         SimplogicWaveRadix radix,
                         KmColor            line_col,
                         KmColor            fill_col) {
    if (x1 <= plot_x0 || x0 >= plot_x1)
        return;
    float y_mid = 0.5f * (y_top + y_bot);
    float span  = x1 - x0;
    float bevel = fminf(4.5f, 0.28f * span);
    if (bevel < 1.0f)
        bevel = 0.0f;

    float bx0 = x0 + bevel;
    float bx1 = x1 - bevel;
    if (bx1 > bx0) {
        float fx0 = fmaxf(bx0, plot_x0);
        float fx1 = fminf(bx1, plot_x1);
        if (fx1 > fx0) {
            km_draw_rect(dl, (KmRect){fx0, y_top, fx1 - fx0, y_bot - y_top}, fill_col);
        }
    }

    if (bevel > 0.5f) {
        /* Left diamond/hex bevel */
        km_draw_line(dl, x0, y_mid, bx0, y_top, 1.3f, line_col);
        km_draw_line(dl, x0, y_mid, bx0, y_bot, 1.3f, line_col);
        /* Top and bottom horizontal rails */
        km_draw_line(dl, bx0, y_top, bx1, y_top, 1.3f, line_col);
        km_draw_line(dl, bx0, y_bot, bx1, y_bot, 1.3f, line_col);
        /* Right diamond/hex bevel */
        km_draw_line(dl, bx1, y_top, x1, y_mid, 1.3f, line_col);
        km_draw_line(dl, bx1, y_bot, x1, y_mid, 1.3f, line_col);
    } else {
        km_draw_line(dl, x0, y_top, x1, y_bot, 1.2f, line_col);
        km_draw_line(dl, x0, y_bot, x1, y_top, 1.2f, line_col);
    }

    /* Centered decoded label inside visible bus cell */
    float vis_x0 = fmaxf(bx0 + 2.0f, plot_x0 + 2.0f);
    float vis_x1 = fminf(bx1 - 2.0f, plot_x1 - 2.0f);
    float vis_w  = vis_x1 - vis_x0;
    if (vis_w >= 10.0f) {
        char lbl[32];
        simplogic_waveform_format_value(val, bit_width, radix, lbl, sizeof(lbl));
        KmVec2 tsz = km_measure_text(lbl, 1.0f);
        if (tsz.x <= vis_w) {
            float tx = vis_x0 + 0.5f * (vis_w - tsz.x);
            float ty = y_mid - 0.5f * tsz.y;
            km_draw_text(dl, lbl, tx, ty, 1.0f, km_color_rgba(238, 244, 255, 250));
        } else if (vis_w >= 24.0f) {
            size_t max_chars = (size_t)(vis_w / 6.0f);
            if (max_chars >= 3u && max_chars < sizeof(lbl)) {
                lbl[max_chars - 2u] = '.';
                lbl[max_chars - 1u] = '.';
                lbl[max_chars]      = '\0';
                KmVec2 ssz          = km_measure_text(lbl, 1.0f);
                float  tx           = vis_x0 + fmaxf(0.0f, 0.5f * (vis_w - ssz.x));
                float  ty           = y_mid - 0.5f * ssz.y;
                km_draw_text(dl, lbl, tx, ty, 1.0f, km_color_rgba(218, 228, 244, 220));
            }
        }
    }
}

void simplogic_canvas_draw_waveform(SimplogicCanvasContext* ctx, const SimplogicWaveViewParams* params) {
    if (!ctx || !ctx->engine || !ctx->waveform || !params)
        return;
    if (params->w < 40.0f || params->h < 48.0f)
        return;

    KmDrawList*        dl          = &ctx->engine->draw;
    SimplogicWaveform* wf          = ctx->waveform;
    WavePanelLayout    L           = compute_wave_layout(params->x, params->y, params->w, params->h);
    double             px_per_tick = params->px_per_tick < 1.0 ? 1.0 : params->px_per_tick;
    double             scroll_tick = params->scroll_tick < 0.0 ? 0.0 : params->scroll_tick;
    SimplogicWaveRadix radix       = params->radix;
    bool               paused      = simplogic_waveform_is_paused(wf);
    size_t             pcnt        = simplogic_waveform_probe_count(wf);
    size_t             scnt        = simplogic_waveform_sample_count(wf);

    km_draw_push_clip(dl, L.panel);

    /* Panel background & header */
    km_draw_rect(dl, L.panel, km_color_rgba(14, 18, 28, 250));
    km_draw_rect(dl, L.header, km_color_rgba(20, 32, 52, 255));
    km_draw_line(dl,
                 L.panel.x,
                 L.header.y + L.header.h,
                 L.panel.x + L.panel.w,
                 L.header.y + L.header.h,
                 1.0f,
                 km_color_rgba(54, 78, 114, 255));

    char     title[96];
    uint64_t last_t = 0u;
    bool     has_t  = simplogic_waveform_last_tick(wf, &last_t);
    if (has_t) {
        snprintf(title,
                 sizeof(title),
                 "WAVEFORM | %zu ch | %zu smp | T:%llu%s",
                 pcnt,
                 scnt,
                 (unsigned long long)last_t,
                 paused ? " [PAUSED]" : "");
    } else {
        snprintf(title, sizeof(title), "WAVEFORM | %zu ch | 0 smp%s", pcnt, paused ? " [PAUSED]" : "");
    }
    km_draw_text(dl, title, L.header.x + 8.0f, L.header.y + 8.0f, 1.0f, km_color_rgba(222, 236, 252, 255));

    /* Toolbar controls */
    draw_wave_btn(dl,
                  L.btn_pause,
                  paused ? "Rec" : "Pause",
                  paused,
                  paused ? km_color_rgba(255, 196, 68, 255) : km_color_rgba(46, 220, 158, 255));
    draw_wave_btn(dl, L.btn_clear, "Clear", false, km_color_rgba(92, 184, 255, 255));
    draw_wave_btn(dl, L.btn_bin, "BIN", radix == SIMPLOGIC_WAVE_RADIX_BIN, km_color_rgba(78, 205, 255, 255));
    draw_wave_btn(dl, L.btn_oct, "OCT", radix == SIMPLOGIC_WAVE_RADIX_OCT, km_color_rgba(78, 205, 255, 255));
    draw_wave_btn(dl, L.btn_hex, "HEX", radix == SIMPLOGIC_WAVE_RADIX_HEX, km_color_rgba(78, 205, 255, 255));
    draw_wave_btn(dl, L.btn_zoom_out, "-", false, km_color_rgba(92, 184, 255, 255));
    draw_wave_btn(dl, L.btn_zoom_in, "+", false, km_color_rgba(92, 184, 255, 255));
    draw_wave_btn(dl,
                  L.btn_follow,
                  params->follow_latest ? "Live" : "Hold",
                  params->follow_latest,
                  km_color_rgba(46, 220, 158, 255));
    draw_wave_btn(dl, L.btn_close, "X", false, km_color_rgba(255, 118, 146, 255));

    /* Gutter header & time axis ruler */
    km_draw_rect(dl, L.gutter_hdr, km_color_rgba(18, 25, 38, 255));
    km_draw_rect(dl, L.ruler, km_color_rgba(16, 22, 34, 255));
    km_draw_line(dl,
                 L.panel.x,
                 L.ruler.y + L.ruler.h,
                 L.panel.x + L.panel.w,
                 L.ruler.y + L.ruler.h,
                 1.0f,
                 km_color_rgba(46, 62, 92, 255));
    km_draw_line(dl, L.plot.x, L.ruler.y, L.plot.x, L.panel.y + L.panel.h, 1.0f, km_color_rgba(54, 74, 108, 255));

    uint64_t query_tick = 0u;
    bool     has_query  = false;
    if (params->cursor_active && scnt > 0u) {
        query_tick = params->cursor_tick >= 0.0 ? (uint64_t)llround(params->cursor_tick) : 0u;
        has_query  = true;
    } else if (has_t) {
        query_tick = last_t;
        has_query  = true;
    }

    char ghdr[48];
    if (has_query) {
        snprintf(ghdr, sizeof(ghdr), "SIGNAL  @T:%llu", (unsigned long long)query_tick);
    } else {
        snprintf(ghdr, sizeof(ghdr), "SIGNAL / VALUE");
    }
    km_draw_text(dl, ghdr, L.gutter_hdr.x + 8.0f, L.gutter_hdr.y + 5.0f, 1.0f, km_color_rgba(148, 182, 218, 255));

    /* Time ruler ticks & vertical grid */
    double   vis_ticks  = (double)L.plot.w / px_per_tick;
    uint64_t tick_step  = choose_ruler_step(px_per_tick);
    uint64_t first_grid = (uint64_t)floor(scroll_tick / (double)tick_step) * tick_step;
    uint64_t end_grid   = (uint64_t)ceil(scroll_tick + vis_ticks) + tick_step;

    km_draw_push_clip(dl, (KmRect){L.plot.x, L.ruler.y, L.plot.w, L.ruler.h + L.plot.h});
    for (uint64_t gt = first_grid; gt <= end_grid; gt += tick_step) {
        float gx = L.plot.x + (float)(((double)gt - scroll_tick) * px_per_tick);
        if (gx < L.plot.x - 1.0f)
            continue;
        if (gx > L.plot.x + L.plot.w + 1.0f)
            break;
        km_draw_line(dl, gx, L.ruler.y + 12.0f, gx, L.ruler.y + L.ruler.h, 1.0f, km_color_rgba(92, 118, 156, 220));
        km_draw_line(dl, gx, L.plot.y, gx, L.plot.y + L.plot.h, 1.0f, km_color_rgba(26, 33, 49, 255));
        char tbuf[24];
        snprintf(tbuf, sizeof(tbuf), "%llu", (unsigned long long)gt);
        km_draw_text(dl, tbuf, gx + 3.0f, L.ruler.y + 3.0f, 1.0f, km_color_rgba(148, 174, 210, 225));
        if (gt > UINT64_MAX - tick_step)
            break;
    }
    km_draw_pop_clip(dl);

    /* Query logical index for live cursor readout */
    size_t cursor_lidx  = 0u;
    bool   cursor_valid = has_query && simplogic_waveform_find_tick_le(wf, query_tick, &cursor_lidx);

    /* Trace rows */
    if (pcnt == 0u) {
        km_draw_text(dl,
                     "No probes active - select a node/wire and click + Probe, or load Mano 16-Bit",
                     L.plot.x + 12.0f,
                     L.plot.y + 18.0f,
                     1.0f,
                     km_color_rgba(136, 160, 196, 220));
    } else {
        size_t first_row = params->row_scroll > 0 ? (size_t)params->row_scroll : 0u;
        size_t max_rows  = (size_t)fmaxf(1.0f, floorf(L.plot.h / L.row_h));

        /* Compute visible sample range [vis_i0, vis_i1] once for all probes */
        size_t vis_i0 = 0u;
        size_t vis_i1 = scnt;
        if (scnt > 0u) {
            uint64_t t_lo   = scroll_tick > 1.0 ? (uint64_t)floor(scroll_tick - 1.0) : 0u;
            uint64_t t_hi   = (uint64_t)ceil(scroll_tick + vis_ticks + 2.0);
            size_t   idx_lo = 0u;
            if (simplogic_waveform_find_tick_le(wf, t_lo, &idx_lo)) {
                vis_i0 = idx_lo > 0u ? idx_lo - 1u : 0u;
            }
            size_t idx_hi = 0u;
            if (simplogic_waveform_find_tick_le(wf, t_hi, &idx_hi)) {
                vis_i1 = (idx_hi + 2u < scnt) ? (idx_hi + 2u) : scnt;
            }
        }

        for (size_t r = 0u; r < max_rows && (first_row + r) < pcnt; ++r) {
            size_t                    pidx = first_row + r;
            const SimplogicWaveProbe* pr   = simplogic_waveform_probe_at(wf, pidx);
            if (!pr)
                continue;
            float   ry     = L.plot.y + (float)r * L.row_h;
            KmColor row_bg = (r & 1u) ? km_color_rgba(19, 25, 38, 255) : km_color_rgba(15, 20, 31, 255);
            KmColor line_c = wave_trace_color(pr->color_index, 255);
            KmColor fill_c = wave_trace_color(pr->color_index, 40);

            km_draw_rect(dl, (KmRect){L.panel.x + 1.0f, ry, L.panel.w - 2.0f, L.row_h}, row_bg);
            km_draw_line(dl,
                         L.panel.x,
                         ry + L.row_h,
                         L.panel.x + L.panel.w,
                         ry + L.row_h,
                         1.0f,
                         km_color_rgba(28, 36, 54, 255));

            /* Gutter: remove [x] button, color bar, probe name, live decoded value */
            KmRect rm_btn = {L.gutter.x + 4.0f, ry + 4.0f, 14.0f, L.row_h - 8.0f};
            km_draw_rect(dl, rm_btn, km_color_rgba(32, 40, 58, 255));
            km_draw_rect_lines(dl, rm_btn, 1.0f, km_color_rgba(72, 88, 118, 220));
            km_draw_text(dl, "x", rm_btn.x + 4.0f, rm_btn.y + 3.0f, 1.0f, km_color_rgba(210, 140, 152, 235));

            km_draw_rect(dl, (KmRect){L.gutter.x + 22.0f, ry + 4.0f, 3.0f, L.row_h - 8.0f}, line_c);
            km_draw_text(dl, pr->name, L.gutter.x + 29.0f, ry + 7.0f, 1.0f, km_color_rgba(226, 236, 250, 255));

            char     vbuf[32];
            uint16_t cval = 0u;
            if (cursor_valid && simplogic_waveform_sample_at_index(wf, pidx, cursor_lidx, &cval)) {
                simplogic_waveform_format_value(cval, pr->bit_width, radix, vbuf, sizeof(vbuf));
            } else {
                snprintf(vbuf, sizeof(vbuf), "-");
            }
            KmVec2 vsz    = km_measure_text(vbuf, 1.0f);
            float  vx     = L.gutter.x + L.gutter.w - vsz.x - 6.0f;
            float  min_vx = L.gutter.x + 76.0f;
            if (vx < min_vx)
                vx = min_vx;
            km_draw_push_clip(dl, (KmRect){min_vx - 2.0f, ry, L.gutter.w - (min_vx - L.gutter.x) - 2.0f, L.row_h});
            km_draw_text(dl, vbuf, vx, ry + 7.0f, 1.0f, line_c);
            km_draw_pop_clip(dl);

            /* Plot trace */
            if (scnt > 0u && vis_i0 < vis_i1) {
                km_draw_push_clip(dl, (KmRect){L.plot.x, ry, L.plot.w, L.row_h});
                float px0 = L.plot.x;
                float px1 = L.plot.x + L.plot.w;

                if (pr->kind == SIMPLOGIC_PROBE_SIGNAL && pr->bit_width == 1u) {
                    float    y_hi      = ry + 4.0f;
                    float    y_lo      = ry + L.row_h - 4.0f;
                    bool     have_prev = false;
                    uint16_t prev_val  = 0u;

                    for (size_t si = vis_i0; si < vis_i1; ++si) {
                        uint64_t t0  = 0u;
                        uint16_t val = 0u;
                        if (!simplogic_waveform_tick_at_index(wf, si, &t0) ||
                            !simplogic_waveform_sample_at_index(wf, pidx, si, &val)) {
                            have_prev = false;
                            continue;
                        }
                        uint64_t t1 = t0 + 1u;
                        if (si + 1u < scnt) {
                            uint64_t nt = 0u;
                            if (simplogic_waveform_tick_at_index(wf, si + 1u, &nt) && nt > t0)
                                t1 = nt;
                        }
                        float sx0 = L.plot.x + (float)(((double)t0 - scroll_tick) * px_per_tick);
                        float sx1 = L.plot.x + (float)(((double)t1 - scroll_tick) * px_per_tick);
                        if (sx1 < px0) {
                            have_prev = true;
                            prev_val  = val;
                            continue;
                        }
                        if (sx0 > px1)
                            break;

                        float cx0 = fmaxf(sx0, px0);
                        float cx1 = fminf(sx1, px1);
                        if (val != 0u && cx1 > cx0) {
                            km_draw_rect(dl, (KmRect){cx0, y_hi, cx1 - cx0, y_lo - y_hi}, fill_c);
                        }
                        if (have_prev && prev_val != val && sx0 >= px0 && sx0 <= px1) {
                            km_draw_line(dl, sx0, y_lo, sx0, y_hi, 1.6f, line_c);
                        }
                        float ylvl = (val != 0u) ? y_hi : y_lo;
                        if (cx1 > cx0) {
                            km_draw_line(dl, cx0, ylvl, cx1, ylvl, 1.6f, line_c);
                        }
                        have_prev = true;
                        prev_val  = val;
                    }
                } else {
                    /* Multi-bit bus: coalesce contiguous identical values into hexagonal/diamond bands */
                    float    y_top   = ry + 3.0f;
                    float    y_bot   = ry + L.row_h - 3.0f;
                    bool     in_run  = false;
                    uint16_t run_val = 0u;
                    uint64_t run_t0  = 0u;
                    uint64_t run_t1  = 0u;

                    for (size_t si = vis_i0; si < vis_i1; ++si) {
                        uint64_t t0  = 0u;
                        uint16_t val = 0u;
                        if (!simplogic_waveform_tick_at_index(wf, si, &t0) ||
                            !simplogic_waveform_sample_at_index(wf, pidx, si, &val)) {
                            if (in_run) {
                                float sx0 = L.plot.x + (float)(((double)run_t0 - scroll_tick) * px_per_tick);
                                float sx1 = L.plot.x + (float)(((double)run_t1 - scroll_tick) * px_per_tick);
                                draw_bus_run(dl,
                                             sx0,
                                             sx1,
                                             y_top,
                                             y_bot,
                                             px0,
                                             px1,
                                             run_val,
                                             pr->bit_width,
                                             radix,
                                             line_c,
                                             fill_c);
                                in_run = false;
                            }
                            continue;
                        }
                        uint64_t t1 = t0 + 1u;
                        if (si + 1u < scnt) {
                            uint64_t nt = 0u;
                            if (simplogic_waveform_tick_at_index(wf, si + 1u, &nt) && nt > t0)
                                t1 = nt;
                        }
                        if (!in_run) {
                            in_run  = true;
                            run_val = val;
                            run_t0  = t0;
                            run_t1  = t1;
                        } else if (val == run_val && t0 == run_t1) {
                            run_t1 = t1;
                        } else {
                            float sx0 = L.plot.x + (float)(((double)run_t0 - scroll_tick) * px_per_tick);
                            float sx1 = L.plot.x + (float)(((double)run_t1 - scroll_tick) * px_per_tick);
                            draw_bus_run(
                                dl, sx0, sx1, y_top, y_bot, px0, px1, run_val, pr->bit_width, radix, line_c, fill_c);
                            run_val = val;
                            run_t0  = t0;
                            run_t1  = t1;
                        }
                    }
                    if (in_run) {
                        float sx0 = L.plot.x + (float)(((double)run_t0 - scroll_tick) * px_per_tick);
                        float sx1 = L.plot.x + (float)(((double)run_t1 - scroll_tick) * px_per_tick);
                        draw_bus_run(
                            dl, sx0, sx1, y_top, y_bot, px0, px1, run_val, pr->bit_width, radix, line_c, fill_c);
                    }
                }
                km_draw_pop_clip(dl);
            }
        }
    }

    /* Vertical cursor tick line + ruler badge */
    if (params->cursor_active) {
        float cx_line = L.plot.x + (float)((params->cursor_tick - scroll_tick) * px_per_tick);
        if (cx_line >= L.plot.x && cx_line <= L.plot.x + L.plot.w) {
            km_draw_line(
                dl, cx_line, L.ruler.y, cx_line, L.panel.y + L.panel.h - 1.0f, 1.5f, km_color_rgba(255, 214, 82, 235));
            char      cbuf[24];
            long long ct = llround(params->cursor_tick < 0.0 ? 0.0 : params->cursor_tick);
            snprintf(cbuf, sizeof(cbuf), "T%lld", ct);
            KmVec2 csz = km_measure_text(cbuf, 1.0f);
            float  bw  = csz.x + 8.0f;
            float  bx  = cx_line - 0.5f * bw;
            if (bx < L.plot.x + 1.0f)
                bx = L.plot.x + 1.0f;
            if (bx + bw > L.plot.x + L.plot.w - 1.0f)
                bx = L.plot.x + L.plot.w - bw - 1.0f;
            km_draw_rect(dl, (KmRect){bx, L.ruler.y + 1.0f, bw, L.ruler.h - 2.0f}, km_color_rgba(255, 214, 82, 240));
            km_draw_text(dl, cbuf, bx + 4.0f, L.ruler.y + 4.0f, 1.0f, km_color_rgba(16, 20, 28, 255));
        }
    }

    /* Gutter separator & outer border */
    km_draw_line(
        dl, L.plot.x, L.header.y + L.header.h, L.plot.x, L.panel.y + L.panel.h, 1.0f, km_color_rgba(54, 74, 108, 255));
    km_draw_pop_clip(dl);
    km_draw_rect_lines(dl, L.panel, 1.2f, km_color_rgba(62, 86, 122, 255));
}

static bool host_wave_add_signal(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->waveform || argc != 4 || argv[0].kind != KM_HOST_STRING) {
        snprintf(err_buf, err_cap, "simplogic/wave-add-signal! expects (name src-kind src-id src-pin)");
        return false;
    }
    int64_t sk = 0, sid = -1, spin = 0;
    if (!host_val_to_int(&argv[1], &sk) || !host_val_to_int(&argv[2], &sid) || !host_val_to_int(&argv[3], &spin)) {
        snprintf(err_buf, err_cap, "simplogic/wave-add-signal! invalid integer argument");
        return false;
    }
    SimplogicWaveProbeSrcKind kind = SIMPLOGIC_PROBE_SRC_NODE_OUT;
    if (sk == 0)
        kind = SIMPLOGIC_PROBE_SRC_CUSTOM;
    else if (sk == 1)
        kind = SIMPLOGIC_PROBE_SRC_NODE_OUT;
    else if (sk == 2)
        kind = SIMPLOGIC_PROBE_SRC_NODE_IN;
    else if (sk == 3)
        kind = SIMPLOGIC_PROBE_SRC_WIRE;

    int32_t pid =
        simplogic_waveform_add_signal_probe(ctx->waveform, argv[0].as.string, kind, (int32_t)sid, (int32_t)spin);
    *out = km_host_int(pid);
    return true;
}

static bool host_wave_add_bus(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->waveform || (argc != 2 && argc != 3) || argv[0].kind != KM_HOST_STRING ||
        argv[1].kind != KM_HOST_LIST) {
        snprintf(err_buf, err_cap, "simplogic/wave-add-bus! expects (name node-id-list [pin-list])");
        return false;
    }
    size_t n = argv[1].as.list.count;
    if (n < 1u || n > SIMPLOGIC_WAVE_MAX_BUS_BITS) {
        snprintf(err_buf, err_cap, "simplogic/wave-add-bus! expects 1..16 bit entries");
        return false;
    }
    int32_t ids[SIMPLOGIC_WAVE_MAX_BUS_BITS]  = {};
    int32_t pins[SIMPLOGIC_WAVE_MAX_BUS_BITS] = {};
    for (size_t i = 0u; i < n; ++i) {
        int64_t nid = -1;
        if (!host_val_to_int(&argv[1].as.list.items[i], &nid)) {
            snprintf(err_buf, err_cap, "simplogic/wave-add-bus! node ids must be integers");
            return false;
        }
        ids[i] = (int32_t)nid;
        if (argc == 3 && argv[2].kind == KM_HOST_LIST && i < argv[2].as.list.count) {
            int64_t pin = 0;
            if (host_val_to_int(&argv[2].as.list.items[i], &pin))
                pins[i] = (int32_t)pin;
        }
    }
    int32_t pid = simplogic_waveform_add_bus_probe(ctx->waveform, argv[0].as.string, (uint8_t)n, ids, pins);
    *out        = km_host_int(pid);
    return true;
}

static bool host_wave_remove_probe(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->waveform || argc != 1) {
        snprintf(err_buf, err_cap, "simplogic/wave-remove-probe! expects (probe-id-or-name)");
        return false;
    }
    if (argv[0].kind == KM_HOST_STRING) {
        *out = km_host_bool(simplogic_waveform_remove_probe_by_name(ctx->waveform, argv[0].as.string));
        return true;
    }
    int64_t pid = -1;
    if (!host_val_to_int(&argv[0], &pid)) {
        snprintf(err_buf, err_cap, "simplogic/wave-remove-probe! expects int id or string name");
        return false;
    }
    *out = km_host_bool(simplogic_waveform_remove_probe(ctx->waveform, (int32_t)pid));
    return true;
}

static bool host_wave_clear_probes(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    SimplogicCanvasContext* ctx = userdata;
    if (ctx && ctx->waveform)
        simplogic_waveform_clear_probes(ctx->waveform);
    *out = km_host_bool(true);
    return true;
}

static bool host_wave_clear(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    SimplogicCanvasContext* ctx = userdata;
    if (ctx && ctx->waveform)
        simplogic_waveform_clear_samples(ctx->waveform);
    *out = km_host_bool(true);
    return true;
}

static bool host_wave_reset(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    SimplogicCanvasContext* ctx = userdata;
    if (ctx && ctx->waveform)
        simplogic_waveform_reset(ctx->waveform);
    *out = km_host_bool(true);
    return true;
}

static bool host_wave_set_paused(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->waveform || argc != 1) {
        snprintf(err_buf, err_cap, "simplogic/wave-set-paused! expects (paused?)");
        return false;
    }
    simplogic_waveform_set_paused(ctx->waveform, host_val_to_bool(&argv[0]));
    *out = km_host_bool(simplogic_waveform_is_paused(ctx->waveform));
    return true;
}

static bool host_wave_paused(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    SimplogicCanvasContext* ctx = userdata;
    *out                        = km_host_bool(ctx && ctx->waveform && simplogic_waveform_is_paused(ctx->waveform));
    return true;
}

static bool host_wave_set_radix(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->waveform || argc != 1) {
        snprintf(err_buf, err_cap, "simplogic/wave-set-radix! expects (radix)");
        return false;
    }
    SimplogicWaveRadix r = SIMPLOGIC_WAVE_RADIX_HEX;
    if (argv[0].kind == KM_HOST_STRING) {
        if (!simplogic_waveform_parse_radix(argv[0].as.string, &r)) {
            *out = km_host_bool(false);
            return true;
        }
    } else {
        int64_t code = 2;
        if (!host_val_to_int(&argv[0], &code) || code < 0 || code > 2) {
            *out = km_host_bool(false);
            return true;
        }
        r = (SimplogicWaveRadix)code;
    }
    simplogic_waveform_set_radix(ctx->waveform, r);
    *out = km_host_bool(true);
    return true;
}

static bool host_wave_radix(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    SimplogicCanvasContext* ctx = userdata;
    SimplogicWaveRadix r = (ctx && ctx->waveform) ? simplogic_waveform_radix(ctx->waveform) : SIMPLOGIC_WAVE_RADIX_HEX;
    *out                 = km_host_string_dup(simplogic_waveform_radix_name(r));
    return true;
}

static bool host_wave_sample_tick(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->waveform || argc != 1) {
        snprintf(err_buf, err_cap, "simplogic/wave-sample-tick! expects (tick)");
        return false;
    }
    int64_t tick = 0;
    if (!host_val_to_int(&argv[0], &tick) || tick < 0) {
        snprintf(err_buf, err_cap, "simplogic/wave-sample-tick! tick must be non-negative int");
        return false;
    }
    *out = km_host_bool(simplogic_canvas_sample_waveform_tick(ctx, (uint64_t)tick));
    return true;
}

static bool host_wave_record_values(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->waveform || argc != 2 || argv[1].kind != KM_HOST_LIST) {
        snprintf(err_buf, err_cap, "simplogic/wave-record-values! expects (tick values-list)");
        return false;
    }
    int64_t tick = 0;
    if (!host_val_to_int(&argv[0], &tick) || tick < 0) {
        snprintf(err_buf, err_cap, "simplogic/wave-record-values! tick must be non-negative int");
        return false;
    }
    if (!simplogic_waveform_begin_tick(ctx->waveform, (uint64_t)tick)) {
        *out = km_host_bool(false);
        return true;
    }
    size_t pcnt = simplogic_waveform_probe_count(ctx->waveform);
    size_t vcnt = argv[1].as.list.count;
    for (size_t i = 0u; i < pcnt && i < vcnt; ++i) {
        int64_t v = 0;
        if (host_val_to_int(&argv[1].as.list.items[i], &v)) {
            simplogic_waveform_stage_value(ctx->waveform, i, (uint16_t)(v & 0xFFFF));
        }
    }
    *out = km_host_bool(simplogic_waveform_commit_tick(ctx->waveform));
    return true;
}

static bool host_wave_stats(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    SimplogicCanvasContext* ctx = userdata;
    SimplogicWaveform*      wf  = ctx ? ctx->waveform : nullptr;
    uint64_t                ft  = 0u;
    uint64_t                lt  = 0u;
    simplogic_waveform_first_tick(wf, &ft);
    simplogic_waveform_last_tick(wf, &lt);

    KmHostValue lv = km_host_list_new(8u);
    km_host_list_push(&lv, km_host_int((int64_t)simplogic_waveform_probe_count(wf)));
    km_host_list_push(&lv, km_host_int((int64_t)simplogic_waveform_sample_count(wf)));
    km_host_list_push(&lv, km_host_int((int64_t)ft));
    km_host_list_push(&lv, km_host_int((int64_t)lt));
    km_host_list_push(&lv, km_host_bool(simplogic_waveform_is_paused(wf)));
    km_host_list_push(&lv, km_host_string_dup(simplogic_waveform_radix_name(simplogic_waveform_radix(wf))));
    km_host_list_push(&lv, km_host_int((int64_t)simplogic_waveform_capacity(wf)));
    km_host_list_push(&lv, km_host_int((int64_t)simplogic_waveform_alloc_count(wf)));
    *out = lv;
    return true;
}

static bool host_wave_probes(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    SimplogicCanvasContext* ctx  = userdata;
    SimplogicWaveform*      wf   = ctx ? ctx->waveform : nullptr;
    size_t                  pcnt = simplogic_waveform_probe_count(wf);
    KmHostValue             res  = km_host_list_new(pcnt);
    for (size_t i = 0u; i < pcnt; ++i) {
        const SimplogicWaveProbe* pr = simplogic_waveform_probe_at(wf, i);
        if (!pr)
            continue;
        KmHostValue row = km_host_list_new(6u);
        km_host_list_push(&row, km_host_int(pr->id));
        km_host_list_push(&row, km_host_string_dup(pr->name));
        km_host_list_push(&row, km_host_int((int64_t)pr->kind));
        km_host_list_push(&row, km_host_int(pr->bit_width));
        km_host_list_push(&row, km_host_int((int64_t)pr->src_kind));
        km_host_list_push(&row, km_host_int(pr->src_ids[0]));
        km_host_list_push(&res, row);
    }
    *out = res;
    return true;
}

static bool host_wave_sample_at(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->waveform || argc != 2) {
        snprintf(err_buf, err_cap, "simplogic/wave-sample-at expects (probe-id-or-name tick)");
        return false;
    }
    int32_t pidx = -1;
    if (argv[0].kind == KM_HOST_STRING) {
        pidx = simplogic_waveform_find_probe_by_name(ctx->waveform, argv[0].as.string);
    } else {
        int64_t pid = -1;
        if (host_val_to_int(&argv[0], &pid))
            pidx = simplogic_waveform_find_probe_index(ctx->waveform, (int32_t)pid);
    }
    int64_t tick = 0;
    if (!host_val_to_int(&argv[1], &tick) || tick < 0) {
        snprintf(err_buf, err_cap, "simplogic/wave-sample-at invalid tick");
        return false;
    }
    uint16_t val = 0u;
    if (pidx < 0 || !simplogic_waveform_sample_at_tick(ctx->waveform, (size_t)pidx, (uint64_t)tick, &val)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = km_host_int((int64_t)val);
    return true;
}

static bool host_wave_cursor_values(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->waveform || (argc != 1 && argc != 2)) {
        snprintf(err_buf, err_cap, "simplogic/wave-cursor-values expects (tick [radix])");
        return false;
    }
    int64_t tick = 0;
    if (!host_val_to_int(&argv[0], &tick) || tick < 0) {
        snprintf(err_buf, err_cap, "simplogic/wave-cursor-values invalid tick");
        return false;
    }
    SimplogicWaveRadix rad = simplogic_waveform_radix(ctx->waveform);
    if (argc == 2) {
        if (argv[1].kind == KM_HOST_STRING) {
            if (!simplogic_waveform_parse_radix(argv[1].as.string, &rad)) {
                snprintf(err_buf, err_cap, "simplogic/wave-cursor-values invalid radix");
                return false;
            }
        } else {
            int64_t code = 2;
            if (host_val_to_int(&argv[1], &code) && code >= 0 && code <= 2)
                rad = (SimplogicWaveRadix)code;
        }
    }
    size_t      pcnt = simplogic_waveform_probe_count(ctx->waveform);
    size_t      lidx = 0u;
    bool        hit  = simplogic_waveform_find_tick_le(ctx->waveform, (uint64_t)tick, &lidx);
    KmHostValue res  = km_host_list_new(pcnt);
    for (size_t i = 0u; i < pcnt; ++i) {
        const SimplogicWaveProbe* pr = simplogic_waveform_probe_at(ctx->waveform, i);
        if (!pr)
            continue;
        uint16_t val   = 0u;
        bool     valid = hit && simplogic_waveform_sample_at_index(ctx->waveform, i, lidx, &val);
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

static bool host_wave_format_value(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 3) {
        snprintf(err_buf, err_cap, "simplogic/wave-format-value expects (val width radix)");
        return false;
    }
    int64_t val = 0, width = 1;
    if (!host_val_to_int(&argv[0], &val) || !host_val_to_int(&argv[1], &width)) {
        snprintf(err_buf, err_cap, "simplogic/wave-format-value invalid integer");
        return false;
    }
    SimplogicWaveRadix rad = SIMPLOGIC_WAVE_RADIX_HEX;
    if (argv[2].kind == KM_HOST_STRING) {
        simplogic_waveform_parse_radix(argv[2].as.string, &rad);
    } else {
        int64_t rc = 2;
        if (host_val_to_int(&argv[2], &rc) && rc >= 0 && rc <= 2)
            rad = (SimplogicWaveRadix)rc;
    }
    char buf[32];
    simplogic_waveform_format_value((uint16_t)(val & 0xFFFF), (uint8_t)width, rad, buf, sizeof(buf));
    *out = km_host_string_dup(buf);
    return true;
}

static bool host_draw_waveform(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->waveform || argc != 10) {
        snprintf(err_buf,
                 err_cap,
                 "simplogic/draw-waveform! expects (x y w h px-per-tick scroll-tick cursor-tick cursor-active? "
                 "follow-latest? row-scroll)");
        return false;
    }
    double  x = 0.0, y = 0.0, w = 0.0, h = 0.0, ppt = 16.0, st = 0.0, ct = 0.0;
    int64_t rscroll = 0;
    if (!host_val_to_double(&argv[0], &x) || !host_val_to_double(&argv[1], &y) || !host_val_to_double(&argv[2], &w) ||
        !host_val_to_double(&argv[3], &h) || !host_val_to_double(&argv[4], &ppt) ||
        !host_val_to_double(&argv[5], &st) || !host_val_to_double(&argv[6], &ct) ||
        !host_val_to_int(&argv[9], &rscroll)) {
        snprintf(err_buf, err_cap, "simplogic/draw-waveform! invalid numeric argument");
        return false;
    }
    SimplogicWaveViewParams vp = {
        .x             = (float)x,
        .y             = (float)y,
        .w             = (float)w,
        .h             = (float)h,
        .px_per_tick   = ppt,
        .scroll_tick   = st,
        .cursor_tick   = ct,
        .cursor_active = host_val_to_bool(&argv[7]),
        .follow_latest = host_val_to_bool(&argv[8]),
        .row_scroll    = (int32_t)rscroll,
        .radix         = simplogic_waveform_radix(ctx->waveform),
    };
    simplogic_canvas_draw_waveform(ctx, &vp);
    *out = km_host_bool(true);
    return true;
}

static bool host_wave_hit_test(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    SimplogicCanvasContext* ctx = userdata;
    if (!ctx || !ctx->waveform || argc != 9) {
        snprintf(
            err_buf, err_cap, "simplogic/wave-hit-test expects (sx sy x y w h px-per-tick scroll-tick row-scroll)");
        return false;
    }
    double  sx = 0.0, sy = 0.0, x = 0.0, y = 0.0, w = 0.0, h = 0.0, ppt = 16.0, st = 0.0;
    int64_t rscroll = 0;
    if (!host_val_to_double(&argv[0], &sx) || !host_val_to_double(&argv[1], &sy) ||
        !host_val_to_double(&argv[2], &x) || !host_val_to_double(&argv[3], &y) || !host_val_to_double(&argv[4], &w) ||
        !host_val_to_double(&argv[5], &h) || !host_val_to_double(&argv[6], &ppt) ||
        !host_val_to_double(&argv[7], &st) || !host_val_to_int(&argv[8], &rscroll)) {
        snprintf(err_buf, err_cap, "simplogic/wave-hit-test invalid numeric argument");
        return false;
    }
    WavePanelLayout L = compute_wave_layout((float)x, (float)y, (float)w, (float)h);
    if (!rect_contains(L.panel, sx, sy)) {
        *out = km_host_bool(false);
        return true;
    }

    const char* btn_hit = nullptr;
    if (rect_contains(L.btn_pause, sx, sy))
        btn_hit = "pause";
    else if (rect_contains(L.btn_clear, sx, sy))
        btn_hit = "clear";
    else if (rect_contains(L.btn_bin, sx, sy))
        btn_hit = "bin";
    else if (rect_contains(L.btn_oct, sx, sy))
        btn_hit = "oct";
    else if (rect_contains(L.btn_hex, sx, sy))
        btn_hit = "hex";
    else if (rect_contains(L.btn_zoom_out, sx, sy))
        btn_hit = "zoom-out";
    else if (rect_contains(L.btn_zoom_in, sx, sy))
        btn_hit = "zoom-in";
    else if (rect_contains(L.btn_follow, sx, sy))
        btn_hit = "follow";
    else if (rect_contains(L.btn_close, sx, sy))
        btn_hit = "close";

    if (btn_hit) {
        KmHostValue lv = km_host_list_new(1u);
        km_host_list_push(&lv, km_host_string_dup(btn_hit));
        *out = lv;
        return true;
    }

    if (rect_contains(L.gutter, sx, sy)) {
        size_t pcnt      = simplogic_waveform_probe_count(ctx->waveform);
        size_t first_row = rscroll > 0 ? (size_t)rscroll : 0u;
        size_t r         = (size_t)floor((sy - (double)L.gutter.y) / (double)L.row_h);
        size_t pidx      = first_row + r;
        if (pidx < pcnt) {
            const SimplogicWaveProbe* pr = simplogic_waveform_probe_at(ctx->waveform, pidx);
            if (pr) {
                float  ry     = L.gutter.y + (float)r * L.row_h;
                KmRect rm_btn = {L.gutter.x + 4.0f, ry + 4.0f, 14.0f, L.row_h - 8.0f};
                if (rect_contains(rm_btn, sx, sy)) {
                    KmHostValue lv = km_host_list_new(2u);
                    km_host_list_push(&lv, km_host_string_dup("remove"));
                    km_host_list_push(&lv, km_host_int(pr->id));
                    *out = lv;
                    return true;
                }
                KmHostValue lv = km_host_list_new(3u);
                km_host_list_push(&lv, km_host_string_dup("row"));
                km_host_list_push(&lv, km_host_int((int64_t)pidx));
                km_host_list_push(&lv, km_host_int(pr->id));
                *out = lv;
                return true;
            }
        }
        KmHostValue lv = km_host_list_new(1u);
        km_host_list_push(&lv, km_host_string_dup("gutter"));
        *out = lv;
        return true;
    }

    KmRect plot_full = {L.plot.x, L.ruler.y, L.plot.w, L.ruler.h + L.plot.h};
    if (rect_contains(plot_full, sx, sy)) {
        double      tick = st + (sx - (double)L.plot.x) / (ppt < 1.0 ? 1.0 : ppt);
        KmHostValue lv   = km_host_list_new(3u);
        km_host_list_push(&lv, km_host_string_dup("plot"));
        km_host_list_push(&lv, km_host_float(tick < 0.0 ? 0.0 : tick));
        km_host_list_push(&lv, km_host_float((double)L.plot.x));
        *out = lv;
        return true;
    }

    KmHostValue lv = km_host_list_new(1u);
    km_host_list_push(&lv, km_host_string_dup("header"));
    *out = lv;
    return true;
}

SimplogicCanvasContext* simplogic_canvas_create(KmEngine* engine) {
    if (!engine)
        return nullptr;
    SimplogicCanvasContext* ctx = calloc(1, sizeof(*ctx));
    if (!ctx)
        return nullptr;
    ctx->waveform = simplogic_waveform_create(SIMPLOGIC_WAVE_DEFAULT_CAP, SIMPLOGIC_WAVE_DEFAULT_PROBES);
    if (!ctx->waveform) {
        free(ctx);
        return nullptr;
    }
    ctx->engine               = engine;
    ctx->all_wires_orthogonal = true;
    return ctx;
}

void simplogic_canvas_destroy(SimplogicCanvasContext* ctx) {
    if (!ctx)
        return;
    simplogic_waveform_destroy(ctx->waveform);
    free(ctx->nodes);
    free(ctx->wires);
    free(ctx->wire_pts_x);
    free(ctx->wire_pts_y);
    free(ctx->node_in_sigs);
    free(ctx->node_out_sigs);
    free(ctx->node_pipe_sigs);
    free(ctx->wire_pipe_sigs);
    free(ctx->junctions);
    free(ctx->label_buf);
    free(ctx->pin_name_offs);
    free(ctx->node_lut);
    free(ctx->wire_lut);
    free(ctx->pin_fan_counts);
    free(ctx->sel_stamps);
    free(ctx);
}

bool simplogic_canvas_register(KmCartridge* cart, SimplogicCanvasContext* ctx) {
    if (!cart || !ctx)
        return false;
    return km_cartridge_define_native(cart, "simplogic/sync-topology!", host_sync_topology, ctx) &&
           km_cartridge_define_native(cart, "simplogic/sync-signals!", host_sync_signals, ctx) &&
           km_cartridge_define_native(cart, "simplogic/draw-canvas!", host_draw_canvas, ctx) &&
           km_cartridge_define_native(cart, "simplogic/draw-overlay!", host_draw_overlay, ctx) &&
           km_cartridge_define_native(cart, "simplogic/hit-test", host_hit_test, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-add-signal!", host_wave_add_signal, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-add-bus!", host_wave_add_bus, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-remove-probe!", host_wave_remove_probe, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-clear-probes!", host_wave_clear_probes, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-clear!", host_wave_clear, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-reset!", host_wave_reset, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-set-paused!", host_wave_set_paused, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-paused?", host_wave_paused, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-set-radix!", host_wave_set_radix, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-radix", host_wave_radix, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-sample-tick!", host_wave_sample_tick, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-record-values!", host_wave_record_values, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-stats", host_wave_stats, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-probes", host_wave_probes, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-sample-at", host_wave_sample_at, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-cursor-values", host_wave_cursor_values, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-format-value", host_wave_format_value, ctx) &&
           km_cartridge_define_native(cart, "simplogic/draw-waveform!", host_draw_waveform, ctx) &&
           km_cartridge_define_native(cart, "simplogic/wave-hit-test", host_wave_hit_test, ctx);
}
