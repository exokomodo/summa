#include <komodo/km_mcp.h>
#include <komodo/km_raster.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char* km_mcp_arg_str(const SummaJsonValue* args, const char* key) {
    if (!args || args->type != SUMMA_JSON_OBJECT || !key)
        return nullptr;
    const SummaJsonValue* v = summa_json_object_get(args, key);
    if (!v || v->type != SUMMA_JSON_STRING)
        return nullptr;
    return v->as.string.data;
}

bool km_mcp_arg_i64(const SummaJsonValue* args, const char* key, int64_t* out) {
    if (!args || args->type != SUMMA_JSON_OBJECT || !key || !out)
        return false;
    const SummaJsonValue* v = summa_json_object_get(args, key);
    if (!v || v->type != SUMMA_JSON_NUMBER)
        return false;
    *out = (int64_t)v->as.number;
    return true;
}

bool km_mcp_arg_f64(const SummaJsonValue* args, const char* key, double* out) {
    if (!args || args->type != SUMMA_JSON_OBJECT || !key || !out)
        return false;
    const SummaJsonValue* v = summa_json_object_get(args, key);
    if (!v || v->type != SUMMA_JSON_NUMBER)
        return false;
    *out = v->as.number;
    return true;
}

bool km_mcp_arg_bool(const SummaJsonValue* args, const char* key, bool* out) {
    if (!args || args->type != SUMMA_JSON_OBJECT || !key || !out)
        return false;
    const SummaJsonValue* v = summa_json_object_get(args, key);
    if (!v || v->type != SUMMA_JSON_BOOL)
        return false;
    *out = v->as.boolean;
    return true;
}

static bool km_mcp_tool_matches_filter(const KmMcpServer* srv, const char* tool_name) {
    if (!srv || !tool_name || !srv->namespace_filter[0])
        return true;
    const char* p = srv->namespace_filter;
    while (*p) {
        while (*p == ' ' || *p == ',')
            p++;
        if (!*p)
            break;
        const char* sep  = strchr(p, ',');
        size_t      flen = sep ? (size_t)(sep - p) : strlen(p);
        while (flen > 0 && p[flen - 1u] == ' ')
            flen--;
        if (flen > 0 && strncmp(tool_name, p, flen) == 0)
            return true;
        if (!sep)
            break;
        p = sep + 1;
    }
    return false;
}

static bool
km_mcp_tool_load_cartridge(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_err, void* ud) {
    KmMcpServer* srv = ud;
    if (!srv || !srv->engine || !srv->cartridge) {
        *out_err = true;
        snprintf(out_text, out_cap, "no cartridge runner attached");
        return true;
    }
    int64_t seed = 0;
    if (km_mcp_arg_i64(args, "seed", &seed))
        km_engine_reset_seed(srv->engine, (uint64_t)seed);
    int64_t w = 0, h = 0;
    if (km_mcp_arg_i64(args, "width", &w) && km_mcp_arg_i64(args, "height", &h) && w > 0 && h > 0) {
        km_engine_resize(srv->engine, (uint32_t)w, (uint32_t)h);
    }

    char        err[256] = {0};
    bool        loaded   = false;
    const char* src      = km_mcp_arg_str(args, "source");
    const char* path     = km_mcp_arg_str(args, "path");
    if (src) {
        loaded = km_cartridge_load_cstr(srv->cartridge, src, err, sizeof(err));
    } else if (path) {
        loaded = km_cartridge_load_file(srv->cartridge, path, err, sizeof(err));
    } else {
        snprintf(err, sizeof(err), "provide 'source' or 'path'");
    }
    *out_err = !loaded;
    snprintf(out_text, out_cap, "%s", loaded ? "cartridge loaded" : (err[0] ? err : "failed to load cartridge"));
    return true;
}

