#ifndef SIMPLOGIC_CANVAS_H
#define SIMPLOGIC_CANVAS_H

/*
 * simplogic/simplogic_canvas.h — Native C23 batch canvas renderer, spatial hit-tester,
 * and docked logic-analyzer waveform view.
 */

#include <komodo/km_cartridge.h>
#include <simplogic/simplogic_waveform.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct SimplogicCanvasContext SimplogicCanvasContext;

typedef struct {
    float              x;
    float              y;
    float              w;
    float              h;
    double             px_per_tick;
    double             scroll_tick;
    double             cursor_tick;
    bool               cursor_active;
    bool               follow_latest;
    int32_t            row_scroll;
    SimplogicWaveRadix radix;
} SimplogicWaveViewParams;

#define SIMPLOGIC_IC_NODE_WIDTH 160.0

SimplogicCanvasContext* simplogic_canvas_create(KmEngine* engine);
void                    simplogic_canvas_destroy(SimplogicCanvasContext* ctx);
bool                    simplogic_canvas_register(KmCartridge* cart, SimplogicCanvasContext* ctx);

double simplogic_canvas_ic_height(uint8_t in_count, uint8_t out_count);
size_t simplogic_canvas_node_count(const SimplogicCanvasContext* ctx);
size_t simplogic_canvas_ic_node_count(const SimplogicCanvasContext* ctx);

SimplogicWaveform* simplogic_canvas_waveform(SimplogicCanvasContext* ctx);
bool               simplogic_canvas_sample_waveform_tick(SimplogicCanvasContext* ctx, uint64_t tick);
void               simplogic_canvas_draw_waveform(SimplogicCanvasContext* ctx, const SimplogicWaveViewParams* params);

#endif /* SIMPLOGIC_CANVAS_H */
