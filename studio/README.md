# Summa Studio — Modular Application & Game Suite

**Summa Studio** is the unified multi-window workbench for building full interactive **applications and games** on top
of Summa's **Komodo** engine, **R7RS Scheme**, **Bred IDE**, **Terminal**, **Spitball/Spitflat Physics**,
**Modeler**, **Texture**, **PixelArt**, **SFX**, and **DAW**.

Because Komodo is Summa's single unified engine for both games and GUI applications, every app created in Studio shares
the same deterministic simulation loop, immediate-mode UI (`km_ui_*`), batched SDL3 GPU renderer (`KmDrawList`),
R7RS Scheme runtime, tagged `.dron` serialization, and PKZIP `.zip` cartridge bundle pipeline.

## Key Pillars

1. **Komodo Unified Application & Game Engine**: Games and desktop applications run on the exact same architecture —
   modular `KmAppKernelVTable` kernels writing isolated `KmPaneSurface` draw lists inside docked panes, exportable
   as standalone Scheme cartridges (`main.scm`) + `.dron` manifests.
2. **Prime AI-Agent Authoring Workflow (Unified MCP + Scheme REPL)**: Studio exposes **all 9 workspaces plus Komodo**
   behind a single composable JSON-RPC 2.0 MCP server (`studio --mcp` headlessly or `studio --gui-mcp` live alongside the
   GUI), combined with live Scheme REPL evaluation (`studio/eval`, `bred/eval_scheme`, `komodo_eval`). An AI agent can
   scaffold a project, paint sprites, generate PBR textures, sculpt 3D meshes, synthesize SFX, compose DAW tracks,
   wire stage entities, inspect screenshots, run commands inside the embedded terminal, and export runnable `.zip`
   application bundles end-to-end.
3. **Standardized `.dron` + `.zip` Data Formats**: Every workspace persists its authoring data as tagged S-expression
   DRON (`^StudioProject`, `^StudioScene`, `^SpriteAsset`, `^TextureGraph`, `^MeshAsset`, `^SfxPatch`, `^DawSong`,
   `^PhysicsWorld`, `^TerminalSession`) and packages into portable PKZIP STORE `.zip` bundles (`project.dron` +
   `scene.dron` + `main.scm` + `assets/*.dron`) via zero-dependency `km_bundle.h`.
4. **Classic Game-Engine Layout, Universal Drag-and-Drop & User Settings**: Studio opens in its classic `engine`
   layout: centered 800x600 **Scene Stage** (and **Bred** `main.scm`) in the middle viewing panel, **Assets** Browser +
   **Terminal** docked along the bottom, and **Hierarchy** (Scene Graph + Inspector + Scene REPL) docked on the right.
   Drag any tab onto headers, the 5-way Docking Compass, or outer root edges (or drag new panels directly out of
   `+ Tools`), drag entities in **Hierarchy** to reparent/reorder, drag assets onto **Scene** or **Hierarchy** to spawn
   or bind them, and persist custom layouts & preferences automatically to `~/.config/exokomodo/studio/settings.dron`
   (`^StudioSettings`).

## Threading & Synchronization Architecture

Studio runs 2, 3, or 4 visible panes side-by-side (`starter`, `quad`, `code+term`, `modeler+texture`,
`pixelart+scene`, `daw+sfx`) at smooth interactive frame rates without data races or lock contention on `KmEngine`.

### Thread Ownership Matrix

| Thread      | Role                                       | Owned / Mutated State                                                                                 | Forbidden Operations                                        |
| ----------- | ------------------------------------------ | ----------------------------------------------------------------------------------------------------- | ----------------------------------------------------------- |
| `T_MAIN`    | SDL3 event loop, scheduler, GPU compositor | `KmEngine`, `KmWindow`, `StudioDockTree`, `MAIN_ONLY` kernels, GPU uploads, `StudioAssetBus` dispatch | Running parallel heavy bakes un-queued                      |
| `T_WORKERS` | `KmJobSystem` worker threads (`W1..WN`)    | Per-pane `KmStrand`, assigned `PARALLEL` kernel state, isolated `KmPaneSurface`                       | Mutating `KmEngine`, SDL3, OpenGL/Vulkan, or `summa/scheme` |
| `T_AUDIO`   | SDL3 audio device callback                 | Lock-free SPSC `KmAudioRing` consumer + `KmAudioMixer`                                                | Blocking mutexes, heap allocation, file I/O                 |
| `T_MCP`     | `--gui-mcp` background stdio reader        | Stdin line buffer + `StudioMcpBridge` condvar handoff                                                 | Direct mutation of any kernel outside Phase 3               |

