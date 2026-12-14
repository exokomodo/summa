"""Shared C compiler options for first-party summa, komodo, and bred targets."""

# C23, no extensions, warnings are errors. c2x rather than c23 so GCC 13 accepts it.
# -fno-strict-aliasing: summa/array.h's SUMMA_ARRAY_GENERATE_TYPE_* macros give every
# generated collection type the same layout as SummaArray_t and cast between them.
SUMMA_COPTS = [
    "-std=c2x",
    "-Wall",
    "-Wextra",
    "-Wpedantic",
    "-Werror",
    "-fno-strict-aliasing",
]
