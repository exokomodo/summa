"""Shared C compiler options for first-party summa, komodo, and bred targets."""

# C23, no extensions, warnings are errors. c2x rather than c23 so GCC 13 accepts it.
SUMMA_COPTS = [
    "-std=c2x",
    "-Wall",
    "-Wextra",
    "-Wpedantic",
    "-Werror",
]
