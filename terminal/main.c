#define _POSIX_C_SOURCE 200809L
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <komodo/km_sdl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <terminal/terminal_kernel.h>
#include <time.h>

static int run_cartridge_mode(const char* cart_path, bool headless, uint32_t frames, uint32_t width, uint32_t height) {
    KmEngine eng = {0};
    if (!km_engine_init(&eng, width, height, 1u))
        return 1;
    void* st = terminal_kernel_vtable()->create(&eng, nullptr);
    if (!st) {
        km_engine_free(&eng);
        return 1;
    }
    KmCartridge* cart     = km_cartridge_create(&eng);
    char         err[256] = {0};
    if (!cart || !terminal_kernel_register_scheme(cart, st, err, sizeof(err)) ||
        !km_cartridge_load_file(cart, cart_path, err, sizeof(err))) {
        fprintf(stderr, "terminal cartridge error: %s\n", err[0] ? err : "failed");
        if (cart)
            km_cartridge_destroy(cart);
        terminal_kernel_vtable()->destroy(st);
        km_engine_free(&eng);
        return 1;
    }

    int rc = 0;
    if (headless) {
        for (uint32_t i = 0; i < (frames ? frames : 1u); ++i) {
            if (!km_cartridge_step(cart, 1.0f / 60.0f, i + 1u == (frames ? frames : 1u), err, sizeof(err))) {
                fprintf(stderr, "terminal cartridge step: %s\n", err);
                rc = 1;
                break;
            }
        }
    } else {
        KmWindow* win = km_window_open("Summa Terminal Cartridge", width, height, err, sizeof(err));
        if (!win) {
            fprintf(stderr, "terminal window open: %s\n", err);
            rc = 1;
        } else {
            uint32_t f = 0u;
            while (!eng.quit_requested && (frames == 0u || f < frames)) {
                km_window_poll(win, &eng);
                if (eng.quit_requested)
                    break;
                if (!km_cartridge_step(cart, 1.0f / 60.0f, false, err, sizeof(err))) {
                    fprintf(stderr, "terminal cartridge step: %s\n", err);
                    rc = 1;
                    break;
                }
                if (!km_window_present(win, &eng, err, sizeof(err))) {
                    rc = 1;
                    break;
                }
                f++;
                struct timespec ts = {.tv_sec = 0, .tv_nsec = 16000000L};
                nanosleep(&ts, nullptr);
            }
            km_window_close(win);
        }
    }
    km_cartridge_destroy(cart);
    terminal_kernel_vtable()->destroy(st);
    km_engine_free(&eng);
    return rc;
}

int main(int argc, char** argv) {
    bool        cart_mode = false;
    bool        headless  = false;
    uint32_t    frames    = 0u;
    uint32_t    width     = 960u;
    uint32_t    height    = 600u;
    const char* cart_path = "terminal/cartridge.scm";
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--cartridge") == 0) {
            cart_mode = true;
            if (i + 1 < argc && argv[i + 1][0] != '-')
                cart_path = argv[++i];
        } else if (strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = (uint32_t)strtoul(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            width = (uint32_t)strtoul(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            height = (uint32_t)strtoul(argv[++i], nullptr, 10);
        }
    }
    if (cart_mode)
        return run_cartridge_mode(cart_path, headless, frames, width, height);
    return km_kernel_run_standalone(terminal_kernel_vtable(), argc, argv);
}
