SHELL := /bin/bash
.SHELLFLAGS = -e -c
.DEFAULT_GOAL := help
.ONESHELL:
.SILENT:
MAKEFLAGS += --no-print-directory

ifneq (,$(wildcard ./.env))
    include .env
    export
endif

UNAME_S := $(shell uname -s)

# asan (debug + ASan/UBSan, the default) or release. See .bazelrc.
CONFIG ?= asan

# Parallel jobs for the native targets. Bazel picks its own.
JOBS ?= $(shell getconf _NPROCESSORS_ONLN)

PREFIX ?= $(HOME)/.local/bin
DEBUG_CONFIG ?= asan
APPS ?= bred daw daybreak komodo modeler pixelart sfx simplogic spitball studio terminal texture

.PHONY: setup
setup: setup/hooks setup/tools ## Install all dependencies and development tools

.PHONY: setup/hooks
setup/hooks: ## Install git hooks
	ln -sf "$(PWD)/git/hooks/pre-commit" .git/hooks/pre-commit
	echo "✅ Git hooks installed"

.PHONY: setup/tools
setup/tools: ## Install development tools
ifeq ($(UNAME_S),Linux)
	sudo apt-get update
	sudo apt-get install -y \
		build-essential \
		gdb
	sudo curl -fsSL -o /usr/local/bin/bazel \
		"https://github.com/bazelbuild/bazelisk/releases/latest/download/bazelisk-linux-$$(dpkg --print-architecture)"
	sudo chmod +x /usr/local/bin/bazel
	curl -o /tmp/llvm.sh https://apt.llvm.org/llvm.sh
	chmod +x /tmp/llvm.sh
	sudo /tmp/llvm.sh 22
	sudo apt-get install -y clang-format-22
	sudo ln -sf /usr/bin/clang-format-22 /usr/bin/clang-format
else ifeq ($(UNAME_S),Darwin)
	xcode-select -p >/dev/null 2>&1 || xcode-select --install
	brew install \
		bazelisk \
		clang-format
else
	echo "Unsupported OS: $(UNAME_S)"
	exit 1
endif

.PHONY: benchmark
benchmark: ## Build and run the scheme evaluator benchmark (BENCHMARK_ARGS="--help" for its options)
	if [ "$(CONFIG)" != "release" ]; then
		echo "Building with --config=$(CONFIG); run 'make benchmark CONFIG=release' for numbers worth quoting."
	fi
	bazel run --config=$(CONFIG) //benchmarks:scheme -- $(BENCHMARK_ARGS)

.PHONY: brew/check
brew/check: ## Build, test & audit the Homebrew formulas from this checkout (BREW_APPS="bred daw" for a subset)
	./scripts/brew_check.sh $(BREW_APPS)

.PHONY: build
build: ## Build all targets (library is header-only; builds tests, examples and benchmarks)
	bazel build --config=$(CONFIG) //...

.PHONY: check
check: check/c check/markdown check/sqlite ## Check formatting and generated files

.PHONY: check/c
check/c: ## Check formatting for C
	$(MAKE) format/c/common CLANG_FORMAT_OPTIONS="--dry-run --Werror"

.PHONY: check/markdown
check/markdown: ## Check formatting for markdown
	npm run lint:markdown

.PHONY: check/sqlite
check/sqlite: ## Check that the generated SQLite bindings are current
	python3 sqlite/update.py --check

.PHONY: clean
clean: ## Remove build artifacts
	bazel clean

.PHONY: format
format: format/c format/markdown ## Format all files

.PHONY: format/c
format/c: ## Format all source files
	$(MAKE) format/c/common CLANG_FORMAT_OPTIONS="-i"

.PHONY: format/c/common
format/c/common: ## Format common source files
	git ls-files -z --cached --others --exclude-standard '*.h' '*.c' \
		| xargs -0 clang-format $(CLANG_FORMAT_OPTIONS)

.PHONY: format/markdown
format/markdown: ## Format all markdown files
	npm run format:markdown

.PHONY: install
install: ## Build (if missing) & symlink release apps into $(PREFIX)
	./scripts/install.sh --mode release --prefix "$(PREFIX)" --apps "$(APPS)" $(if $(filter 1 true yes,$(REBUILD)),--rebuild) $(if $(filter 1 true yes,$(NO_BUILD)),--no-build) $(if $(filter 1 true yes,$(FORCE)),--force)

.PHONY: install/debug install-debug
install/debug: ## Build (if missing) & symlink *-debug apps into $(PREFIX)
	./scripts/install.sh --mode debug --prefix "$(PREFIX)" --debug-config "$(DEBUG_CONFIG)" --apps "$(APPS)" $(if $(filter 1 true yes,$(REBUILD)),--rebuild) $(if $(filter 1 true yes,$(NO_BUILD)),--no-build) $(if $(filter 1 true yes,$(FORCE)),--force)

install-debug: install/debug

.PHONY: install/all install-all
install/all: ## Build (if missing) & symlink both release and *-debug apps into $(PREFIX)
	./scripts/install.sh --mode all --prefix "$(PREFIX)" --debug-config "$(DEBUG_CONFIG)" --apps "$(APPS)" $(if $(filter 1 true yes,$(REBUILD)),--rebuild) $(if $(filter 1 true yes,$(NO_BUILD)),--no-build) $(if $(filter 1 true yes,$(FORCE)),--force)

install-all: install/all

.PHONY: native
native: ## Build everything without Bazel (SDL=0 leaves out the windowed apps)
	$(MAKE) -f native.mk -j$(JOBS) build CONFIG=$(CONFIG)

.PHONY: native/clean
native/clean: ## Remove the output of the native build
	$(MAKE) -f native.mk clean

.PHONY: native/test
native/test: ## Build everything and run every test without Bazel
	$(MAKE) -f native.mk -j$(JOBS) test CONFIG=$(CONFIG)

.PHONY: test
test: ## Build and run all tests
	bazel test --config=$(CONFIG) //...

.PHONY: uninstall
uninstall: ## Remove installed summa symlinks from $(PREFIX)
	./scripts/install.sh --mode uninstall --prefix "$(PREFIX)" --apps "$(APPS)" $(if $(filter 1 true yes,$(FORCE)),--force)

.PHONY: verify-linux
verify-linux: ## Build & verify ASan/Release tests plus X11 & Wayland GUI smoke tests in Docker
	docker build -f docker/Dockerfile.linux-verify -t summa-linux-verify .
	docker run --rm --ipc=host -v "$(PWD):/workspace" -v summa-linux-bazel-cache:/root/.cache/bazel -w /workspace summa-linux-verify bash scripts/verify_linux.sh

env-%: ## Verify a required environment variable is set
	if [ -z "$($*)" ]; then \
		echo "Error: Environment variable '$*' is not set."; \
		exit 1; \
	fi

.PHONY: help
help: ## Display this help
	@awk 'BEGIN {FS = ":.*##"; printf "\nUsage:\n  make \033[36m\033[0m\n"} /^[a-zA-Z_\/-]+:.*?##/ { printf "  \033[36m%-20s\033[0m %s\n", $$1, $$2 } /^##@/ { printf "\n\033[1m%s\033[0m\n", substr($$0, 5) } ' $(MAKEFILE_LIST)
