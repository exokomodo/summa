#include <komodo/km_mcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* km_skip_ws(const char* p) {
    while (p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
        p++;
    return p;
}

static const char* km_skip_json_string(const char* p) {
    if (!p || *p != '"')
        return nullptr;
    p++;
    while (*p) {
        if (*p == '\\' && p[1]) {
            p += 2;
        } else if (*p == '"') {
            return p + 1;
        } else {
            p++;
        }
    }
    return nullptr;
}

static const char* km_skip_json_value(const char* p) {
    p = km_skip_ws(p);
    if (!p || !*p)
        return nullptr;
    if (*p == '"')
        return km_skip_json_string(p);
    if (*p == '{' || *p == '[') {
        char open  = *p;
        char close = (open == '{') ? '}' : ']';
        int  depth = 0;
        while (*p) {
            if (*p == '"') {
                p = km_skip_json_string(p);
                if (!p)
                    return nullptr;
                continue;
            }
            if (*p == open)
                depth++;
            if (*p == close) {
                depth--;
                p++;
                if (depth == 0)
                    return p;
                continue;
            }
            p++;
        }
        return nullptr;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
        p++;
    return p;
}

static const char* km_json_find_field(const char* obj, const char* key) {
    if (!obj)
        return nullptr;
    const char* p = km_skip_ws(obj);
    if (*p != '{')
        return nullptr;
    p++;
    size_t klen = strlen(key);
    while (*p) {
        p = km_skip_ws(p);
        if (*p == '}')
            return nullptr;
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p != '"')
            return nullptr;
        const char* kstart = p + 1;
        const char* kend   = km_skip_json_string(p);
        if (!kend)
            return nullptr;
        size_t found_len = (size_t)((kend - 1) - kstart);
        p                = km_skip_ws(kend);
        if (*p != ':')
            return nullptr;
        p = km_skip_ws(p + 1);
        if (found_len == klen && memcmp(kstart, key, klen) == 0) {
            return p;
        }
        p = km_skip_json_value(p);
        if (!p)
            return nullptr;
    }
    return nullptr;
}

static bool km_json_parse_string(const char* val, char* out, size_t cap) {
    if (!val || *val != '"' || !out || cap == 0)
        return false;
    val++;
    size_t len = 0;
    while (*val && *val != '"') {
        char ch = *val++;
        if (ch == '\\' && *val) {
            char esc = *val++;
            switch (esc) {
            case 'n':
                ch = '\n';
                break;
            case 'r':
                ch = '\r';
                break;
            case 't':
                ch = '\t';
                break;
            case '\\':
                ch = '\\';
                break;
            case '"':
                ch = '"';
                break;
            case '/':
                ch = '/';
                break;
            default:
                ch = esc;
                break;
            }
        }
        if (len + 1u < cap)
            out[len++] = ch;
    }
    out[len] = '\0';
    return *val == '"';
}

static bool km_json_read_id_raw(const char* obj, char* out, size_t cap) {
    const char* v = km_json_find_field(obj, "id");
    if (!v)
        return false;
    const char* end = km_skip_json_value(v);
    if (!end || end <= v)
        return false;
    size_t n = (size_t)(end - v);
    if (n >= cap)
        n = cap - 1u;
    memcpy(out, v, n);
    out[n] = '\0';
    return true;
}

static bool km_json_read_int(const char* obj, const char* key, int64_t* out) {
    const char* v = km_json_find_field(obj, key);
    if (!v || (*v != '-' && (*v < '0' || *v > '9')))
        return false;
    char*     end    = nullptr;
    long long parsed = strtoll(v, &end, 10);
    if (end == v)
        return false;
    *out = (int64_t)parsed;
    return true;
}

static bool km_json_read_double(const char* obj, const char* key, double* out) {
    const char* v = km_json_find_field(obj, key);
    if (!v || (*v != '-' && (*v < '0' || *v > '9')))
        return false;
    char*  end    = nullptr;
    double parsed = strtod(v, &end);
    if (end == v)
        return false;
    *out = parsed;
    return true;
}

static bool km_json_read_bool(const char* obj, const char* key, bool* out) {
    const char* v = km_json_find_field(obj, key);
    if (!v)
        return false;
    if (strncmp(v, "true", 4) == 0) {
        *out = true;
        return true;
    }
    if (strncmp(v, "false", 5) == 0) {
        *out = false;
        return true;
    }
    return false;
}

typedef struct {
    char*  buf;
    size_t len;
    size_t cap;
} KmJsonAcc;

