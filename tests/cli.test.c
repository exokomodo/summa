#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/cli/cli.h>
#define SUMMA_CLI_IMPLEMENTATION
#include <summa/cli/cli.h>
#include <summa/cli/cli.h> /* verify include guard and implementation-once guard */

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void free_cli_result(SummaCliResult r) {
    summa_cli_result_free(&r);
}

typedef char* TestCliStr;

#define SCOPED_CLI_RESULT(var, init) SUMMA_TEST_SCOPED_VALUE(SummaCliResult, var, init, free_cli_result)
#define SCOPED_CLI_STR(var, init) SUMMA_TEST_SCOPED_VALUE(TestCliStr, var, init, summa_cli_free_string)

void test_cli_defaults_and_direct_outputs(void) {
    bool               verbose_set = true;
    bool               verbose     = false;
    bool               color       = false;
    int64_t            jobs        = 0;
    double             rate        = 0.0;
    const char*        config      = nullptr;
    SummaCliStringList includes    = {};

    const SummaCliOptDef opts[] = {
        {
            .short_name    = 'v',
            .long_name     = "verbose",
            .help          = "Enable verbose logging",
            .kind          = SUMMA_CLI_BOOL,
            .default_value = {.b = false},
            .out_set       = &verbose_set,
            .out_bool      = &verbose,
        },
        {
            .long_name     = "color",
            .help          = "Enable colored output",
            .kind          = SUMMA_CLI_BOOL,
            .default_value = {.b = true},
            .out_bool      = &color,
        },
        {
            .short_name    = 'j',
            .long_name     = "jobs",
            .value_name    = "N",
            .help          = "Worker thread count",
            .kind          = SUMMA_CLI_INT64,
            .default_value = {.i64 = 4},
            .out_i64       = &jobs,
        },
        {
            .short_name    = 'r',
            .long_name     = "rate",
            .help          = "Sampling rate",
            .kind          = SUMMA_CLI_DOUBLE,
            .default_value = {.f64 = 0.25},
            .out_f64       = &rate,
        },
        {
            .short_name    = 'c',
            .long_name     = "config",
            .value_name    = "PATH",
            .help          = "Config file path",
            .kind          = SUMMA_CLI_STRING,
            .default_value = {.str = "default.conf"},
            .out_str       = &config,
        },
        {
            .short_name = 'I',
            .long_name  = "include",
            .value_name = "DIR",
            .help       = "Include search directory",
            .kind       = SUMMA_CLI_STRING_LIST,
            .out_list   = &includes,
        },
        {
            .long_name = "tag",
            .help      = "Optional tag without default",
            .kind      = SUMMA_CLI_STRING,
        },
    };

    const SummaCliApp app = {
        .name         = "tool",
        .version      = "1.2.3",
        .summary      = "Test tool",
        .options      = opts,
        .option_count = sizeof(opts) / sizeof(opts[0]),
    };

    const char* argv[] = {"tool"};
    SCOPED_CLI_RESULT(res, summa_cli_parse_args(&app, 1, argv)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)res.status);
        SUMMA_TEST_ASSERT_NULL(res.subcommand_name);
        SUMMA_TEST_ASSERT_EQ(0u, res.subcommand_depth);
        SUMMA_TEST_ASSERT_EQ(0u, res.positional_count);

        SUMMA_TEST_ASSERT(!verbose_set);
        SUMMA_TEST_ASSERT(!verbose);
        SUMMA_TEST_ASSERT(color);
        SUMMA_TEST_ASSERT_EQ((int64_t)4, jobs);
        SUMMA_TEST_ASSERT(fabs(rate - 0.25) < 1e-12);
        SUMMA_TEST_ASSERT_EQ_STR("default.conf", config);
        SUMMA_TEST_ASSERT_EQ(0u, includes.count);
        SUMMA_TEST_ASSERT_NULL(includes.items);

        SUMMA_TEST_ASSERT(!summa_cli_has(&res, "verbose"));
        SUMMA_TEST_ASSERT(!summa_cli_has(&res, "-v"));
        SUMMA_TEST_ASSERT(!summa_cli_has(&res, "--jobs"));

        bool               got_bool = true;
        int64_t            got_i64  = 0;
        double             got_f64  = 0.0;
        const char*        got_str  = nullptr;
        const char*        got_tag  = "sentinel";
        SummaCliStringList got_list = {};

        SUMMA_TEST_ASSERT(summa_cli_get_bool(&res, "v", &got_bool));
        SUMMA_TEST_ASSERT(!got_bool);
        SUMMA_TEST_ASSERT(summa_cli_get_bool(&res, "--color", &got_bool));
        SUMMA_TEST_ASSERT(got_bool);
        SUMMA_TEST_ASSERT(summa_cli_get_i64(&res, "jobs", &got_i64));
        SUMMA_TEST_ASSERT_EQ((int64_t)4, got_i64);
        SUMMA_TEST_ASSERT(summa_cli_get_f64(&res, "-r", &got_f64));
        SUMMA_TEST_ASSERT(fabs(got_f64 - 0.25) < 1e-12);
        SUMMA_TEST_ASSERT(summa_cli_get_str(&res, "config", &got_str));
        SUMMA_TEST_ASSERT_EQ_STR("default.conf", got_str);
        SUMMA_TEST_ASSERT(summa_cli_get_str(&res, "tag", &got_tag));
        SUMMA_TEST_ASSERT_NULL(got_tag);
        SUMMA_TEST_ASSERT(summa_cli_get_str_list(&res, "include", &got_list));
        SUMMA_TEST_ASSERT_EQ(0u, got_list.count);
    }
}

