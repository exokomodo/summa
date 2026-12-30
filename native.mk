# Builds and tests everything `bazel build //...` does with only GNU make (3.81 or newer), a C23
# compiler, and SDL3 found by pkg-config.
#
#   make -f native.mk -j8 test CONFIG=release
#
# Sources are found by layout, so a new library test, example, benchmark, or application needs no
# change here. Output goes to out/<config>/. _main/ in there mirrors the repository like Bazel's
# runfiles do: binaries next to links to the data they read. Tests run from it.

SHELL := /bin/sh
.DEFAULT_GOAL := help
.DELETE_ON_ERROR:
.SUFFIXES:

# asan (debug + ASan/UBSan) or release, as in .bazelrc.
CONFIG ?= asan
# 0 leaves out everything that needs SDL3.
SDL ?= 1

OUT := $(CURDIR)/out/$(CONFIG)
OBJ := $(OUT)/obj
GEN := $(OUT)/gen
M   := $(OUT)/_main

ifeq ($(CONFIG),asan)
MODE     := -g -O1 -fno-omit-frame-pointer
SANITIZE := -fsanitize=address,undefined -fno-sanitize-recover=all
else ifeq ($(CONFIG),release)
MODE := -O2 -DNDEBUG
else
$(error CONFIG is '$(CONFIG)'; use CONFIG=asan or CONFIG=release)
endif

# ── Sources ──────────────────────────────────────────────────────────────────

# An application is a top-level directory with src/*.c.
APP_SRCS := $(wildcard */src/*.c)
APPS     := $(sort $(foreach s,$(APP_SRCS),$(firstword $(subst /, ,$(s)))))
MAINS    := $(wildcard */main.c examples/*/main.c benchmarks/*/main.c)
GUI      := $(shell grep -l 'komodo/km_sdl3.h' $(MAINS))
FIXTURES := $(patsubst tests/hot_reload_fixtures/mod_%.c,$(M)/tests/hot_reload_fixtures/libmod_%.so,\
              $(wildcard tests/hot_reload_fixtures/mod_*.c))