static bool km_mcp_tool_step(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_err, void* ud) {
    KmMcpServer* srv = ud;
    if (!srv || !srv->engine) {
        *out_err = true;
        snprintf(out_text, out_cap, "no engine attached");
        return true;
    }
    int64_t frames = 1;
    km_mcp_arg_i64(args, "frames", &frames);
    if (frames < 1)
        frames = 1;
    if (frames > 10000)
        frames = 10000;

    double  mx = 0, my = 0;
    bool    has_mx    = km_mcp_arg_f64(args, "mouse_x", &mx);
    bool    has_my    = km_mcp_arg_f64(args, "mouse_y", &my);
    bool    mdown     = false;
    bool    has_mdown = km_mcp_arg_bool(args, "mouse_down", &mdown);
    int64_t key       = -1;
    bool    has_key   = km_mcp_arg_i64(args, "key", &key);

    char err[256] = {0};
    bool ok       = true;
    for (int64_t i = 0; i < frames; ++i) {
        if (i == 0 && (has_mx || has_my || has_mdown)) {
            float px  = has_mx ? (float)mx : srv->engine->input.mouse_x;
            float py  = has_my ? (float)my : srv->engine->input.mouse_y;
            int   btn = has_mdown ? KM_MOUSE_LEFT : -1;
            km_engine_inject_mouse(srv->engine, px, py, btn, mdown);
        }
        if (i == 0 && has_key && key >= 0 && key < KM_KEY_COUNT) {
            km_engine_inject_key(srv->engine, (int)key, true);
        }
        bool do_raster = (i + 1 == frames);
        if (srv->cartridge) {
            ok = km_cartridge_step(srv->cartridge, srv->engine->dt, do_raster, err, sizeof(err));
        } else {
            ok = km_engine_step(srv->engine, srv->engine->dt, do_raster);
        }
        if (i == 0 && has_key && key >= 0 && key < KM_KEY_COUNT) {
            km_engine_inject_key(srv->engine, (int)key, false);
        }
        if (!ok)
            break;
    }
    if (!ok) {
        *out_err = true;
        snprintf(out_text, out_cap, "%s", err[0] ? err : "step failed");
        return true;
    }
    *out_err = false;
    snprintf(out_text,
             out_cap,
             "frame=%llu elapsed=%.4f draw_cmds=%zu checksum=%llu",
             (unsigned long long)srv->engine->frame,
             srv->engine->elapsed,
             srv->engine->draw.count,
             (unsigned long long)km_fb_checksum(&srv->engine->fb));
    return true;
}

static bool km_mcp_tool_eval(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_err, void* ud) {
    KmMcpServer* srv = ud;
    if (!srv || !srv->cartridge) {
        *out_err = true;
        snprintf(out_text, out_cap, "no cartridge attached");
        return true;
    }
    const char* expr = km_mcp_arg_str(args, "expr");
    if (!expr) {
        *out_err = true;
        snprintf(out_text, out_cap, "missing 'expr' string");
        return true;
    }
    char err[256] = {0};
    bool ok       = km_cartridge_eval(srv->cartridge, expr, out_text, out_cap, err, sizeof(err));
    if (!ok) {
        *out_err = true;
        snprintf(out_text, out_cap, "%s", err);
    } else {
        *out_err = false;
    }
    return true;
}

static bool km_mcp_tool_inspect(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_err, void* ud) {
    (void)args;
    KmMcpServer* srv = ud;
    if (!srv || !srv->engine) {
        *out_err = true;
        snprintf(out_text, out_cap, "no engine attached");
        return true;
    }
    size_t dlen = 0;
    char*  dron = km_engine_snapshot_dron(srv->engine, false, &dlen);
    *out_err    = false;
    snprintf(
        out_text, out_cap, "checksum=%llu %s", (unsigned long long)km_fb_checksum(&srv->engine->fb), dron ? dron : "");
    free(dron);
    return true;
}

static bool
km_mcp_tool_capture_png(const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_err, void* ud) {
    KmMcpServer* srv = ud;
    if (!srv || !srv->engine) {
        *out_err = true;
        snprintf(out_text, out_cap, "no engine attached");
        return true;
    }
    const char* path = km_mcp_arg_str(args, "path");
    if (!path || !*path) {
        *out_err = true;
        snprintf(out_text, out_cap, "missing 'path' string");
        return true;
    }
    if (!km_engine_snapshot_png(srv->engine, path)) {
        *out_err = true;
        snprintf(out_text, out_cap, "failed to write PNG");
        return true;
    }
    *out_err = false;
    snprintf(out_text,
             out_cap,
             "captured %ux%u PNG to %s (checksum=%llu)",
             srv->engine->fb.width,
             srv->engine->fb.height,
             path,
             (unsigned long long)km_fb_checksum(&srv->engine->fb));
    return true;
}

