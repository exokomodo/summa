#include <komodo/km_sdl3.h>
#include <modeler/modeler_kernel.h>

int main(int argc, char** argv) {
    return km_kernel_run_standalone(modeler_kernel_vtable(), argc, argv);
}
