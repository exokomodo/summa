#include <komodo/km_sdl3.h>
#include <pixelart/pixelart_kernel.h>

int main(int argc, char** argv) {
    return km_kernel_run_standalone(pixelart_kernel_vtable(), argc, argv);
}
