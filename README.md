# ASCII Shader

Real-time ASCII rendering of procedurally generated terrain (CS33400/ECE30834 final project).

## Build

Requires CMake 3.20+ and a C++17 compiler. Dependencies (GLFW 3.4, GLM, Dear ImGui) are fetched automatically.

```sh
cmake -S . -B build
cmake --build build
./build/ascii_shader        # Windows (MSVC): build\Release\ascii_shader.exe or build\Debug\...
```

## Controls (current)

- Left-drag: orbit camera
- Scroll: zoom
- Esc: quit
- Terrain panel: seed, noise parameters, water level, mesh resolution/size

## Status

- [x] Window + OpenGL 3.3 core context
- [x] Seeded fBm Perlin heightmap terrain with live parameters
- [ ] ASCII post-process (cell grid + glyph atlas)
- [ ] Full color / ASCII-only toggle
- [ ] First-person camera, jumping, ground collision
- [ ] Edge glyphs, sky, vegetation