void test_cli_all_value_kinds_long_and_short(void) {
    bool               verbose  = false;
    bool               dry_run  = true;
    int64_t            count    = 0;
    double             ratio    = 0.0;
    const char*        out_path = nullptr;
    SummaCliStringList includes = {};

    const SummaCliOptDef opts[] = {
        {.short_name = 'v', .long_name = "verbose", .kind = SUMMA_CLI_BOOL, .out_bool = &verbose},
        {.long_name = "dry-run", .kind = SUMMA_CLI_BOOL, .default_value = {.b = true}, .out_bool = &dry_run},
        {.short_name = 'n', .long_name = "count", .kind = SUMMA_CLI_INT64, .out_i64 = &count},
        {.short_name = 'r', .long_name = "ratio", .kind = SUMMA_CLI_DOUBLE, .out_f64 = &ratio},
        {.short_name = 'o', .long_name = "output", .kind = SUMMA_CLI_STRING, .out_str = &out_path},
        {.short_name = 'I', .long_name = "include", .kind = SUMMA_CLI_STRING_LIST, .out_list = &includes},
    };

    const SummaCliApp app = {
        .name         = "app",
        .options      = opts,
        .option_count = sizeof(opts) / sizeof(opts[0]),
    };

    const char* argv[] = {
        "app",
        "--verbose",
        "--dry-run=FALSE",
        "-n",
        "10",
        "-n-7",
        "--ratio=-3.5",
        "-o",
        "first.txt",
        "--output=final.txt",
        "-I",
        "dir1",
        "-Idir2",
        "--include=dir3",
        "--include",
        "dir4",
    };

    SCOPED_CLI_RESULT(res, summa_cli_parse_args(&app, (int)(sizeof(argv) / sizeof(argv[0])), argv)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)res.status);
        SUMMA_TEST_ASSERT(verbose);
        SUMMA_TEST_ASSERT(!dry_run);
        SUMMA_TEST_ASSERT_EQ((int64_t)-7, count);
        SUMMA_TEST_ASSERT(fabs(ratio - (-3.5)) < 1e-12);
        SUMMA_TEST_ASSERT_EQ_STR("final.txt", out_path);
        SUMMA_TEST_ASSERT_EQ(4u, includes.count);
        SUMMA_TEST_ASSERT_EQ_STR("dir1", includes.items[0]);
        SUMMA_TEST_ASSERT_EQ_STR("dir2", includes.items[1]);
        SUMMA_TEST_ASSERT_EQ_STR("dir3", includes.items[2]);
        SUMMA_TEST_ASSERT_EQ_STR("dir4", includes.items[3]);

        SUMMA_TEST_ASSERT(summa_cli_has(&res, "verbose"));
        SUMMA_TEST_ASSERT(summa_cli_has(&res, "dry-run"));
        SUMMA_TEST_ASSERT(summa_cli_has(&res, "-n"));
        SUMMA_TEST_ASSERT(summa_cli_has(&res, "--include"));

        bool               b = false;
        int64_t            n = 0;
        double             d = 0.0;
        const char*        s = nullptr;
        SummaCliStringList l = {};

        SUMMA_TEST_ASSERT(summa_cli_get_bool(&res, "--dry-run", &b));
        SUMMA_TEST_ASSERT(!b);
        SUMMA_TEST_ASSERT(summa_cli_get_i64(&res, "n", &n));
        SUMMA_TEST_ASSERT_EQ((int64_t)-7, n);
        SUMMA_TEST_ASSERT(summa_cli_get_f64(&res, "ratio", &d));
        SUMMA_TEST_ASSERT(fabs(d - (-3.5)) < 1e-12);
        SUMMA_TEST_ASSERT(summa_cli_get_str(&res, "-o", &s));
        SUMMA_TEST_ASSERT_EQ_STR("final.txt", s);
        SUMMA_TEST_ASSERT(summa_cli_get_str_list(&res, "I", &l));
        SUMMA_TEST_ASSERT_EQ(4u, l.count);

        /* Type mismatch and missing option lookups return false without mutating out. */
        int64_t sentinel_i = 999;
        SUMMA_TEST_ASSERT(!summa_cli_get_i64(&res, "verbose", &sentinel_i));
        SUMMA_TEST_ASSERT_EQ((int64_t)999, sentinel_i);
        SUMMA_TEST_ASSERT(!summa_cli_get_str(&res, "count", &s));
        SUMMA_TEST_ASSERT(!summa_cli_get_bool(&res, "nonexistent", &b));
        SUMMA_TEST_ASSERT(!summa_cli_get_bool(&res, "-", &b));
        SUMMA_TEST_ASSERT(!summa_cli_get_bool(&res, "--", &b));
        SUMMA_TEST_ASSERT(!summa_cli_get_bool(&res, "verbose", nullptr));
    }

    /* Also test --dry-run=true and --count <val> space-separated long option. */
    const char* argv2[] = {"app", "--dry-run=false", "--dry-run=1", "--count", "42", "--ratio", "1.25"};
    SCOPED_CLI_RESULT(res2, summa_cli_parse_args(&app, (int)(sizeof(argv2) / sizeof(argv2[0])), argv2)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)res2.status);
        SUMMA_TEST_ASSERT(dry_run);
        SUMMA_TEST_ASSERT_EQ((int64_t)42, count);
        SUMMA_TEST_ASSERT(fabs(ratio - 1.25) < 1e-12);
    }
}

