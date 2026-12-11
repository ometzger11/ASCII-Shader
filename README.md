# ASCII Shader

Real-time ASCII rendering of a procedurally generated wilderness (CS33400/ECE30834 final project).
The scene (terrain, water, vegetation, wildlife, sky) is rendered normally to an offscreen buffer,
then redrawn as a grid of font glyphs picked by brightness, with edge glyphs along silhouettes.

## Build

Requires CMake 3.20+ and a C++17 compiler. Dependencies (GLFW 3.4, GLM 1.0.3, Dear ImGui 1.92.9)
are fetched automatically. The glyph font (Cousine, from Dear ImGui's `misc/fonts`) is embedded
at build time, so the app needs no files at runtime.

```sh
cmake -S . -B build
cmake --build build
./build/ascii_shader        # Windows (MSVC): build\Release\ascii_shader.exe or build\Debug\...
```

Built and run on macOS (Apple Silicon). Windows is a target but has not been tested yet.

## Controls

| Key / input | Orbit view | Walk mode |
| --- | --- | --- |
| Mouse | Left-drag: orbit, scroll: zoom | Look around |
| W A S D | Pan (Shift: faster) | Move (Shift: sprint) |
| Space | | Jump |
| F | Enter walk mode | Leave walk mode |
| Tab | | Free the cursor to use the panel (Tab again to look around) |
| M | Cycle render mode: ASCII only, full color, off | same |
| H | Hide / show the parameter panel | same |
| Esc | Open the menu | Open the menu (pauses walking) |

The app opens on a title menu: Explore, drop into a forest, near a deer herd or on an island,
**Settings**, **Change defaults**, Quit. Esc reopens it at any time.

- **Settings** (saved to `settings.ini`): max FPS, VSync, fullscreen, UI scale, mouse
  sensitivity, invert Y, walk/sprint speed, field of view.
- **Change defaults** (saved to `defaults.ini`): every scene parameter in one searchable list,
  next to its factory value. The scene starts from these, and "Reset params" returns to them.

Both files are written to the folder the app is run from. Delete them to get factory values back.
"Copy params" in the panel copies every current setting to the clipboard as C++ defaults.

## Features

- **Terrain:** seeded fBm Perlin heightmap, height/slope coloring, beaches, detected islands with
  their own biome, animated water with tide, waves, foam and depth-based color.
- **Vegetation:** procedural low-poly pines, broadleaf and birch trees, bushes, flowers, grass,
  rocks, palms and shells; forest patches with clearings; wind sway.
- **Wildlife:** crabs on island beaches; deer herds (bucks, does, spotted fawns) that graze, look
  up at you, and bolt if rushed. Both avoid trunks and rocks.
- **Lighting:** sun shadow map, hemisphere ambient, per-mesh ambient occlusion, fog, sky with sun.
- **First person:** walking, sprinting, jumping, terrain and obstacle collision.
- **ASCII pass:**
  - Per-cell color chosen by a vote of the pixels in the cell; glyph chosen by brightness from an
    editable ramp. The brightest cells get a filled square in ASCII-only mode.
  - ASCII-only mode (colored glyphs on black) and full-color mode (glyph over the cell's color).
  - Edge glyphs (`| \ _ /`) from depth discontinuities, with a distance cutoff. Grass, flowers,
    crabs, deer and water are excluded, using an object-ID buffer.
  - Live controls for cell size, exposure, gamma, thresholds and colors.

## Status

- [x] Window + OpenGL 3.3 core context
- [x] Seeded fBm Perlin heightmap terrain with live parameters
- [x] ASCII post-process (cell grid + glyph atlas)
- [x] Full color / ASCII-only toggle
- [x] First-person camera, jumping, ground collision
- [x] Title / pause menu, Settings and Change defaults screens
- [x] Edge glyphs, sky, vegetation
- [ ] Per-object glyph sets (object IDs are in place)
- [ ] Windows build verified
