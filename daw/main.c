#include <daw/daw_kernel.h>
#include <komodo/km_sdl3.h>

int main(int argc, char** argv) {
    return km_kernel_run_standalone(daw_kernel_vtable(), argc, argv);
}
