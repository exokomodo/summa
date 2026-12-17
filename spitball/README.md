# Spitball & Spitflat Physics Sandbox

Interactive 3D (`spitball`) and 2D (`spitflat`) rigid-body physics sandbox and R7RS Scheme libraries built on Komodo.

## Running the Sandbox

```sh
bazel run //spitball:sandbox
```

Headless rendering and CLI flags:

```sh
bazel run //spitball:sandbox -- --headless --frames 20 --mode 3d --preset box-pyramid --capture /tmp/spitball_3d.png
bazel run //spitball:sandbox -- --headless --frames 20 --mode 2d --preset bridge --capture /tmp/spitball_2d.png
```

| Flag               | Description                                                  |
| ------------------ | ------------------------------------------------------------ |
| `--headless`       | Step and rasterize without opening an SDL3 window            |
| `--frames N`       | Frame count to run (headless default: `1`)                   |
| `--width W`        | Viewport width in pixels (default: `1200`)                   |
| `--height H`       | Viewport height in pixels (default: `760`)                   |
| `--dt F`           | Fixed timestep in seconds (default: `0.016667`)              |
| `--mode 3d\|2d`    | Initial simulation dimension (`3d` default, or `2d`)         |
| `--preset NAME`    | Initial preset (`box-pyramid`, `pendulum`, `box-tower`, etc) |
| `--cartridge FILE` | Override cartridge Scheme entrypoint                         |
| `--lib-path DIR`   | Extra `.sld` library search directory (repeatable)           |
| `--capture FILE`   | Write final rasterized framebuffer to a PNG file             |
| `--dump-dron`      | Print final Komodo DRON world snapshot to stdout             |

## Controls & Features

| Control / UI        | Action                                                                                      |
| ------------------- | ------------------------------------------------------------------------------------------- |
| Left click / drag   | Use active tool (`Launch`, `Grab`, `Box`, `Sphere`, `Caps`, `Hull/Poly`, `Blast`)           |
| Right drag          | Orbit camera (3D yaw/pitch) or pan camera (2D)                                              |
| Mouse wheel         | Zoom camera distance (3D) or pixels-per-meter scale (2D)                                    |
| `3D` / `2D` toggle  | Switch between 3D Spitball and 2D Spitflat scenes                                           |
| `Play` / `Step`     | Pause, resume, or single-step simulation by one frame                                       |
| `Presets`           | 3D: Pyramid, Pendulum, Domino, Zero-G, CCD Wall; 2D: Tower, Chain, Funnel, Bridge, CCD Wall |
| `Grav/Bounce/Frict` | Live sliders updating world gravity and dynamic body material properties                    |
| `Debug Overlays`    | Toggle `AABBs`, `Joints`, `Contacts`, and `Sleep` visualizations                            |
| `Ray` tool          | Continuous laser sight using `raycast-closest` with hit normal vector                       |

## Using the R7RS Scheme Libraries

Register `spitball/lib` as a library path and call `spitball_scheme_register(cart, ctx)` from C to import `(summa
spitball)` (3D) and `(summa spitflat)` (2D) in any Komodo or `summa/scheme` cartridge.

```scheme
(import (scheme base)
        (summa spitball)
        (summa spitflat))

(define w3 (spitball-world-create '(0.0 -9.81 0.0)))
(define ground (spitball-create-plane w3 '(0.0 1.0 0.0) 0.0))
(define box (spitball-create-box w3 '(0.0 3.0 0.0) '(0.5 0.5 0.5)))
(spitball-world-step w3 0.016667)
(define mat (spitball-body-render-matrix w3 box))
(spitball-world-destroy w3)

(define w2 (spitflat-world-create '(0.0 -9.81)))
(define floor2 (spitflat-create-box w2 '(0.0 -0.5) 10.0 0.5 'static))
(define ball2 (spitflat-create-circle w2 '(0.0 2.0) 0.5))
(spitflat-world-step w2 0.016667)
(define verts (spitflat-body-world-vertices w2 floor2))
(spitflat-world-destroy w2)
```

### `(summa spitball)` 3D API Summary

- **World**: `spitball-world-create`, `spitball-world-destroy`, `spitball-world-step`,
  `spitball-world-set-gravity!`, `spitball-world-gravity`, `spitball-world-body-count`,
  `spitball-world-joint-count`, `spitball-world-bodies`, `spitball-world-joints`