static void km_j_append_n(KmJsonAcc* acc, const char* s, size_t n) {
    if (!acc || !acc->buf || acc->cap == 0 || !s)
        return;
    size_t avail = (acc->cap - 1u > acc->len) ? (acc->cap - 1u - acc->len) : 0;
    size_t c     = n < avail ? n : avail;
    if (c > 0) {
        memcpy(acc->buf + acc->len, s, c);
        acc->len += c;
    }
    acc->buf[acc->len] = '\0';
}

static void km_j_append(KmJsonAcc* acc, const char* s) {
    if (s)
        km_j_append_n(acc, s, strlen(s));
}

static void km_j_append_escaped_str(KmJsonAcc* acc, const char* s) {
    km_j_append(acc, "\"");
    if (s) {
        for (const unsigned char* p = (const unsigned char*)s; *p; ++p) {
            switch (*p) {
            case '"':
                km_j_append(acc, "\\\"");
                break;
            case '\\':
                km_j_append(acc, "\\\\");
                break;
            case '\n':
                km_j_append(acc, "\\n");
                break;
            case '\r':
                km_j_append(acc, "\\r");
                break;
            case '\t':
                km_j_append(acc, "\\t");
                break;
            default:
                if (*p < 0x20u) {
                    char esc[8];
                    snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)*p);
                    km_j_append(acc, esc);
                } else {
                    char ch = (char)*p;
                    km_j_append_n(acc, &ch, 1);
                }
                break;
            }
        }
    }
    km_j_append(acc, "\"");
}

static void km_mcp_reply_tool(const char* id_raw, bool is_error, const char* text, char* out, size_t cap) {
    KmJsonAcc acc = {.buf = out, .len = 0, .cap = cap};
    if (cap > 0)
        out[0] = '\0';
    km_j_append(&acc, "{\"jsonrpc\":\"2.0\",\"id\":");
    km_j_append(&acc, id_raw);
    km_j_append(&acc, ",\"result\":{\"content\":[{\"type\":\"text\",\"text\":");
    km_j_append_escaped_str(&acc, text ? text : "");
    km_j_append(&acc, "}]");
    if (is_error)
        km_j_append(&acc, ",\"isError\":true");
    km_j_append(&acc, "}}");
}

static void km_mcp_reply_error(const char* id_raw, int code, const char* msg, char* out, size_t cap) {
    char code_buf[32];
    snprintf(code_buf, sizeof(code_buf), "%d", code);
    KmJsonAcc acc = {.buf = out, .len = 0, .cap = cap};
    if (cap > 0)
        out[0] = '\0';
    km_j_append(&acc, "{\"jsonrpc\":\"2.0\",\"id\":");
    km_j_append(&acc, id_raw);
    km_j_append(&acc, ",\"error\":{\"code\":");
    km_j_append(&acc, code_buf);
    km_j_append(&acc, ",\"message\":");
    km_j_append_escaped_str(&acc, msg);
    km_j_append(&acc, "}}");
}