void test_cli_bundled_short_flags(void) {
    bool    a = false;
    bool    b = false;
    bool    c = false;
    int64_t n = 0;

    const SummaCliOptDef opts[] = {
        {.short_name = 'a', .kind = SUMMA_CLI_BOOL, .out_bool = &a},
        {.short_name = 'b', .kind = SUMMA_CLI_BOOL, .out_bool = &b},
        {.short_name = 'c', .kind = SUMMA_CLI_BOOL, .out_bool = &c},
        {.short_name = 'n', .kind = SUMMA_CLI_INT64, .out_i64 = &n},
    };
    const SummaCliApp app = {
        .name         = "bundle",
        .options      = opts,
        .option_count = sizeof(opts) / sizeof(opts[0]),
    };

    const char* argv1[] = {"bundle", "-abc"};
    SCOPED_CLI_RESULT(r1, summa_cli_parse_args(&app, 2, argv1)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)r1.status);
        SUMMA_TEST_ASSERT(a);
        SUMMA_TEST_ASSERT(b);
        SUMMA_TEST_ASSERT(c);
    }

    a = false;
    b = false;
    c = false;
    n = 0;

    const char* argv2[] = {"bundle", "-abn12"};
    SCOPED_CLI_RESULT(r2, summa_cli_parse_args(&app, 2, argv2)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)r2.status);
        SUMMA_TEST_ASSERT(a);
        SUMMA_TEST_ASSERT(b);
        SUMMA_TEST_ASSERT(!c);
        SUMMA_TEST_ASSERT_EQ((int64_t)12, n);
    }

    a = false;
    b = false;
    n = 0;

    const char* argv3[] = {"bundle", "-abn", "99"};
    SCOPED_CLI_RESULT(r3, summa_cli_parse_args(&app, 3, argv3)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)r3.status);
        SUMMA_TEST_ASSERT(a);
        SUMMA_TEST_ASSERT(b);
        SUMMA_TEST_ASSERT_EQ((int64_t)99, n);
    }

    /* Bundled flag + built-in -h returns SUMMA_CLI_HELP cleanly. */
    const char* argv4[] = {"bundle", "-ah"};
    SCOPED_CLI_RESULT(r4, summa_cli_parse_args(&app, 2, argv4)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_HELP, (int)r4.status);
        SUMMA_TEST_ASSERT_NOT_NULL(r4.help_text);
        SUMMA_TEST_ASSERT(strstr(r4.help_text, "Usage: bundle") != nullptr);
    }
}

void test_cli_positionals_double_dash_and_lone_dash(void) {
    bool                 verbose = false;
    const char*          mode    = nullptr;
    const SummaCliOptDef opts[]  = {
        {.short_name = 'v', .long_name = "verbose", .kind = SUMMA_CLI_BOOL, .out_bool = &verbose},
        {.short_name = 'm', .long_name = "mode", .kind = SUMMA_CLI_STRING, .out_str = &mode},
    };
    const SummaCliApp app = {
        .name            = "cat",
        .options         = opts,
        .option_count    = sizeof(opts) / sizeof(opts[0]),
        .min_positionals = 1u,
        .max_positionals = SUMMA_CLI_UNBOUNDED,
    };

    const char* argv[] = {"cat", "-", "-v", "alpha.txt", "--mode", "fast", "--", "-v", "--help", "--unknown", "-"};
    SCOPED_CLI_RESULT(res, summa_cli_parse_args(&app, (int)(sizeof(argv) / sizeof(argv[0])), argv)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)res.status);
        SUMMA_TEST_ASSERT(verbose);
        SUMMA_TEST_ASSERT_EQ_STR("fast", mode);
        SUMMA_TEST_ASSERT_EQ(6u, res.positional_count);
        SUMMA_TEST_ASSERT_EQ_STR("-", res.positionals[0]);
        SUMMA_TEST_ASSERT_EQ_STR("alpha.txt", res.positionals[1]);
        SUMMA_TEST_ASSERT_EQ_STR("-v", res.positionals[2]);
        SUMMA_TEST_ASSERT_EQ_STR("--help", res.positionals[3]);
        SUMMA_TEST_ASSERT_EQ_STR("--unknown", res.positionals[4]);
        SUMMA_TEST_ASSERT_EQ_STR("-", res.positionals[5]);
    }
}

