#include <komodo/km_sdl3.h>
#include <sfx/sfx_kernel.h>

int main(int argc, char** argv) {
    return km_kernel_run_standalone(sfx_kernel_vtable(), argc, argv);
}
