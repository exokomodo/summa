#include <komodo/km_sdl3.h>
#include <texture/texture_kernel.h>

int main(int argc, char** argv) {
    return km_kernel_run_standalone(texture_kernel_vtable(), argc, argv);
}