static bool km_mcp_handle_tool_call(KmMcpServer* srv, const char* id_raw, const char* params, char* out, size_t cap) {
    char        tool_name[128] = {0};
    const char* name_v         = km_json_find_field(params, "name");
    if (!km_json_parse_string(name_v, tool_name, sizeof(tool_name))) {
        km_mcp_reply_error(id_raw, -32602, "missing tool name", out, cap);
        return true;
    }
    const char* args = km_json_find_field(params, "arguments");
    if (!args || *args != '{')
        args = "{}";

    if (strcmp(tool_name, "komodo_load_cartridge") == 0) {
        if (!srv->cartridge) {
            km_mcp_reply_tool(id_raw, true, "no cartridge runner attached", out, cap);
            return true;
        }
        int64_t seed = 0, w = 0, h = 0;
        if (km_json_read_int(args, "seed", &seed))
            km_engine_reset_seed(srv->engine, (uint64_t)seed);
        if (km_json_read_int(args, "width", &w) && km_json_read_int(args, "height", &h) && w > 0 && h > 0) {
            km_engine_resize(srv->engine, (uint32_t)w, (uint32_t)h);
        }
        char* src       = malloc(65536u);
        char  path[512] = {0};
        char  err[256]  = {0};
        bool  ok        = false;
        if (src && km_json_parse_string(km_json_find_field(args, "source"), src, 65536u)) {
            ok = km_cartridge_load_cstr(srv->cartridge, src, err, sizeof(err));
        } else if (km_json_parse_string(km_json_find_field(args, "path"), path, sizeof(path))) {
            ok = km_cartridge_load_file(srv->cartridge, path, err, sizeof(err));
        } else {
            snprintf(err, sizeof(err), "provide 'source' or 'path'");
        }
        free(src);
        if (!ok) {
            km_mcp_reply_tool(id_raw, true, err[0] ? err : "failed to load cartridge", out, cap);
        } else {
            km_mcp_reply_tool(id_raw, false, "cartridge loaded", out, cap);
        }
        return true;
    }

    if (strcmp(tool_name, "komodo_step") == 0) {
        int64_t frames = 1;
        km_json_read_int(args, "frames", &frames);
        if (frames < 1)
            frames = 1;
        if (frames > 10000)
            frames = 10000;

        double  mx = 0, my = 0;
        bool    has_mx    = km_json_read_double(args, "mouse_x", &mx);
        bool    has_my    = km_json_read_double(args, "mouse_y", &my);
        bool    mdown     = false;
        bool    has_mdown = km_json_read_bool(args, "mouse_down", &mdown);
        int64_t key       = -1;
        bool    has_key   = km_json_read_int(args, "key", &key);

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
            km_mcp_reply_tool(id_raw, true, err[0] ? err : "step failed", out, cap);
            return true;
        }
        char msg[256];
        snprintf(msg,
                 sizeof(msg),
                 "frame=%llu elapsed=%.4f draw_cmds=%zu checksum=%llu",
                 (unsigned long long)srv->engine->frame,
                 srv->engine->elapsed,
                 srv->engine->draw.count,
                 (unsigned long long)km_fb_checksum(&srv->engine->fb));
        km_mcp_reply_tool(id_raw, false, msg, out, cap);
        return true;
    }

    if (strcmp(tool_name, "komodo_eval") == 0) {
        if (!srv->cartridge) {
            km_mcp_reply_tool(id_raw, true, "no cartridge attached", out, cap);
            return true;
        }
        char expr[4096] = {0};
        if (!km_json_parse_string(km_json_find_field(args, "expr"), expr, sizeof(expr))) {
            km_mcp_reply_tool(id_raw, true, "missing 'expr' string", out, cap);
            return true;
        }
        char val[4096] = {0};
        char err[256]  = {0};
        if (!km_cartridge_eval(srv->cartridge, expr, val, sizeof(val), err, sizeof(err))) {
            km_mcp_reply_tool(id_raw, true, err, out, cap);
        } else {
            km_mcp_reply_tool(id_raw, false, val, out, cap);
        }
        return true;
    }

    if (strcmp(tool_name, "komodo_inspect") == 0) {
        size_t dlen = 0;
        char*  dron = km_engine_snapshot_dron(srv->engine, false, &dlen);
        char*  msg  = malloc((dron ? dlen : 0) + 128u);
        if (!msg) {
            free(dron);
            km_mcp_reply_error(id_raw, -32603, "out of memory", out, cap);
            return true;
        }
        snprintf(msg,
                 (dron ? dlen : 0) + 128u,
                 "checksum=%llu %s",
                 (unsigned long long)km_fb_checksum(&srv->engine->fb),
                 dron ? dron : "");
        km_mcp_reply_tool(id_raw, false, msg, out, cap);
        free(msg);
        free(dron);
        return true;
    }

    if (strcmp(tool_name, "komodo_capture_png") == 0) {
        char path[512] = {0};
        if (!km_json_parse_string(km_json_find_field(args, "path"), path, sizeof(path))) {
            km_mcp_reply_tool(id_raw, true, "missing 'path' string", out, cap);
            return true;
        }
        if (!km_engine_snapshot_png(srv->engine, path)) {
            km_mcp_reply_tool(id_raw, true, "failed to write PNG", out, cap);
            return true;
        }
        char msg[600];
        snprintf(msg,
                 sizeof(msg),
                 "captured %ux%u PNG to %s (checksum=%llu)",
                 srv->engine->fb.width,
                 srv->engine->fb.height,
                 path,
                 (unsigned long long)km_fb_checksum(&srv->engine->fb));
        km_mcp_reply_tool(id_raw, false, msg, out, cap);
        return true;
    }

    km_mcp_reply_error(id_raw, -32601, "unknown tool", out, cap);
    return true;
}

void km_mcp_init(KmMcpServer* srv, KmEngine* engine, KmCartridge* cartridge) {
    if (!srv)
        return;
    srv->engine      = engine;
    srv->cartridge   = cartridge;
    srv->initialized = false;
    srv->running     = true;
}

