#ifndef KOMODO_KM_MCP_H
#define KOMODO_KM_MCP_H

/*
 * komodo/km_mcp.h — composable multi-namespace JSON-RPC 2.0 MCP router/server.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <stdbool.h>
#include <stddef.h>
#include <summa/json/json.h>

enum {
    KM_MCP_MAX_TOOLS = 256,
};

typedef bool (*KmMcpToolFn)(
    const SummaJsonValue* args, char* out_text, size_t out_cap, bool* out_is_error, void* userdata);

typedef struct {
    char        name[64];
    char        description[128];
    char        schema_json[256];
    KmMcpToolFn fn;
    void*       userdata;
} KmMcpToolDef;

typedef struct KmMcpServer {
    KmEngine*    engine;
    KmCartridge* cartridge;
    bool         initialized;
    bool         running;
    char         server_name[64];
    char         namespace_filter[256];
    char         instructions[1024];
    size_t       tool_count;
    KmMcpToolDef tools[KM_MCP_MAX_TOOLS];
} KmMcpServer;

void km_mcp_init(KmMcpServer* srv, KmEngine* engine, KmCartridge* cartridge);
void km_mcp_set_server_name(KmMcpServer* srv, const char* name);
/* Guidance the client gets from `initialize`; none by default. */
void km_mcp_set_instructions(KmMcpServer* srv, const char* text);
void km_mcp_set_namespace_filter(KmMcpServer* srv, const char* prefixes_csv_or_null);
bool km_mcp_register_tool(KmMcpServer* srv,
                          const char*  name,
                          const char*  description,
                          const char*  schema_json,
                          KmMcpToolFn  fn,
                          void*        userdata);
void km_mcp_register_komodo_tools(KmMcpServer* srv, KmEngine* engine, KmCartridge* cartridge);

bool km_mcp_handle_line(KmMcpServer* srv, const char* line, char* out_buf, size_t out_cap);
int  km_mcp_run_stdio(KmMcpServer* srv);

/* JSON helpers for tool handlers */
const char* km_mcp_arg_str(const SummaJsonValue* args, const char* key);
bool        km_mcp_arg_i64(const SummaJsonValue* args, const char* key, int64_t* out);
bool        km_mcp_arg_f64(const SummaJsonValue* args, const char* key, double* out);
bool        km_mcp_arg_bool(const SummaJsonValue* args, const char* key, bool* out);

#endif /* KOMODO_KM_MCP_H */