### Kernel Thread Policies

| Workspace   | Policy                       | Execution Thread  | Isolation Mechanism                                        |
| ----------- | ---------------------------- | ----------------- | ---------------------------------------------------------- |
| `Scene`     | `KM_KERNEL_THREAD_MAIN_ONLY` | `T_MAIN`          | Owns `800x600` stage editor + live `KmCartridge` runtime   |
| `Hierarchy` | `KM_KERNEL_THREAD_MAIN_ONLY` | `T_MAIN`          | Scene Graph hierarchy tree, entity Inspector & REPL        |
| `Assets`    | `KM_KERNEL_THREAD_MAIN_ONLY` | `T_MAIN`          | Project file/DRON asset browser & drag-and-drop source     |
| `Bred`      | `KM_KERNEL_THREAD_MAIN_ONLY` | `T_MAIN`          | Owns `summa/scheme` REPL + embedded `*terminal*` PTY view  |
| `Terminal`  | `KM_KERNEL_THREAD_PARALLEL`  | `KmStrand` (`W#`) | Non-blocking PTY read/VT parse + staged GPU cell draw list |
| `Modeler`   | `KM_KERNEL_THREAD_PARALLEL`  | `KmStrand` (`W#`) | Software 3D rasterizer + modifier eval -> staged RGBA tex  |
| `Texture`   | `KM_KERNEL_THREAD_PARALLEL`  | `KmStrand` (`W#`) | 23-node procedural PBR graph + cooperative `KmCancelToken` |
| `PixelArt`  | `KM_KERNEL_THREAD_PARALLEL`  | `KmStrand` (`W#`) | Layer compositing & sprite preview staged to RGBA texture  |
| `SFX`       | `KM_KERNEL_THREAD_PARALLEL`  | `KmStrand` (`W#`) | Real-time FM/subtractive synth DSP + staged one-shot PCM   |
| `DAW`       | `KM_KERNEL_THREAD_PARALLEL`  | `KmStrand` (`W#`) | Multi-track sequencer + `KmAudioRing` lock-free producer   |
| `Spitball`  | `KM_KERNEL_THREAD_PARALLEL`  | `KmStrand` (`W#`) | Dedicated 3D/2D rigid-body world + projection draw list    |

### Strict 5-Phase Deterministic Frame Loop

```mermaid
sequenceDiagram
    participant Main as T_MAIN (Engine & UI Host)
    participant Pool as T_WORKERS (KmJobSystem + KmStrand)
    participant Bus as StudioAssetBus
    participant MCP as T_MCP (--gui-mcp Bridge)

    Note over Main: Phase 1 — Host Input & Isolation
    Main->>Main: km_engine_begin_step + toolbar/+Tools + tab drag/dock
    Main->>Main: Route isolated KmInputState & reset KmPaneSurfaces

    Note over Main,Pool: Phase 2 — Concurrent Execution Barrier
    par Parallel Visible Kernels
        Main->>Pool: km_strand_submit(KM_JOB_PRIO_FRAME, tick_and_draw)
        Pool->>Pool: Modeler / Texture / Terminal / PixelArt / SFX / DAW / Spitball
    and Main-Only Kernels (while workers execute)
        Main->>Main: Execute Scene / Bred on T_MAIN
    end
    Main->>Pool: km_job_fence_wait (Main steals unstarted frame jobs)

    Note over Main,Bus: Phase 3 — Deterministic Commit & Hot-Reload
    Main->>Main: km_pane_surface_commit_to_engine + Scene<->Bred Play/Sync
    Main->>Bus: Drain staged_assets -> studio_asset_bus_dispatch_pending
    Main->>MCP: Drain pending --gui-mcp JSON-RPC request safely on T_MAIN

    Note over Main: Phase 4 & 5 — Clip-Sandboxed Composite & Present
    Main->>Main: km_draw_push_clip(body) + km_draw_list_append + drag overlay
    Main->>Main: km_engine_end_step + km_window_present
```