LIB_TESTS := $(patsubst %.test.c,%,$(shell find tests -name '*.test.c'))
APP_TESTS := $(patsubst %.test.c,%,$(wildcard $(APPS:%=%/tests/*.test.c)))

# Daybreak programs compile to C, and so are tests. A few are also built with debug maps.
DAY_PROGS := $(patsubst daybreak/examples/%.day,%,$(wildcard daybreak/examples/*.day daybreak/examples/euler/0*.day))
DAY_DEBUG := euler/001 enum match
DAY_TESTS := $(DAY_PROGS:%=daybreak/prog/%) $(DAY_DEBUG:%=daybreak/prog_debug/%)

ifeq ($(SDL),0)
APP_SRCS  := $(filter-out komodo/src/km_sdl3.c,$(APP_SRCS))
MAINS     := $(filter-out $(GUI),$(MAINS))
# These run the bred and komodo binaries.
NO_SDL    := bred/tests/bred_mcp komodo/tests/komodo_console
APP_TESTS := $(filter-out $(NO_SDL),$(APP_TESTS))
else
SDL_CFLAGS := $(patsubst -I%,-isystem%,$(shell pkg-config --cflags sdl3 2>/dev/null))
SDL_LIBS   := $(shell pkg-config --libs sdl3 2>/dev/null)
# km_sdl3.c calls the Objective-C runtime on macOS.
LIBOBJC    := $(if $(filter Darwin,$(shell uname -s)),-lobjc)
ifeq ($(SDL_LIBS),)
ifneq ($(filter-out help list clean,$(MAKECMDGOALS)),)
define NO_SDL_ERROR
pkg-config cannot find SDL3, which the windowed applications link.
  macOS:         brew install sdl3 pkgconf
  Debian/Ubuntu: sudo apt-get install libsdl3-dev pkg-config
Or leave those applications out with SDL=0
endef
$(error $(NO_SDL_ERROR))
endif
endif
endif

TESTS := $(sort $(LIB_TESTS) $(APP_TESTS) $(DAY_TESTS))

# <app>/main.c -> <app>/<app>, except that spitball's binary is spitball/sandbox.
app_bin = $(M)/$(1)/$(if $(filter spitball,$(1)),sandbox,$(1))
APP_MAINS  := $(filter $(APPS:%=%/main.c),$(MAINS))
APP_BINS   := $(foreach a,$(APP_MAINS:%/main.c=%),$(call app_bin,$(a)))
DEMOS      := $(patsubst %/main.c,$(M)/%,$(filter examples/% benchmarks/%,$(MAINS)))
# Benchmarks of an application also link it.
APP_DEMOS  := $(filter $(APPS:%=$(M)/benchmarks/%_%),$(DEMOS))
GUI_BINS   := $(foreach a,$(patsubst %/main.c,%,$(filter $(APPS:%=%/main.c),$(GUI))),$(call app_bin,$(a))) \
              $(patsubst %/main.c,$(M)/%,$(filter benchmarks/%,$(GUI)))

OBJS := $(APP_SRCS:%.c=$(OBJ)/%.o) $(MAINS:%.c=$(OBJ)/%.o) \
        $(patsubst %,$(OBJ)/%.test.o,$(LIB_TESTS) $(APP_TESTS)) $(DAY_TESTS:%=$(OBJ)/%.o)

# Files that apps and their tests open by repository path.
DATA := $(addprefix $(M)/,include $(wildcard $(foreach a,$(APPS),\
          $(addprefix $(a)/,include lib lisp cartridges cartridge.scm examples tests/data))))

# ── Flags ────────────────────────────────────────────────────────────────────

# WARNINGS matches SUMMA_COPTS in defs.bzl.
WARNINGS := -Wall -Wextra -Wpedantic -Werror
INCLUDES := -iquote . -iquote $(GEN) -Iinclude
LIBS     := -lm -ldl -pthread

COMPILE = $(CC) -std=c2x $(WARNINGS) $(MODE) $(SANITIZE) $(INCLUDES) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@
LINK    = $(CC) $(MODE) $(SANITIZE) $(LDFLAGS) $(filter %.o %.a,$^) $(LIBS) $(LDLIBS) -o $@
say     = @mkdir -p $(@D) && echo "$(1) $(@:$(CURDIR)/%=%)"

# ── Targets ──────────────────────────────────────────────────────────────────

.PHONY: help
help: ## Show this help
	@echo "Usage: make -f native.mk [-j<n>] <target> [CONFIG=asan|release] [SDL=0] [CC=<compiler>]"
	@echo
	@awk -F ':.*## ' '/^[a-z]+:.*## / { printf "  %-8s %s\n", $$1, $$2 }' native.mk
	@echo
	@echo "Run one test with 'make -f native.mk run/<test>', e.g. run/tests/array. 'list' prints them all."

.PHONY: build
build: $(APP_BINS) $(DEMOS) $(TESTS:%=$(M)/%) $(FIXTURES) $(DATA) ## Build everything
	@echo "Built $(words $(APP_BINS)) applications, $(words $(DEMOS)) examples and benchmarks, and $(words $(TESTS)) tests in $(M:$(CURDIR)/%=%)"
ifeq ($(SDL),0)
	@echo "SDL=0 left out the binaries of $(GUI) and the tests that run them: $(NO_SDL)"
endif

# A second make, so that no test with a deadline runs while the build still has every core.
.PHONY: test
test: build ## Build everything, then run every test
	@$(MAKE) -f native.mk run

.PHONY: run
run: $(TESTS:%=run/%)
	@failed="$$(cd $(OUT)/results && grep -l FAIL $(TESTS) || true)"; \
	if [ -n "$$failed" ]; then \
		echo "$$(echo "$$failed" | wc -l | tr -d ' ') of $(words $(TESTS)) tests failed:"; \
		echo "$$failed" | sed 's/^/  /'; \
		exit 1; \
	fi; \
	echo "$(words $(TESTS)) of $(words $(TESTS)) tests passed"

.PHONY: list
list: ## Print the name of every test
	@printf '%s\n' $(TESTS)

.PHONY: clean
clean: ## Remove the output of every CONFIG
	rm -rf $(CURDIR)/out

# ── Rules ────────────────────────────────────────────────────────────────────

$(OBJ)/%.o: %.c native.mk
	$(call say,CC)
	@$(COMPILE)

$(OBJ)/%.o: $(GEN)/%.c native.mk
	$(call say,CC)
	@$(COMPILE)

# Objects that belong to, or link with, an application.
APP_OBJS := $(filter $(APPS:%=$(OBJ)/%/%.o) $(APP_DEMOS:$(M)/%=$(OBJ)/%/main.o),$(OBJS))
$(APP_OBJS): INCLUDES += $(APPS:%=-I%/include) -isystem sqlite/vendor -DSUMMA_SCHEME_THREADSAFE
$(OBJ)/komodo/src/km_sdl3.o $(GUI:%.c=$(OBJ)/%.o): INCLUDES += $(SDL_CFLAGS)
$(OBJ)/komodo/src/km_cartridge.o: $(GEN)/komodo/src/km_lisp.inc
# Upstream code, with the flags sqlite/BUILD.bazel gives it, for the reasons there.
$(OBJ)/sqlite/src/sqlite3_impl.o: WARNINGS := -w -fwrapv
$(OBJ)/sqlite/src/sqlite3_impl.o: SANITIZE += -fno-sanitize=nonnull-attribute

$(GEN)/komodo/src/km_lisp.inc: komodo/embed_lisp.sh $(wildcard komodo/lisp/komodo/*.sld)
	$(call say,GEN)
	@$^ > $@

# ponytail: every application in one archive, from which the linker takes the objects a binary refers
# to. A change to any of them links them all again; use an archive per application if that gets slow.
APPS_LIB := $(OUT)/libapps.a
$(APPS_LIB): $(APP_SRCS:%.c=$(OBJ)/%.o)
	$(call say,AR)
	@rm -f $@ && $(AR) rcs $@ $^

$(foreach a,$(APP_MAINS:%/main.c=%),$(eval $(call app_bin,$(a)): $(OBJ)/$(a)/main.o $(APPS_LIB)))
$(APP_DEMOS) $(APP_TESTS:%=$(M)/%): $(APPS_LIB)
$(GUI_BINS): LIBS += $(SDL_LIBS) $(LIBOBJC)

$(APP_BINS):
	$(call say,LINK)
	@$(LINK)

$(DEMOS): $(M)/%: $(OBJ)/%/main.o
	$(call say,LINK)
	@$(LINK)

$(patsubst %,$(M)/%,$(LIB_TESTS) $(APP_TESTS)): $(M)/%: $(OBJ)/%.test.o
	$(call say,LINK)
	@$(LINK)

$(DAY_TESTS:%=$(M)/%): $(M)/%: $(OBJ)/%.o
	$(call say,LINK)
	@$(LINK)

DAYBREAK := $(call app_bin,daybreak)
.SECONDARY: $(DAY_TESTS:%=$(GEN)/%.c)
$(GEN)/daybreak/prog/%.c: daybreak/examples/%.day $(DAYBREAK) $(wildcard daybreak/examples/*.day daybreak/examples/*/*.day)
	$(call say,GEN)
	@$(DAYBREAK) emit -I daybreak/examples $< -o $@

$(GEN)/daybreak/prog_debug/%.c: daybreak/examples/%.day $(DAYBREAK) $(wildcard daybreak/examples/*.day daybreak/examples/*/*.day)
	$(call say,GEN)
	@$(DAYBREAK) emit -g --debug-map $(@:.c=.daymap.json) -I daybreak/examples $< -o $@

# The test loads these with dlopen, so they stay free of the sanitizers.
$(FIXTURES): $(M)/tests/hot_reload_fixtures/libmod_%.so: tests/hot_reload_fixtures/mod_%.c native.mk
	$(call say,LINK)
	@$(CC) -std=c2x $(WARNINGS) $(MODE) $(INCLUDES) $(CPPFLAGS) $(CFLAGS) -fPIC -shared $(LDFLAGS) $< -o $@

$(DATA):
	@mkdir -p $(@D) && ln -sfn $(@:$(M)/%=$(CURDIR)/%) $@

# ── Running tests ────────────────────────────────────────────────────────────

# As under Bazel, a test gets a clean environment, a scratch directory of its own, and no HOME.
.PHONY: $(TESTS:%=run/%)
$(TESTS:%=run/%): run/%: $(M)/% | $(DATA) $(FIXTURES)
	@result=$(OUT)/results/$*; mkdir -p "$$(dirname $$result)"; \
	tmp="$$(mktemp -d)"; \
	if (cd $(M) && env -i PATH="$$PATH" TMPDIR="$$tmp" TEST_TMPDIR="$$tmp" TEST_SRCDIR=$(OUT) $(M)/$*) \
		> $$result.log 2>&1; then \
		echo PASS > $$result; echo "PASS $*"; \
	else \
		echo "FAIL (exit $$?)" > $$result; cat $$result.log; echo "FAIL $*"; \
	fi; \
	rm -rf "$$tmp"

# Tests that run an application, as `data` in its BUILD.bazel says.
ifneq ($(SDL),0)
run/bred/tests/bred_mcp: | $(call app_bin,bred)
run/komodo/tests/komodo_console: | $(call app_bin,komodo)
endif
run/bred/tests/bred_dbg_e2e: | $(DAYBREAK)

-include $(OBJS:.o=.d)