void km_mcp_register_komodo_tools(KmMcpServer* srv, KmEngine* engine, KmCartridge* cartridge) {
    if (!srv)
        return;
    srv->engine    = engine ? engine : srv->engine;
    srv->cartridge = cartridge ? cartridge : srv->cartridge;
    km_mcp_register_tool(
        srv,
        "komodo_load_cartridge",
        "Load a summa/scheme cartridge from source or file",
        "{\"type\":\"object\",\"properties\":{\"source\":{\"type\":\"string\"},\"path\":{\"type\":\"string\"},"
        "\"seed\":{\"type\":\"integer\"},\"width\":{\"type\":\"integer\"},\"height\":{\"type\":\"integer\"}}}",
        km_mcp_tool_load_cartridge,
        srv);
    km_mcp_register_tool(
        srv,
        "komodo_step",
        "Step engine deterministically with optional input",
        "{\"type\":\"object\",\"properties\":{\"frames\":{\"type\":\"integer\"},\"mouse_x\":{\"type\":\"number\"},"
        "\"mouse_y\":{\"type\":\"number\"},\"mouse_down\":{\"type\":\"boolean\"},\"key\":{\"type\":\"integer\"}}}",
        km_mcp_tool_step,
        srv);
    km_mcp_register_tool(
        srv,
        "komodo_eval",
        "Evaluate Scheme expression in active cartridge",
        "{\"type\":\"object\",\"properties\":{\"expr\":{\"type\":\"string\"}},\"required\":[\"expr\"]}",
        km_mcp_tool_eval,
        srv);
    km_mcp_register_tool(srv,
                         "komodo_inspect",
                         "Inspect frame, checksum, and DRON world state",
                         "{\"type\":\"object\",\"properties\":{}}",
                         km_mcp_tool_inspect,
                         srv);
    km_mcp_register_tool(
        srv,
        "komodo_capture_png",
        "Rasterize and save current frame as PNG",
        "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},\"required\":[\"path\"]}",
        km_mcp_tool_capture_png,
        srv);
}

void km_mcp_init(KmMcpServer* srv, KmEngine* engine, KmCartridge* cartridge) {
    if (!srv)
        return;
    memset(srv, 0, sizeof(*srv));
    srv->engine    = engine;
    srv->cartridge = cartridge;
    srv->running   = true;
    snprintf(srv->server_name, sizeof(srv->server_name), "komodo");
    if (engine || cartridge) {
        km_mcp_register_komodo_tools(srv, engine, cartridge);
    }
}

void km_mcp_set_server_name(KmMcpServer* srv, const char* name) {
    if (srv && name && *name)
        snprintf(srv->server_name, sizeof(srv->server_name), "%.63s", name);
}

void km_mcp_set_instructions(KmMcpServer* srv, const char* text) {
    if (srv)
        snprintf(srv->instructions, sizeof(srv->instructions), "%s", text ? text : "");
}

void km_mcp_set_namespace_filter(KmMcpServer* srv, const char* prefixes_csv_or_null) {
    if (!srv)
        return;
    if (!prefixes_csv_or_null || !*prefixes_csv_or_null) {
        srv->namespace_filter[0] = '\0';
        return;
    }
    snprintf(srv->namespace_filter, sizeof(srv->namespace_filter), "%.255s", prefixes_csv_or_null);
}

bool km_mcp_register_tool(KmMcpServer* srv,
                          const char*  name,
                          const char*  description,
                          const char*  schema_json,
                          KmMcpToolFn  fn,
                          void*        userdata) {
    if (!srv || !name || !*name || !fn)
        return false;
    for (size_t i = 0; i < srv->tool_count; ++i) {
        if (strcmp(srv->tools[i].name, name) == 0) {
            snprintf(srv->tools[i].description,
                     sizeof(srv->tools[i].description),
                     "%.127s",
                     description ? description : "");
            snprintf(srv->tools[i].schema_json,
                     sizeof(srv->tools[i].schema_json),
                     "%.255s",
                     (schema_json && *schema_json) ? schema_json : "{\"type\":\"object\",\"properties\":{}}");
            srv->tools[i].fn       = fn;
            srv->tools[i].userdata = userdata;
            return true;
        }
    }
    if (srv->tool_count >= KM_MCP_MAX_TOOLS)
        return false;
    KmMcpToolDef* slot = &srv->tools[srv->tool_count++];
    snprintf(slot->name, sizeof(slot->name), "%.63s", name);
    snprintf(slot->description, sizeof(slot->description), "%.127s", description ? description : "");
    snprintf(slot->schema_json,
             sizeof(slot->schema_json),
             "%.255s",
             (schema_json && *schema_json) ? schema_json : "{\"type\":\"object\",\"properties\":{}}");
    slot->fn       = fn;
    slot->userdata = userdata;
    return true;
}

