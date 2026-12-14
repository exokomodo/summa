# spirv.h

Direct Scheme S-expression shader compiler targeting **SPIR-V 1.3** binary and **Metal Shading Language (MSL)**.
Zero external dependencies (`glslc`/`shaderc` not required).

## Usage

Define `SUMMA_SPIRV_IMPLEMENTATION` in one translation unit before including the header:

```c
#define SUMMA_SPIRV_IMPLEMENTATION
#include <summa/spirv/spirv.h>
```

## Shader Grammar

```scheme
(shader :vertex
  (uniforms (0 :mat4 mvp) (1 :vec4 tint))
  (inputs   (0 :vec2 pos) (1 :vec4 color))
  (outputs  (0 :vec4 v-color))
  (body
    (set! gl-position (* mvp (vec4 pos 0.0 1.0)))
    (set! v-color (* color tint))))

(shader :fragment
  (samplers (0 tex))
  (inputs   (0 :vec2 v-uv) (1 :vec4 v-color))
  (outputs  (0 :vec4 frag-color))
  (body
    (set! frag-color (* (sample tex v-uv) v-color))))
```

| Feature  | Supported                                                                  |
| -------- | -------------------------------------------------------------------------- |
| Stages   | `:vertex`, `:fragment`                                                     |
| Types    | `:bool`, `:int`, `:float`, `:vec2`, `:vec3`, `:vec4`, `:mat4`              |
| Ops      | `+`, `-`, `*`, `/`, `<`, `<=`, `>`, `>=`, `=`, `and`, `or`, `not`          |
| Builtins | `vec2/3/4`, swizzles (`.xy`, `.rgb`), `GLSL.std.450` math, `dot`, `sample` |
| Forms    | `let`, `if`, `begin`, `set!` (including `gl-position` output in vertex)    |

## Binding Conventions (SDL3 GPU Compatible)

- **SPIR-V:** Vertex uniforms bind to `DescriptorSet 1, Binding 0`; Fragment samplers bind to
  `DescriptorSet 2, Binding N`; Fragment uniforms bind to `DescriptorSet 3, Binding 0`.
- **MSL:** Entry point `main0`, `[[stage_in]]` attributes/user varyings (`[[user(locnN)]]`),
  `constant Uniforms& u [[buffer(0)]]`, and `texture2d<float> name [[texture(N)]], sampler name_smp [[sampler(N)]]`.