- **Bodies & Shapes**: `spitball-create-sphere`, `spitball-create-box`, `spitball-create-capsule`,
  `spitball-create-plane`, `spitball-create-convex-hull`, `spitball-destroy-body`, `spitball-body-valid?`,
  `spitball-body-type`, `spitball-body-shape-info`, `spitball-body-position`, `spitball-body-set-position!`,
  `spitball-body-orientation`, `spitball-body-set-orientation!`, `spitball-body-transform`,
  `spitball-body-render-matrix`, `spitball-body-aabb`, `spitball-body-velocity`, `spitball-body-set-velocity!`,
  `spitball-body-angular-velocity`, `spitball-body-set-angular-velocity!`, `spitball-body-mass`,
  `spitball-body-set-material!`, `spitball-body-set-damping!`, `spitball-body-set-axis-locks!`,
  `spitball-body-set-filter!`, `spitball-body-set-sensor!`, `spitball-body-bullet?`, `spitball-body-set-bullet!`,
  `spitball-body-sleeping?`, `spitball-body-wake!`,
  `spitball-apply-force!`, `spitball-apply-force-at-point!`, `spitball-apply-torque!`, `spitball-apply-impulse!`,
  `spitball-apply-impulse-at-point!`
- **Joints**: `spitball-create-point-joint`, `spitball-create-distance-joint`, `spitball-create-spring-joint`,
  `spitball-create-hinge-joint`, `spitball-create-slider-joint`, `spitball-destroy-joint`, `spitball-joint-valid?`,
  `spitball-joint-set-limits!`, `spitball-joint-set-motor!`, `spitball-joint-set-motor-damping!`,
  `spitball-joint-set-break-impulse!`, `spitball-joint-reaction-impulse`, `spitball-joint-hinge-angle`,
  `spitball-joint-slider-position`, `spitball-joint-anchors`
- **Spatial Queries & Events**: `spitball-raycast-closest`, `spitball-raycast-all`, `spitball-sphere-cast`,
  `spitball-query-aabb`, `spitball-overlap-point`, `spitball-contact-events`

### `(summa spitflat)` 2D API Summary

- **World**: `spitflat-world-create`, `spitflat-world-destroy`, `spitflat-world-step`,
  `spitflat-world-set-gravity!`, `spitflat-world-gravity`, `spitflat-world-body-count`,
  `spitflat-world-joint-count`, `spitflat-world-bodies`, `spitflat-world-joints`
- **Bodies & Shapes**: `spitflat-create-circle`, `spitflat-create-box`, `spitflat-create-capsule`,
  `spitflat-create-segment`, `spitflat-create-polygon`, `spitflat-destroy-body`, `spitflat-body-valid?`,
  `spitflat-body-type`, `spitflat-body-shape-info`, `spitflat-body-position`, `spitflat-body-set-position!`,
  `spitflat-body-angle`, `spitflat-body-set-angle!`, `spitflat-body-velocity`, `spitflat-body-set-velocity!`,
  `spitflat-body-angular-velocity`, `spitflat-body-set-angular-velocity!`, `spitflat-body-world-vertices`,
  `spitflat-body-aabb`, `spitflat-body-set-material!`, `spitflat-body-set-damping!`,
  `spitflat-body-set-fixed-rotation!`, `spitflat-body-set-filter!`, `spitflat-body-set-sensor!`,
  `spitflat-body-bullet?`, `spitflat-body-set-bullet!`,
  `spitflat-body-sleeping?`, `spitflat-body-wake!`, `spitflat-apply-force!`, `spitflat-apply-force-at-point!`,
  `spitflat-apply-torque!`, `spitflat-apply-impulse!`, `spitflat-apply-impulse-at-point!`
- **Joints**: `spitflat-create-revolute-joint`, `spitflat-create-distance-joint`, `spitflat-create-spring-joint`,
  `spitflat-create-weld-joint`, `spitflat-create-mouse-joint`, `spitflat-create-prismatic-joint`,
  `spitflat-joint-set-target!`, `spitflat-destroy-joint`, `spitflat-joint-valid?`,
  `spitflat-joint-set-limits!`, `spitflat-joint-set-motor!`, `spitflat-joint-set-motor-damping!`,
  `spitflat-joint-set-break-impulse!`, `spitflat-joint-reaction-impulse`, `spitflat-joint-revolute-angle`,
  `spitflat-joint-prismatic-translation`, `spitflat-joint-anchors`
- **Spatial Queries & Events**: `spitflat-raycast-closest`, `spitflat-raycast-all`, `spitflat-query-aabb`,
  `spitflat-query-point`, `spitflat-contact-events`