### Key Safety Invariants

1. **Copy-on-Stage `KmPaneSurface`**: Worker threads never call `km_texture_create_rgba` or `km_audio_create_pcm`.
   Instead they stage texture pixel buffers, one-shot PCM arrays, clipboard writes, open-file requests, and
   cross-pane asset events on their pane's private `KmPaneSurface`. `T_MAIN` commits all staged ops in deterministic
   depth-first leaf order during Phase 3.
2. **Per-Pane `KmStrand` Serialization**: Each workspace holds a FIFO `KmStrand` so asynchronous bakes or back-to-back
   frame ticks for the same pane can never run concurrently against each other, while distinct panes scale across cores.
3. **Focus & Clip Sandboxing**: `studio_dock_route_input` filters pointer events strictly to the hovered pane body
   (suppressing clicks during active tab drags, splitter drags, or open menus) and keyboard/text events strictly to the
   focused pane. Phase 4 wraps every composited draw list in `km_draw_push_clip(&app->engine.draw, leaf->body_rect)`.
4. **Lock-Free Audio Streaming**: `daw` pushes PCM frames into a single-producer/single-consumer `KmAudioRing`
   consumed directly inside the SDL3 audio thread (`km_engine_set_audio_ring`).

## Standardized `.dron` Formats & Workspaces

| Namespace  | File Extension  | Root DRON Tag      | AssetBus Publishes / Consumes            |
| ---------- | --------------- | ------------------ | ---------------------------------------- |
| `studio`   | `project.dron`  | `^StudioProject`   | Orchestrates `StudioAssetBus` & `.zip`   |
| `scene`    | `.scene.dron`   | `^StudioScene`     | 800x600 stage editor & live `main.scm`   |
| `bred`     | `.scm`          | Scheme / text      | Edits `main.scm`, `*terminal*` & REPL    |
| `terminal` | `.term.dron`    | `^TerminalSession` | Embeddable PTY module & cartridge        |
| `modeler`  | `.mesh.dron`    | `^MeshAsset`       | Consumes `texture`, publishes `mesh`     |
| `texture`  | `.tex.dron`     | `^TextureGraph`    | Publishes `texture` (`0x54585042u` RGBA) |
| `pixelart` | `.sprite.dron`  | `^SpriteAsset`     | Publishes `sprite` (`PNG`/`DRON`)        |
| `sfx`      | `.sfx.dron`     | `^SfxPatch`        | Publishes `sfx`                          |
| `daw`      | `.song.dron`    | `^DawSong`         | Publishes `daw` + streams `KmAudioRing`  |
| `spitball` | `.physics.dron` | `^PhysicsWorld`    | Consumes `mesh` convex hulls             |

## Building & Running

```sh
# Launch classic game-engine Studio layout (`engine`: Scene/Bred center, Assets/Terminal bottom, Hierarchy right)
bazel run --config=release //studio:studio

# Launch minimal 2-pane Starter Studio (Scene | Bred main.scm)
bazel run --config=release //studio:studio -- --layout starter

# Launch 4-pane Studio (Scene | Bred / Modeler | Texture)
bazel run --config=release //studio:studio -- --layout quad

# Run headless unified JSON-RPC 2.0 MCP server (AI-agent authoring mode)
bazel run --config=release //studio:studio -- --mcp --project /tmp/my_app

# Launch GUI with live --gui-mcp stdio bridge filtered to specific namespaces
bazel run --config=release //studio:studio -- --gui-mcp --mcp-namespace studio,pixelart,scene

# Run Studio test suite (quad threading, drag/drop dock, live Play/Stop, AssetBus, AI-agent export+boot)
bazel test --config=asan //studio:studio_test
```
