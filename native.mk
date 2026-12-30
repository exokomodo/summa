# Builds and tests everything with make alone: no Bazel, only a C compiler and
# SDL3. Run it as `make native` or `make native/test` from the repository root.
#
# Programs land in build/native/<CONFIG>/ where Bazel has them in bazel-bin/,
# next to links to the files they read, so tests run from there as they do from
# Bazel's runfiles. Sources, tests, examples, benchmarks and <app>/main.c
# directories are found by name, so a new one needs nothing here.
#
# Keep this file working in GNU make 3.81, which is what macOS ships.

.DEFAULT_GOAL := all
.DELETE_ON_ERROR:
.SECONDARY:
.SUFFIXES:

CONFIG ?= asan
SDL    ?= 1

OUT := build/native/$(CONFIG)
OBJ := $(OUT)/obj

comma := ,

# ── Flags: SUMMA_COPTS in defs.bzl, and the configs in .bazelrc ──

SUMMA_COPTS := -std=c2x -Wall -Wextra -Wpedantic -Werror
COMMON      := -U_FORTIFY_SOURCE -fstack-protector -fno-omit-frame-pointer
LIBS        := -lm -ldl -pthread

ifeq ($(CONFIG),asan)
OPT      := -g -O1
SANITIZE := -fsanitize=address -fsanitize=undefined -fno-sanitize-recover=all
else ifeq ($(CONFIG),release)
OPT      := -g0 -O2 -DNDEBUG -D_FORTIFY_SOURCE=1
SANITIZE :=
else
$(error Unknown CONFIG '$(CONFIG)'; use CONFIG=asan or CONFIG=release)
endif

# ── SDL3: SDL_PREFIX if given, then pkg-config, then the usual prefixes ──

ifeq ($(SDL),1)
ifndef SDL_PREFIX
SDL_LIBS := $(shell pkg-config --libs sdl3 2>/dev/null)
ifneq ($(SDL_LIBS),)
SDL_CFLAGS := $(patsubst -I%,-isystem%,$(shell pkg-config --cflags sdl3))
SDL_LIBS   += $(filter-out $(SDL_LIBS),-Wl$(comma)-rpath$(comma)$(shell pkg-config --variable=libdir sdl3))
else
SDL_PREFIX := $(patsubst %/include/SDL3/SDL.h,%,$(firstword $(wildcard \
	$(addsuffix /include/SDL3/SDL.h,/opt/homebrew /usr/local /home/linuxbrew/.linuxbrew /usr))))
endif
endif
ifdef SDL_PREFIX
ifneq ($(wildcard $(SDL_PREFIX)/include/SDL3/SDL.h),)
# The compiler searches /usr by itself, and must do so in its own order.
SDL_CFLAGS := $(patsubst %,-isystem%/include,$(filter-out /usr,$(SDL_PREFIX)))
SDL_LIBS   := $(patsubst %,-L%/lib -Wl$(comma)-rpath$(comma)%/lib,$(filter-out /usr,$(SDL_PREFIX))) -lSDL3
endif
endif
ifeq ($(SDL_LIBS),)
define SDL_MISSING
SDL3 not found$(if $(SDL_PREFIX), in SDL_PREFIX=$(SDL_PREFIX)). Install it:
  macOS, or Linux with Homebrew:  brew install sdl3
  Debian 13, Ubuntu 25.04:        sudo apt-get install libsdl3-dev
  Fedora:                         sudo dnf install SDL3-devel
  Arch:                           sudo pacman -S sdl3
  Anywhere else:                  https://github.com/libsdl-org/SDL/blob/main/INSTALL.md
Then try again. Add SDL_PREFIX=<dir> if it is in <dir>/include and <dir>/lib,
or SDL=0 to build everything that does not need a window
endef
$(error $(SDL_MISSING))
endif
else ifneq ($(SDL),0)
$(error Unknown SDL '$(SDL)'; use SDL=1, or SDL=0 to leave out what needs a window)
endif

# ── What there is to build ──

