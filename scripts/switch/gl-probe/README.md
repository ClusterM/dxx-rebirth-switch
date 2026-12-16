# Switch fixed-function GL probe

With devkitA64, libnx, switch-sdl2 and the Mesa portlibs installed, run
`make -C scripts/switch/gl-probe all gles1`. The two `gl-probe.nro` files
exercise the same textured quad without game assets:

- `build/`: desktop GL 2.1 request, profile mask explicitly cleared; loads GL entry points through `SDL_GL_GetProcAddress`.
- `build-gles1/`: OpenGL ES 1.1 request, statically linked to `libGLESv1_CM` like DXX's `opengles=1` renderer.

Launch either NRO in Ryujinx or through the Switch homebrew menu. It uses a
2×2 texture, the fixed-function matrix stack, client-side vertex/UV arrays
and a triangle fan. Before swapping it checks one RGBA pixel per quadrant and
a fifth outside the polygon. Results go to the Ryujinx guest debug log and
are appended to `sdmc:/dxx-gl-probe.log`. A successful run ends with
`Readback PASS; glGetError=0x0`.

On Ryujinx 1.4.0 the Switch guest Mesa 20.1.0-rc3 driver reported renderer
`NV120`; explicit desktop GL yielded `4.3 (Compatibility Profile)`, and ES
yielded `OpenGL ES-CM 1.1`. Both rendered red, green, blue and yellow with a
black border at 1280×720. Only setting the major/minor version to 2.1,
without clearing SDL's Switch default ES profile, yielded OpenGL ES 3.2:
legacy addresses were non-null but the image stayed black (`0x502`).
