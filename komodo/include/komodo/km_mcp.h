#ifndef KOMODO_KM_MCP_H
#define KOMODO_KM_MCP_H

/*
 * komodo/km_mcp.h — zero-dependency stdio JSON-RPC 2.0 MCP server for Komodo.
 */

#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    KmEngine*    engine;
    KmCartridge* cartridge;
    bool         initialized;
    bool         running;
} KmMcpServer;

void km_mcp_init(KmMcpServer* srv, KmEngine* engine, KmCartridge* cartridge);
bool km_mcp_handle_line(KmMcpServer* srv, const char* line, char* out_buf, size_t out_cap);
int  km_mcp_run_stdio(KmMcpServer* srv);

#endif /* KOMODO_KM_MCP_H */