static bool km_mcp_serialize_into(const SummaJsonValue* obj, char* out_buf, size_t out_cap) {
    SummaJsonStringResult sr = summa_json_stringify(obj, false);
    if (!sr.ok || !sr.data) {
        summa_json_free_string(&sr);
        return false;
    }
    size_t copy = sr.len < out_cap ? sr.len : (out_cap - 1u);
    memcpy(out_buf, sr.data, copy);
    out_buf[copy] = '\0';
    summa_json_free_string(&sr);
    return true;
}

static SummaJsonValue km_mcp_make_base(const SummaJsonValue* id_val) {
    SummaJsonValue root = summa_json_object();
    summa_json_object_set(&root, "jsonrpc", summa_json_string("2.0"));
    if (id_val) {
        bool           ok = false;
        SummaJsonValue c  = summa_json_clone(id_val, &ok);
        summa_json_object_set(&root, "id", ok ? c : summa_json_null());
    }
    return root;
}

static bool km_mcp_emit_error(const SummaJsonValue* id_val, int code, const char* msg, char* out_buf, size_t out_cap) {
    SummaJsonValue root = km_mcp_make_base(id_val);
    SummaJsonValue err  = summa_json_object();
    summa_json_object_set(&err, "code", summa_json_number((double)code));
    summa_json_object_set(&err, "message", summa_json_string(msg ? msg : "error"));
    summa_json_object_set(&root, "error", err);
    bool ok = km_mcp_serialize_into(&root, out_buf, out_cap);
    summa_json_free(&root);
    return ok;
}

static bool
km_mcp_emit_tool_result(const SummaJsonValue* id_val, bool is_error, const char* text, char* out_buf, size_t out_cap) {
    SummaJsonValue root    = km_mcp_make_base(id_val);
    SummaJsonValue res     = summa_json_object();
    SummaJsonValue content = summa_json_array();
    SummaJsonValue item    = summa_json_object();
    summa_json_object_set(&item, "type", summa_json_string("text"));
    summa_json_object_set(&item, "text", summa_json_string(text ? text : ""));
    summa_json_array_push(&content, item);
    summa_json_object_set(&res, "content", content);
    summa_json_object_set(&res, "isError", summa_json_bool(is_error));
    summa_json_object_set(&root, "result", res);
    bool ok = km_mcp_serialize_into(&root, out_buf, out_cap);
    summa_json_free(&root);
    return ok;
}