void test_cli_subcommands_and_hierarchy(void) {
    bool        global_verbose = false;
    bool        root_dry       = false;
    bool        build_release  = false;
    bool        build_dry      = false;
    int64_t     build_jobs     = 0;
    const char* set_scope      = nullptr;

    const SummaCliOptDef root_opts[] = {
        {.short_name = 'v', .long_name = "verbose", .kind = SUMMA_CLI_BOOL, .out_bool = &global_verbose},
        {.short_name = 'd', .long_name = "dry", .kind = SUMMA_CLI_BOOL, .out_bool = &root_dry},
    };
    const SummaCliOptDef build_opts[] = {
        {.short_name = 'r', .long_name = "release", .kind = SUMMA_CLI_BOOL, .out_bool = &build_release},
        /* Shadows root's -d/--dry */
        {.short_name = 'd', .long_name = "dry", .kind = SUMMA_CLI_BOOL, .out_bool = &build_dry},
        {.short_name    = 'j',
         .long_name     = "jobs",
         .kind          = SUMMA_CLI_INT64,
         .default_value = {.i64 = 2},
         .out_i64       = &build_jobs},
    };
    const SummaCliOptDef config_set_opts[] = {
        {.short_name    = 's',
         .long_name     = "scope",
         .kind          = SUMMA_CLI_STRING,
         .default_value = {.str = "local"},
         .out_str       = &set_scope},
    };
    const SummaCliSubcommand config_subs[] = {
        {
            .name             = "set",
            .summary          = "Set configuration key",
            .options          = config_set_opts,
            .option_count     = sizeof(config_set_opts) / sizeof(config_set_opts[0]),
            .min_positionals  = 2u,
            .max_positionals  = 2u,
            .positional_usage = "<KEY> <VALUE>",
        },
        {
            .name            = "get",
            .summary         = "Get configuration key",
            .min_positionals = 1u,
            .max_positionals = 1u,
        },
    };
    const SummaCliSubcommand top_subs[] = {
        {
            .name            = "build",
            .summary         = "Build project targets",
            .options         = build_opts,
            .option_count    = sizeof(build_opts) / sizeof(build_opts[0]),
            .min_positionals = 1u,
            .max_positionals = SUMMA_CLI_UNBOUNDED,
        },
        {
            .name             = "config",
            .summary          = "Manage configuration",
            .subcommands      = config_subs,
            .subcommand_count = sizeof(config_subs) / sizeof(config_subs[0]),
        },
    };

    const SummaCliApp app = {
        .name             = "pkg",
        .version          = "2.0.0",
        .summary          = "Package manager",
        .options          = root_opts,
        .option_count     = sizeof(root_opts) / sizeof(root_opts[0]),
        .subcommands      = top_subs,
        .subcommand_count = sizeof(top_subs) / sizeof(top_subs[0]),
    };

    /* Single-level subcommand with root option before & after, plus shadowed option */
    const char* argv1[] = {"pkg", "--verbose", "build", "-rd", "-j8", "target1", "target2"};
    SCOPED_CLI_RESULT(r1, summa_cli_parse_args(&app, (int)(sizeof(argv1) / sizeof(argv1[0])), argv1)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)r1.status);
        SUMMA_TEST_ASSERT_EQ_STR("build", r1.subcommand_name);
        SUMMA_TEST_ASSERT_EQ(1u, r1.subcommand_depth);
        SUMMA_TEST_ASSERT_EQ_STR("build", r1.subcommand_path[0]);
        SUMMA_TEST_ASSERT(global_verbose);
        SUMMA_TEST_ASSERT(build_release);
        SUMMA_TEST_ASSERT(build_dry);
        SUMMA_TEST_ASSERT(!root_dry);
        SUMMA_TEST_ASSERT_EQ((int64_t)8, build_jobs);
        SUMMA_TEST_ASSERT_EQ(2u, r1.positional_count);
        SUMMA_TEST_ASSERT_EQ_STR("target1", r1.positionals[0]);
        SUMMA_TEST_ASSERT_EQ_STR("target2", r1.positionals[1]);

        bool d_lookup = false;
        SUMMA_TEST_ASSERT(summa_cli_get_bool(&r1, "dry", &d_lookup));
        SUMMA_TEST_ASSERT(d_lookup);
        SUMMA_TEST_ASSERT(summa_cli_has(&r1, "dry"));
    }

    /* Two-level nested subcommand */
    global_verbose      = false;
    const char* argv2[] = {"pkg", "config", "set", "--scope", "global", "-v", "editor", "bred"};
    SCOPED_CLI_RESULT(r2, summa_cli_parse_args(&app, (int)(sizeof(argv2) / sizeof(argv2[0])), argv2)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)r2.status);
        SUMMA_TEST_ASSERT_EQ_STR("set", r2.subcommand_name);
        SUMMA_TEST_ASSERT_EQ(2u, r2.subcommand_depth);
        SUMMA_TEST_ASSERT_EQ_STR("config", r2.subcommand_path[0]);
        SUMMA_TEST_ASSERT_EQ_STR("set", r2.subcommand_path[1]);
        SUMMA_TEST_ASSERT(global_verbose);
        SUMMA_TEST_ASSERT_EQ_STR("global", set_scope);
        SUMMA_TEST_ASSERT_EQ(2u, r2.positional_count);
        SUMMA_TEST_ASSERT_EQ_STR("editor", r2.positionals[0]);
        SUMMA_TEST_ASSERT_EQ_STR("bred", r2.positionals[1]);
    }

    /* Root-only invocation (valid when min_positionals == 0) */
    global_verbose      = false;
    const char* argv3[] = {"pkg", "-v"};
    SCOPED_CLI_RESULT(r3, summa_cli_parse_args(&app, 2, argv3)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)r3.status);
        SUMMA_TEST_ASSERT_NULL(r3.subcommand_name);
        SUMMA_TEST_ASSERT_EQ(0u, r3.subcommand_depth);
        SUMMA_TEST_ASSERT(global_verbose);
    }
}