APPS       := $(patsubst %/main.c,%,$(wildcard */main.c))
APP_MAINS  := $(APPS:%=%/main.c)
TESTS      := $(shell find tests -name '*.test.c')
APP_TESTS  := $(wildcard $(APPS:%=%/tests/*.test.c))
EXAMPLES   := $(wildcard examples/*/main.c)
BENCHMARKS := $(wildcard benchmarks/*/main.c)
# benchmarks/<app>_<name> is a benchmark of that application, and links it.
APP_BENCHMARKS := $(foreach app,$(APPS),$(filter benchmarks/$(app)_%,$(BENCHMARKS)))
FIXTURES   := $(patsubst tests/hot_reload_fixtures/mod_%.c,$(OUT)/tests/hot_reload_fixtures/libmod_%.so,\
	$(wildcard tests/hot_reload_fixtures/mod_*.c))
DAY_SOURCES := $(shell find daybreak/examples -name '*.day')
DAYBREAK    := $(patsubst daybreak/examples/%.day,%,$(shell grep -l '^fun main ' $(DAY_SOURCES)))

# Programs that open a window are the ones that include the SDL3 backend.
WINDOW_SRC   := komodo/src/km_sdl3.c
WINDOW_MAINS := $(shell grep -l 'komodo/km_sdl3.h' $(APP_MAINS) $(APP_BENCHMARKS))
APP_SRCS     := $(filter-out $(WINDOW_SRC),$(wildcard $(APPS:%=%/src/*.c)))
# The linker takes from here only what a program uses. Named after its members,
# so that one whose source is gone does not linger.
APP_LIB      := $(OUT)/libapps-$(firstword $(shell echo $(APP_SRCS) | cksum)).a

# Program names under $(OUT), from source names. An application is named after
# its directory, apart from spitball/sandbox.
test_name = $(if $(filter tests/%,$(1)),tests/$(notdir $(1:.test.c=)),$(1:.test.c=))
app_name  = $(1)/$(if $(filter spitball,$(1)),sandbox,$(1))
main_name = $(if $(filter $(APP_MAINS),$(1)),$(call app_name,$(1:/main.c=)),$(1:/main.c=))

ALL_TESTS := $(TESTS) $(APP_TESTS)
MAINS     := $(EXAMPLES) $(BENCHMARKS) $(APP_MAINS)
ifeq ($(SDL),0)
MAINS     := $(filter-out $(WINDOW_MAINS),$(MAINS))
# These tests are built, but start a program that is not.
NO_RUN    := $(sort $(foreach main,$(filter $(APP_MAINS),$(WINDOW_MAINS)),\
	$(shell grep -lE '["| ]$(call main_name,$(main)) ' $(APP_TESTS))))
endif

DAYBREAK_TESTS := $(DAYBREAK:%=daybreak/prog/%) $(DAYBREAK:%=daybreak/prog_debug/%)
RUN_TESTS := $(foreach test,$(filter-out $(NO_RUN),$(ALL_TESTS)),$(call test_name,$(test))) $(DAYBREAK_TESTS)
PROGRAMS  := $(foreach test,$(ALL_TESTS),$(call test_name,$(test))) $(DAYBREAK_TESTS) \
	$(foreach main,$(MAINS),$(call main_name,$(main)))

# What programs read, linked in beside them.
DATA := include $(filter-out %/src %/tests %/main.c %/BUILD.bazel,$(wildcard $(APPS:%=%/*))) \
	$(wildcard $(APPS:%=%/tests/data))

.PHONY: all test
all: $(PROGRAMS:%=$(OUT)/%) $(FIXTURES) $(DATA:%=$(OUT)/%)

# ── Compile ──

DEFS     := -Iinclude
APP_DEFS := -Iinclude $(APPS:%=-I%/include) -iquote $(OUT) -DSUMMA_SCHEME_THREADSAFE
objects   = $(patsubst %.c,$(OBJ)/%.o,$(1))
compile   = $(CC) $(SUMMA_COPTS) $(COMMON) $(OPT) $(CPPFLAGS) $(DEFS) $(CFLAGS) -MMD -MP

$(call objects,$(APP_SRCS) $(APP_MAINS) $(APP_TESTS) $(APP_BENCHMARKS)): DEFS := $(APP_DEFS)
$(call objects,$(WINDOW_SRC) $(WINDOW_MAINS)): DEFS := $(APP_DEFS) $(SDL_CFLAGS)
$(DAYBREAK_TESTS:%=$(OBJ)/%.o): DEFS := -Iinclude -Idaybreak/include

$(OBJ)/%.o: %.c native.mk
	@mkdir -p $(@D)
	@echo "CC   $<"
	@$(compile) $(SANITIZE) -c $< -o $@

# Generated sources.
$(OBJ)/%.o: $(OUT)/%.c native.mk
	@mkdir -p $(@D)
	@echo "CC   $<"
	@$(compile) $(SANITIZE) -c $< -o $@

# Not sanitized, as in tests/hot_reload_fixtures/BUILD.bazel.
$(FIXTURES): $(OUT)/tests/hot_reload_fixtures/libmod_%.so: tests/hot_reload_fixtures/mod_%.c native.mk
	@mkdir -p $(@D)
	@echo "LD   $@"
	@$(compile) -MF $(@:.so=.d) -fPIC -shared $(LDFLAGS) $< -o $@

# ── Generate ──

# One C string per line, so no literal is longer than C allows.
$(OUT)/komodo/src/km_lisp.inc: $(wildcard komodo/lisp/komodo/*.sld) native.mk
	@mkdir -p $(@D)
	@for lib in $(filter %.sld,$^); do \
		echo "static const char* const KM_LISP_$$(basename $$lib .sld | tr a-z A-Z)[] = {"; \
		sed -e 's/[\\"]/\\&/g' -e 's/.*/"&\\n",/' $$lib; \
		echo "nullptr};"; \
	done > $@

$(OBJ)/komodo/src/km_cartridge.o: $(OUT)/komodo/src/km_lisp.inc

$(DAYBREAK:%=$(OUT)/daybreak/prog/%.c): $(OUT)/daybreak/prog/%.c: daybreak/examples/%.day $(DAY_SOURCES) $(OUT)/daybreak/daybreak
	@mkdir -p $(@D)
	@$(OUT)/daybreak/daybreak emit -I daybreak/examples $< -o $@

$(DAYBREAK:%=$(OUT)/daybreak/prog_debug/%.c): $(OUT)/daybreak/prog_debug/%.c: daybreak/examples/%.day $(DAY_SOURCES) $(OUT)/daybreak/daybreak
	@mkdir -p $(@D)
	@$(OUT)/daybreak/daybreak emit -g --debug-map $(@:.c=.daymap.json) -I daybreak/examples $< -o $@

$(DATA:%=$(OUT)/%):
	@mkdir -p $(@D)
	@ln -sfn "$(CURDIR)/$(@:$(OUT)/%=%)" $@

# ── Link ──

$(APP_LIB): $(call objects,$(APP_SRCS))
	@echo "AR   $@"
	@$(AR) rcs $@ $^

$(PROGRAMS:%=$(OUT)/%):
	@mkdir -p $(@D)
	@echo "LD   $@"
	@$(CC) $(SANITIZE) $(LDFLAGS) -o $@ $(filter %.o,$^) $(filter %.a,$^) $(WINDOW_LIBS) $(LIBS)

$(foreach test,$(ALL_TESTS),$(eval $(OUT)/$(call test_name,$(test)): $(call objects,$(test))))
$(foreach main,$(MAINS),$(eval $(OUT)/$(call main_name,$(main)): $(call objects,$(main))))
$(foreach prog,$(DAYBREAK_TESTS),$(eval $(OUT)/$(prog): $(OBJ)/$(prog).o))

$(APP_TESTS:%.test.c=$(OUT)/%): $(APP_LIB)
$(foreach main,$(filter $(APP_MAINS) $(APP_BENCHMARKS),$(MAINS)),$(OUT)/$(call main_name,$(main))): $(APP_LIB)

ifeq ($(SDL),1)
WINDOW_PROGRAMS := $(foreach main,$(WINDOW_MAINS),$(OUT)/$(call main_name,$(main)))
$(WINDOW_PROGRAMS): $(call objects,$(WINDOW_SRC))
$(WINDOW_PROGRAMS): WINDOW_LIBS := $(SDL_LIBS) $(if $(filter Darwin,$(shell uname -s)),-lobjc)
endif

# ── Test ──

RUNS := $(RUN_TESTS:%=run/%)

.PHONY: $(RUNS)
test: $(RUNS)
	@echo "$(words $(RUNS)) tests passed"
ifneq ($(NO_RUN),)
	@echo "Not run, because SDL=0 leaves out the program they start: $(NO_RUN)"
endif

# Each test gets an empty directory as its home and for temporary files. The
# whole build comes first, since a test may start another program.
$(RUNS): run/%: all
	@tmp=$$(mktemp -d "$${TMPDIR:-/tmp}/summa.XXXXXX") || exit 1; \
	log=$(OUT)/$*.log; status=0; \
	(cd $(OUT) && TEST_TMPDIR="$$tmp" HOME="$$tmp" ./$*) > $$log 2>&1 < /dev/null || status=$$?; \
	rmdir "$$tmp" 2> /dev/null || true; \
	if [ $$status -eq 0 ]; then echo "PASS $*"; exit 0; fi; \
	cat $$log; \
	echo "FAIL $* (exit $$status). Run it again: cd $(OUT) && ./$*"; \
	exit $$status

-include $(shell find $(OUT) -name '*.d' 2>/dev/null)
