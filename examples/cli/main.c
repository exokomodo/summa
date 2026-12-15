#define SUMMA_CLI_IMPLEMENTATION
#include <summa/cli/cli.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char** argv) {
    bool               verbose    = false;
    const char*        output     = nullptr;
    int64_t            jobs       = 4;
    bool               release    = false;
    SummaCliStringList includes   = {};
    int64_t            iterations = 100;
    double             timeout    = 10.0;
    const char*        filter     = nullptr;

    const SummaCliOptDef root_opts[] = {
        {
            .short_name = 'v',
            .long_name  = "verbose",
            .help       = "Enable verbose diagnostics",
            .kind       = SUMMA_CLI_BOOL,
            .out_bool   = &verbose,
        },
    };

    const SummaCliOptDef build_opts[] = {
        {
            .short_name = 'o',
            .long_name  = "output",
            .value_name = "PATH",
            .help       = "Output binary path",
            .kind       = SUMMA_CLI_STRING,
            .required   = true,
            .out_str    = &output,
        },
        {
            .short_name    = 'j',
            .long_name     = "jobs",
            .value_name    = "N",
            .help          = "Parallel build jobs",
            .kind          = SUMMA_CLI_INT64,
            .default_value = {.i64 = 4},
            .out_i64       = &jobs,
        },
        {
            .short_name = 'I',
            .long_name  = "include",
            .value_name = "DIR",
            .help       = "Add include directory",
            .kind       = SUMMA_CLI_STRING_LIST,
            .out_list   = &includes,
        },
        {
            .long_name = "release",
            .help      = "Enable release optimizations",
            .kind      = SUMMA_CLI_BOOL,
            .out_bool  = &release,
        },
    };

    const SummaCliOptDef bench_opts[] = {
        {
            .short_name    = 'n',
            .long_name     = "iterations",
            .value_name    = "COUNT",
            .help          = "Number of iterations",
            .kind          = SUMMA_CLI_INT64,
            .default_value = {.i64 = 100},
            .out_i64       = &iterations,
        },
        {
            .short_name    = 't',
            .long_name     = "timeout",
            .value_name    = "SEC",
            .help          = "Timeout in seconds",
            .kind          = SUMMA_CLI_DOUBLE,
            .default_value = {.f64 = 10.0},
            .out_f64       = &timeout,
        },
        {
            .long_name  = "filter",
            .value_name = "PATTERN",
            .help       = "Filter benchmark cases",
            .kind       = SUMMA_CLI_STRING,
            .out_str    = &filter,
        },
    };

    const SummaCliSubcommand subcommands[] = {
        {
            .name             = "build",
            .summary          = "Compile sources into an output binary",
            .options          = build_opts,
            .option_count     = sizeof(build_opts) / sizeof(build_opts[0]),
            .min_positionals  = 1u,
            .max_positionals  = SUMMA_CLI_UNBOUNDED,
            .positional_usage = "<SOURCES...>",
        },
        {
            .name             = "bench",
            .summary          = "Run benchmark suites",
            .options          = bench_opts,
            .option_count     = sizeof(bench_opts) / sizeof(bench_opts[0]),
            .min_positionals  = 0u,
            .max_positionals  = 1u,
            .positional_usage = "[SUITE]",
        },
    };

    const SummaCliApp app = {
        .name             = "summa-tool",
        .version          = "1.0.0",
        .summary          = "Example multi-subcommand CLI powered by summa/cli/cli.h",
        .options          = root_opts,
        .option_count     = sizeof(root_opts) / sizeof(root_opts[0]),
        .subcommands      = subcommands,
        .subcommand_count = sizeof(subcommands) / sizeof(subcommands[0]),
    };

    SummaCliResult res = summa_cli_parse(&app, argc, argv);
    if (res.status == SUMMA_CLI_HELP) {
        printf("%s", res.help_text);
        summa_cli_result_free(&res);
        return 0;
    }
    if (res.status == SUMMA_CLI_VERSION) {
        printf("%s %s\n", app.name, app.version);
        summa_cli_result_free(&res);
        return 0;
    }
    if (res.status == SUMMA_CLI_ERROR) {
        fprintf(stderr, "error: %s\n", res.error_message);
        summa_cli_print_help(&app, res.subcommand_name, stderr);
        summa_cli_result_free(&res);
        return 2;
    }

    if (res.subcommand_name == nullptr) {
        summa_cli_print_help(&app, nullptr, stdout);
        summa_cli_result_free(&res);
        return 0;
    }

    if (strcmp(res.subcommand_name, "build") == 0) {
        printf("build: output=%s jobs=%lld release=%s verbose=%s\n",
               output,
               (long long)jobs,
               release ? "true" : "false",
               verbose ? "true" : "false");
        for (size_t i = 0u; i < includes.count; i++) {
            printf("  include: %s\n", includes.items[i]);
        }
        for (size_t i = 0u; i < res.positional_count; i++) {
            printf("  source:  %s\n", res.positionals[i]);
        }
    } else if (strcmp(res.subcommand_name, "bench") == 0) {
        const char* suite = (res.positional_count > 0u) ? res.positionals[0] : "all";
        printf("bench: suite=%s iterations=%lld timeout=%.2f filter=%s verbose=%s\n",
               suite,
               (long long)iterations,
               timeout,
               (filter != nullptr) ? filter : "*",
               verbose ? "true" : "false");
    }

    summa_cli_result_free(&res);
    return 0;
}