void test_cli_help_and_version(void) {
    const SummaCliOptDef root_opts[] = {
        {.short_name = 'v', .long_name = "verbose", .help = "Verbose logging", .kind = SUMMA_CLI_BOOL},
        {.long_name = "token", .help = "Auth token", .kind = SUMMA_CLI_STRING, .required = true},
    };
    const SummaCliOptDef deploy_opts[] = {
        {.short_name = 'e',
         .long_name  = "env",
         .value_name = "ENV",
         .help       = "Target environment",
         .kind       = SUMMA_CLI_STRING,
         .required   = true},
        {.short_name    = 'p',
         .long_name     = "port",
         .help          = "Service port",
         .kind          = SUMMA_CLI_INT64,
         .default_value = {.i64 = 8080}},
    };
    const SummaCliSubcommand subs[] = {
        {
            .name            = "deploy",
            .summary         = "Deploy service",
            .options         = deploy_opts,
            .option_count    = sizeof(deploy_opts) / sizeof(deploy_opts[0]),
            .min_positionals = 1u,
            .max_positionals = 1u,
        },
    };
    const SummaCliApp app = {
        .name             = "svc",
        .version          = "3.1.4",
        .summary          = "Service CLI",
        .options          = root_opts,
        .option_count     = sizeof(root_opts) / sizeof(root_opts[0]),
        .subcommands      = subs,
        .subcommand_count = 1u,
    };

    /* --help bypasses required options and positionals */
    const char* argv_root_help[] = {"svc", "--help"};
    SCOPED_CLI_RESULT(rh, summa_cli_parse_args(&app, 2, argv_root_help)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_HELP, (int)rh.status);
        SUMMA_TEST_ASSERT_NULL(rh.subcommand_name);
        SUMMA_TEST_ASSERT_NOT_NULL(rh.help_text);
        SUMMA_TEST_ASSERT(strstr(rh.help_text, "svc 3.1.4") != nullptr);
        SUMMA_TEST_ASSERT(strstr(rh.help_text, "Commands:") != nullptr);
        SUMMA_TEST_ASSERT(strstr(rh.help_text, "deploy") != nullptr);
        SUMMA_TEST_ASSERT(strstr(rh.help_text, "--token") != nullptr);
        SUMMA_TEST_ASSERT(strstr(rh.help_text, "(required)") != nullptr);
        SUMMA_TEST_ASSERT(strstr(rh.help_text, "--version") != nullptr);
    }

    /* Subcommand -h formats subcommand help + Global Options */
    const char* argv_sub_help[] = {"svc", "deploy", "-h"};
    SCOPED_CLI_RESULT(sh, summa_cli_parse_args(&app, 3, argv_sub_help)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_HELP, (int)sh.status);
        SUMMA_TEST_ASSERT_EQ_STR("deploy", sh.subcommand_name);
        SUMMA_TEST_ASSERT_EQ(1u, sh.subcommand_depth);
        SUMMA_TEST_ASSERT_NOT_NULL(sh.help_text);
        SUMMA_TEST_ASSERT(strstr(sh.help_text, "Usage: svc deploy [OPTIONS] <ARG>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(sh.help_text, "--env <ENV>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(sh.help_text, "[default: 8080]") != nullptr);
        SUMMA_TEST_ASSERT(strstr(sh.help_text, "Global Options:") != nullptr);
        SUMMA_TEST_ASSERT(strstr(sh.help_text, "--verbose") != nullptr);
    }

    /* --version works when app.version != nullptr */
    const char* argv_ver[] = {"svc", "--version"};
    SCOPED_CLI_RESULT(rv, summa_cli_parse_args(&app, 2, argv_ver)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_VERSION, (int)rv.status);
    }

    /* --version is unknown when app.version == nullptr */
    const SummaCliApp no_ver_app = {
        .name = "plain",
    };
    const char* argv_no_ver[] = {"plain", "--version"};
    SCOPED_CLI_RESULT(rnv, summa_cli_parse_args(&no_ver_app, 2, argv_no_ver)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)rnv.status);
        SUMMA_TEST_ASSERT(strstr(rnv.error_message, "--version") != nullptr);
    }

    /* Custom -h / --host overrides -h while --help still works */
    const char*          host    = nullptr;
    const SummaCliOptDef h_opt[] = {
        {.short_name = 'h', .long_name = "host", .value_name = "HOST", .kind = SUMMA_CLI_STRING, .out_str = &host},
    };
    const SummaCliApp host_app = {
        .name         = "net",
        .options      = h_opt,
        .option_count = 1u,
    };
    const char* argv_host[] = {"net", "-h", "localhost"};
    SCOPED_CLI_RESULT(rhost, summa_cli_parse_args(&host_app, 3, argv_host)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)rhost.status);
        SUMMA_TEST_ASSERT_EQ_STR("localhost", host);
    }
    const char* argv_host_help[] = {"net", "--help"};
    SCOPED_CLI_RESULT(rhh, summa_cli_parse_args(&host_app, 2, argv_host_help)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_HELP, (int)rhh.status);
        SUMMA_TEST_ASSERT(strstr(rhh.help_text, "--host <HOST>") != nullptr);
        SUMMA_TEST_ASSERT(strstr(rhh.help_text, "-h, --help") == nullptr);
        SUMMA_TEST_ASSERT(strstr(rhh.help_text, "--help") != nullptr);
    }

    /* Direct summa_cli_format_help and summa_cli_print_help */
    SCOPED_CLI_STR(fmt_root, summa_cli_format_help(&app, nullptr)) {
        SUMMA_TEST_ASSERT_NOT_NULL(fmt_root);
        SUMMA_TEST_ASSERT(strstr(fmt_root, "Service CLI") != nullptr);
    }
    SCOPED_CLI_STR(fmt_sub, summa_cli_format_help(&app, "deploy")) {
        SUMMA_TEST_ASSERT_NOT_NULL(fmt_sub);
        SUMMA_TEST_ASSERT(strstr(fmt_sub, "Deploy service") != nullptr);
    }
    SCOPED_CLI_STR(fmt_bad, summa_cli_format_help(&app, "missing")) {
        SUMMA_TEST_ASSERT_NULL(fmt_bad);
    }
    SCOPED_CLI_STR(fmt_null, summa_cli_format_help(nullptr, nullptr)) {
        SUMMA_TEST_ASSERT_NULL(fmt_null);
    }

    SUMMA_TEST_SCOPED_FILE(tf) {
        SUMMA_TEST_ASSERT(summa_cli_print_help(&app, "", tf.file));
        char buf[1024] = {};
        summa_test_file_read(&tf, buf, sizeof(buf));
        SUMMA_TEST_ASSERT(strstr(buf, "Usage: svc [OPTIONS]") != nullptr);
        SUMMA_TEST_ASSERT(!summa_cli_print_help(&app, "no-such-cmd", tf.file));
        SUMMA_TEST_ASSERT(!summa_cli_print_help(nullptr, nullptr, tf.file));
        SUMMA_TEST_ASSERT(!summa_cli_print_help(&app, nullptr, nullptr));
    }
}

