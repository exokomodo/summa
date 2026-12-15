#ifndef SIMPLOGIC_CANVAS_H
#define SIMPLOGIC_CANVAS_H

/*
 * simplogic/simplogic_canvas.h — Native C23 batch canvas renderer & spatial hit-tester.
 */

#include <komodo/km_cartridge.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct SimplogicCanvasContext SimplogicCanvasContext;

SimplogicCanvasContext* simplogic_canvas_create(KmEngine* engine);
void                    simplogic_canvas_destroy(SimplogicCanvasContext* ctx);
bool                    simplogic_canvas_register(KmCartridge* cart, SimplogicCanvasContext* ctx);

#endif /* SIMPLOGIC_CANVAS_H */