bool km_mcp_handle_line(KmMcpServer* srv, const char* line, char* out_buf, size_t out_cap) {
    if (!srv || !line || !out_buf || out_cap == 0)
        return false;
    const char* p = km_skip_ws(line);
    if (!*p || *p != '{')
        return false;

    char method[128] = {0};
    if (!km_json_parse_string(km_json_find_field(p, "method"), method, sizeof(method)))
        return false;

    char id_raw[128] = {0};
    bool has_id      = km_json_read_id_raw(p, id_raw, sizeof(id_raw));

    if (!has_id || strncmp(method, "notifications/", 12) == 0) {
        if (strcmp(method, "notifications/initialized") == 0)
            srv->initialized = true;
        return false;
    }

    if (strcmp(method, "initialize") == 0) {
        snprintf(out_buf,
                 out_cap,
                 "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{\"protocolVersion\":\"2024-11-05\","
                 "\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"komodo\",\"version\":\"0.1.0\"}}}",
                 id_raw);
        return true;
    }

    if (strcmp(method, "tools/list") == 0) {
        snprintf(out_buf,
                 out_cap,
                 "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{\"tools\":["
                 "{\"name\":\"komodo_load_cartridge\",\"description\":\"Load a summa/scheme cartridge from source or "
                 "file\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"source\":{\"type\":\"string\"},"
                 "\"path\":{\"type\":\"string\"},\"seed\":{\"type\":\"integer\"},\"width\":{\"type\":\"integer\"},"
                 "\"height\":{\"type\":\"integer\"}}}},"
                 "{\"name\":\"komodo_step\",\"description\":\"Step engine deterministically with optional input\","
                 "\"inputSchema\":{\"type\":\"object\",\"properties\":{\"frames\":{\"type\":\"integer\"},"
                 "\"mouse_x\":{\"type\":\"number\"},\"mouse_y\":{\"type\":\"number\"},"
                 "\"mouse_down\":{\"type\":\"boolean\"},\"key\":{\"type\":\"integer\"}}}},"
                 "{\"name\":\"komodo_eval\",\"description\":\"Evaluate Scheme expression in active cartridge\","
                 "\"inputSchema\":{\"type\":\"object\",\"properties\":{\"expr\":{\"type\":\"string\"}},"
                 "\"required\":[\"expr\"]}},"
                 "{\"name\":\"komodo_inspect\",\"description\":\"Inspect frame, checksum, and DRON world state\","
                 "\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
                 "{\"name\":\"komodo_capture_png\",\"description\":\"Rasterize and save current frame as PNG\","
                 "\"inputSchema\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},"
                 "\"required\":[\"path\"]}}"
                 "]}}",
                 id_raw);
        return true;
    }

    if (strcmp(method, "tools/call") == 0) {
        const char* params = km_json_find_field(p, "params");
        if (!params || *params != '{') {
            km_mcp_reply_error(id_raw, -32602, "missing params", out_buf, out_cap);
            return true;
        }
        return km_mcp_handle_tool_call(srv, id_raw, params, out_buf, out_cap);
    }

    if (strcmp(method, "ping") == 0) {
        snprintf(out_buf, out_cap, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{}}", id_raw);
        return true;
    }

    km_mcp_reply_error(id_raw, -32601, "method not found", out_buf, out_cap);
    return true;
}

int km_mcp_run_stdio(KmMcpServer* srv) {
    if (!srv || !srv->engine)
        return 1;
    size_t line_cap = 8192u;
    char*  line     = malloc(line_cap);
    size_t out_cap  = 65536u;
    char*  out      = malloc(out_cap);
    if (!line || !out) {
        free(line);
        free(out);
        return 1;
    }
    while (srv->running) {
        size_t len = 0;
        int    ch  = 0;
        while ((ch = fgetc(stdin)) != EOF && ch != '\n') {
            if (len + 2u >= line_cap) {
                size_t next  = line_cap * 2u;
                char*  grown = realloc(line, next);
                if (!grown)
                    break;
                line     = grown;
                line_cap = next;
            }
            line[len++] = (char)ch;
        }
        if (ch == EOF && len == 0)
            break;
        line[len] = '\0';
        if (len > 0 && km_mcp_handle_line(srv, line, out, out_cap)) {
            fprintf(stdout, "%s\n", out);
            fflush(stdout);
        }
    }
    free(line);
    free(out);
    return 0;
}