void test_cli_error_cases(void) {
    bool                 flag   = false;
    int64_t              num    = 123;
    double               dbl    = 4.5;
    const char*          req    = "unchanged";
    const SummaCliOptDef opts[] = {
        {.short_name = 'b', .long_name = "bool", .kind = SUMMA_CLI_BOOL, .out_bool = &flag},
        {.short_name = 'n', .long_name = "num", .kind = SUMMA_CLI_INT64, .out_i64 = &num},
        {.short_name = 'd', .long_name = "dbl", .kind = SUMMA_CLI_DOUBLE, .out_f64 = &dbl},
        {.short_name = 'r', .long_name = "req", .kind = SUMMA_CLI_STRING, .required = true, .out_str = &req},
    };
    const SummaCliApp app = {
        .name            = "errapp",
        .version         = "1.0",
        .options         = opts,
        .option_count    = sizeof(opts) / sizeof(opts[0]),
        .min_positionals = 1u,
        .max_positionals = 2u,
    };

    /* Unknown flags */
    const char* bad_unknown_long[] = {"errapp", "--bogus", "-r", "ok", "p1"};
    SCOPED_CLI_RESULT(e1, summa_cli_parse_args(&app, 5, bad_unknown_long)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)e1.status);
        SUMMA_TEST_ASSERT(strstr(e1.error_message, "--bogus") != nullptr);
    }

    const char* bad_unknown_short[] = {"errapp", "-z", "-r", "ok", "p1"};
    SCOPED_CLI_RESULT(e2, summa_cli_parse_args(&app, 5, bad_unknown_short)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)e2.status);
        SUMMA_TEST_ASSERT(strstr(e2.error_message, "-z") != nullptr);
    }

    const char* bad_empty_long[] = {"errapp", "--=val"};
    SCOPED_CLI_RESULT(e3, summa_cli_parse_args(&app, 2, bad_empty_long)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)e3.status);
    }

    /* Missing option values */
    const char* bad_missing_long[] = {"errapp", "--num"};
    SCOPED_CLI_RESULT(e4, summa_cli_parse_args(&app, 2, bad_missing_long)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)e4.status);
        SUMMA_TEST_ASSERT(strstr(e4.error_message, "requires a value") != nullptr);
    }

    const char* bad_missing_short[] = {"errapp", "-n"};
    SCOPED_CLI_RESULT(e5, summa_cli_parse_args(&app, 2, bad_missing_short)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)e5.status);
        SUMMA_TEST_ASSERT(strstr(e5.error_message, "requires a value") != nullptr);
    }

    /* Invalid int64 values */
    static const char* const bad_ints[] = {
        "", "abc", "12x", " 5", "99999999999999999999999", "-99999999999999999999999"};
    for (size_t i = 0u; i < sizeof(bad_ints) / sizeof(bad_ints[0]); i++) {
        const char* argv_i[] = {"errapp", "--num", bad_ints[i], "-r", "ok", "p1"};
        SCOPED_CLI_RESULT(ei, summa_cli_parse_args(&app, 6, argv_i)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)ei.status);
            SUMMA_TEST_ASSERT_EQ((int64_t)123, num);
        }
    }

    /* Invalid double values */
    static const char* const bad_doubles[] = {"", "xyz", "1.5x", " 1.5", "nan", "inf", "-inf", "1e500"};
    for (size_t i = 0u; i < sizeof(bad_doubles) / sizeof(bad_doubles[0]); i++) {
        const char* argv_d[] = {"errapp", "-d", bad_doubles[i], "-r", "ok", "p1"};
        SCOPED_CLI_RESULT(ed, summa_cli_parse_args(&app, 6, argv_d)) {
            SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)ed.status);
            SUMMA_TEST_ASSERT(fabs(dbl - 4.5) < 1e-12);
        }
    }

    /* Invalid bool value */
    const char* bad_bool[] = {"errapp", "--bool=maybe", "-r", "ok", "p1"};
    SCOPED_CLI_RESULT(eb, summa_cli_parse_args(&app, 5, bad_bool)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)eb.status);
        SUMMA_TEST_ASSERT(!flag);
    }

    /* --help=1 and --version=1 rejected */
    const char* bad_help_eq[] = {"errapp", "--help=1"};
    SCOPED_CLI_RESULT(ehe, summa_cli_parse_args(&app, 2, bad_help_eq)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)ehe.status);
    }
    const char* bad_ver_eq[] = {"errapp", "--version=1"};
    SCOPED_CLI_RESULT(eve, summa_cli_parse_args(&app, 2, bad_ver_eq)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)eve.status);
    }

    /* Missing required option leaves out_* untouched */
    const char* missing_req[] = {"errapp", "-b", "--num=7", "p1"};
    SCOPED_CLI_RESULT(ereq, summa_cli_parse_args(&app, 4, missing_req)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)ereq.status);
        SUMMA_TEST_ASSERT(strstr(ereq.error_message, "--req") != nullptr);
        SUMMA_TEST_ASSERT(!flag);
        SUMMA_TEST_ASSERT_EQ((int64_t)123, num);
        SUMMA_TEST_ASSERT_EQ_STR("unchanged", req);
    }

    /* Positional count out of bounds */
    const char* too_few[] = {"errapp", "-r", "ok"};
    SCOPED_CLI_RESULT(efew, summa_cli_parse_args(&app, 3, too_few)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)efew.status);
        SUMMA_TEST_ASSERT(strstr(efew.error_message, "at least 1") != nullptr);
    }

    const char* too_many[] = {"errapp", "-r", "ok", "p1", "p2", "p3"};
    SCOPED_CLI_RESULT(emany, summa_cli_parse_args(&app, 6, too_many)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)emany.status);
        SUMMA_TEST_ASSERT(strstr(emany.error_message, "at most 2") != nullptr);
    }

    /* Unknown subcommand when max_positionals == 0 */
    const SummaCliSubcommand sub_only[] = {{.name = "run"}};
    const SummaCliApp        sub_app    = {
        .name             = "runner",
        .subcommands      = sub_only,
        .subcommand_count = 1u,
    };
    const char* bad_sub[] = {"runner", "bogus"};
    SCOPED_CLI_RESULT(esub, summa_cli_parse_args(&sub_app, 2, bad_sub)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)esub.status);
        SUMMA_TEST_ASSERT(strstr(esub.error_message, "bogus") != nullptr);
    }

    /* Null / invalid API inputs and duplicate schema rejection */
    SCOPED_CLI_RESULT(enull_app, summa_cli_parse_args(nullptr, 1, bad_sub)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)enull_app.status);
    }
    SCOPED_CLI_RESULT(eneg_argc, summa_cli_parse_args(&app, -1, bad_sub)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)eneg_argc.status);
    }
    SCOPED_CLI_RESULT(enull_argv, summa_cli_parse_args(&app, 2, nullptr)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)enull_argv.status);
    }
    const char* null_entry_argv[] = {"errapp", nullptr};
    SCOPED_CLI_RESULT(enull_ent, summa_cli_parse_args(&app, 2, null_entry_argv)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)enull_ent.status);
    }

    const SummaCliOptDef dup_opts[] = {
        {.short_name = 'x', .long_name = "dup", .kind = SUMMA_CLI_BOOL},
        {.short_name = 'y', .long_name = "dup", .kind = SUMMA_CLI_BOOL},
    };
    const SummaCliApp dup_app = {
        .name         = "dup",
        .options      = dup_opts,
        .option_count = 2u,
    };
    const char* dup_argv[] = {"dup"};
    SCOPED_CLI_RESULT(edup, summa_cli_parse_args(&dup_app, 1, dup_argv)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_ERROR, (int)edup.status);
        SUMMA_TEST_ASSERT(strstr(edup.error_message, "duplicate") != nullptr);
    }

    /* Double free and null free safety */
    const char* ok_argv[] = {"errapp", "-r", "val", "pos1"};
    SCOPED_CLI_RESULT(rfree, summa_cli_parse_args(&app, 4, ok_argv)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)rfree.status);
        summa_cli_result_free(&rfree);
        summa_cli_result_free(&rfree);
        SUMMA_TEST_ASSERT_NULL(rfree.positionals);
        SUMMA_TEST_ASSERT_NULL(rfree.help_text);
    }
    summa_cli_result_free(nullptr);
    summa_cli_free_string(nullptr);
}