bool km_mcp_handle_line(KmMcpServer* srv, const char* line, char* out_buf, size_t out_cap) {
    if (!srv || !line || !out_buf || out_cap == 0)
        return false;
    SummaJsonResult jr = summa_json_parse_cstr(line);
    if (!jr.ok || jr.value.type != SUMMA_JSON_OBJECT) {
        summa_json_free(&jr.value);
        return false;
    }

    const SummaJsonValue* method_v = summa_json_object_get(&jr.value, "method");
    if (!method_v || method_v->type != SUMMA_JSON_STRING) {
        summa_json_free(&jr.value);
        return false;
    }
    const char*           method = method_v->as.string.data;
    const SummaJsonValue* id_v   = summa_json_object_get(&jr.value, "id");

    if (!id_v || strncmp(method, "notifications/", 12u) == 0) {
        if (strcmp(method, "notifications/initialized") == 0)
            srv->initialized = true;
        summa_json_free(&jr.value);
        return false;
    }

    if (strcmp(method, "initialize") == 0) {
        SummaJsonValue root  = km_mcp_make_base(id_v);
        SummaJsonValue res   = summa_json_object();
        SummaJsonValue caps  = summa_json_object();
        SummaJsonValue sinfo = summa_json_object();
        summa_json_object_set(&caps, "tools", summa_json_object());
        summa_json_object_set(&sinfo, "name", summa_json_string(srv->server_name[0] ? srv->server_name : "komodo"));
        summa_json_object_set(&sinfo, "version", summa_json_string("0.2.0"));
        summa_json_object_set(&res, "protocolVersion", summa_json_string("2024-11-05"));
        summa_json_object_set(&res, "capabilities", caps);
        summa_json_object_set(&res, "serverInfo", sinfo);
        if (srv->instructions[0])
            summa_json_object_set(&res, "instructions", summa_json_string(srv->instructions));
        summa_json_object_set(&root, "result", res);
        bool ok = km_mcp_serialize_into(&root, out_buf, out_cap);
        summa_json_free(&root);
        summa_json_free(&jr.value);
        return ok;
    }

    if (strcmp(method, "tools/list") == 0) {
        SummaJsonValue root  = km_mcp_make_base(id_v);
        SummaJsonValue res   = summa_json_object();
        SummaJsonValue tools = summa_json_array();
        for (size_t i = 0; i < srv->tool_count; ++i) {
            const KmMcpToolDef* td = &srv->tools[i];
            if (!km_mcp_tool_matches_filter(srv, td->name))
                continue;
            SummaJsonValue tobj = summa_json_object();
            summa_json_object_set(&tobj, "name", summa_json_string(td->name));
            summa_json_object_set(&tobj, "description", summa_json_string(td->description));
            SummaJsonResult sr = summa_json_parse_cstr(td->schema_json);
            if (sr.ok && sr.value.type == SUMMA_JSON_OBJECT) {
                summa_json_object_set(&tobj, "inputSchema", sr.value);
            } else {
                summa_json_free(&sr.value);
                summa_json_object_set(&tobj, "inputSchema", summa_json_object());
            }
            summa_json_array_push(&tools, tobj);
        }
        summa_json_object_set(&res, "tools", tools);
        summa_json_object_set(&root, "result", res);
        bool ok = km_mcp_serialize_into(&root, out_buf, out_cap);
        summa_json_free(&root);
        summa_json_free(&jr.value);
        return ok;
    }

    if (strcmp(method, "tools/call") == 0) {
        const SummaJsonValue* params = summa_json_object_get(&jr.value, "params");
        if (!params || params->type != SUMMA_JSON_OBJECT) {
            bool ok = km_mcp_emit_error(id_v, -32602, "missing params", out_buf, out_cap);
            summa_json_free(&jr.value);
            return ok;
        }
        const SummaJsonValue* name_v = summa_json_object_get(params, "name");
        if (!name_v || name_v->type != SUMMA_JSON_STRING) {
            bool ok = km_mcp_emit_error(id_v, -32602, "missing tool name", out_buf, out_cap);
            summa_json_free(&jr.value);
            return ok;
        }
        const char*           tname      = name_v->as.string.data;
        const SummaJsonValue* args       = summa_json_object_get(params, "arguments");
        SummaJsonValue        empty_args = {0};
        if (!args || args->type != SUMMA_JSON_OBJECT) {
            empty_args = summa_json_object();
            args       = &empty_args;
        }

        const KmMcpToolDef* match = nullptr;
        for (size_t i = 0; i < srv->tool_count; ++i) {
            if (strcmp(srv->tools[i].name, tname) == 0 && km_mcp_tool_matches_filter(srv, tname)) {
                match = &srv->tools[i];
                break;
            }
        }
        if (!match) {
            summa_json_free(&empty_args);
            bool ok = km_mcp_emit_error(id_v, -32601, "unknown tool", out_buf, out_cap);
            summa_json_free(&jr.value);
            return ok;
        }

        size_t res_cap  = out_cap > 4096u ? (out_cap / 2u) : 16384u;
        char*  res_text = calloc(1u, res_cap);
        bool   is_err   = false;
        bool   handled  = res_text && match->fn(args, res_text, res_cap, &is_err, match->userdata);
        summa_json_free(&empty_args);
        bool ok = false;
        if (!handled) {
            ok = km_mcp_emit_error(id_v, -32603, "internal tool failure", out_buf, out_cap);
        } else {
            ok = km_mcp_emit_tool_result(id_v, is_err, res_text, out_buf, out_cap);
        }
        free(res_text);
        summa_json_free(&jr.value);
        return ok;
    }

    if (strcmp(method, "ping") == 0) {
        SummaJsonValue root = km_mcp_make_base(id_v);
        summa_json_object_set(&root, "result", summa_json_object());
        bool ok = km_mcp_serialize_into(&root, out_buf, out_cap);
        summa_json_free(&root);
        summa_json_free(&jr.value);
        return ok;
    }

    bool ok = km_mcp_emit_error(id_v, -32601, "method not found", out_buf, out_cap);
    summa_json_free(&jr.value);
    return ok;
}

int km_mcp_run_stdio(KmMcpServer* srv) {
    if (!srv)
        return 1;
    size_t line_cap = 131072u;
    size_t out_cap  = 262144u;
    char*  line     = malloc(line_cap);
    char*  out      = malloc(out_cap);
    if (!line || !out) {
        free(line);
        free(out);
        return 1;
    }
    while (srv->running && fgets(line, (int)line_cap, stdin)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1u] == '\n' || line[len - 1u] == '\r')) {
            line[--len] = '\0';
        }
        if (len > 0 && km_mcp_handle_line(srv, line, out, out_cap)) {
            fputs(out, stdout);
            fputc('\n', stdout);
            fflush(stdout);
        }
    }
    free(line);
    free(out);
    return 0;
}