void test_cli_parse_main_char_argv(void) {
    bool                 flag   = false;
    SummaCliStringList   tags   = {};
    const SummaCliOptDef opts[] = {
        {.short_name = 'f', .long_name = "flag", .kind = SUMMA_CLI_BOOL, .out_bool = &flag},
        {.short_name = 't', .long_name = "tag", .kind = SUMMA_CLI_STRING_LIST, .out_list = &tags},
    };
    const SummaCliApp app = {
        .name            = "main_style",
        .options         = opts,
        .option_count    = 2u,
        .min_positionals = 0u,
        .max_positionals = SUMMA_CLI_UNBOUNDED,
    };

    char  prog[]  = "main_style";
    char  arg1[]  = "-f";
    char  arg2[]  = "--tag=alpha";
    char  arg3[]  = "pos0";
    char* argv1[] = {prog, arg1, arg2, arg3};

    SCOPED_CLI_RESULT(r1, summa_cli_parse(&app, 4, argv1)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)r1.status);
        SUMMA_TEST_ASSERT(flag);
        SUMMA_TEST_ASSERT_EQ(1u, tags.count);
        SUMMA_TEST_ASSERT_EQ_STR("alpha", tags.items[0]);
        SUMMA_TEST_ASSERT_EQ(1u, r1.positional_count);
        SUMMA_TEST_ASSERT_EQ_STR("pos0", r1.positionals[0]);
    }

    /* Exercise >64 arguments to cover heap copy fallback in summa_cli_parse */
    char* many_argv[70] = {};
    char  item[]        = "item";
    many_argv[0]        = prog;
    for (int i = 1; i < 70; i++) {
        many_argv[i] = item;
    }
    SCOPED_CLI_RESULT(r2, summa_cli_parse(&app, 70, many_argv)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)r2.status);
        SUMMA_TEST_ASSERT_EQ(69u, r2.positional_count);
    }

    SCOPED_CLI_RESULT(r0, summa_cli_parse(&app, 0, nullptr)) {
        SUMMA_TEST_ASSERT_EQ_INT(SUMMA_CLI_OK, (int)r0.status);
        SUMMA_TEST_ASSERT_EQ(0u, r0.positional_count);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("cli", argc, argv);
    SUMMA_TEST_RUN(test_cli_defaults_and_direct_outputs);
    SUMMA_TEST_RUN(test_cli_all_value_kinds_long_and_short);
    SUMMA_TEST_RUN(test_cli_bundled_short_flags);
    SUMMA_TEST_RUN(test_cli_positionals_double_dash_and_lone_dash);
    SUMMA_TEST_RUN(test_cli_subcommands_and_hierarchy);
    SUMMA_TEST_RUN(test_cli_help_and_version);
    SUMMA_TEST_RUN(test_cli_error_cases);
    SUMMA_TEST_RUN(test_cli_parse_main_char_argv);
    return summa_test_end();
}
