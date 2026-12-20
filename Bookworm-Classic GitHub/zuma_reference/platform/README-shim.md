# platform/ (hand-written Vita layer)
- `xna_shim.h` / `xna_shim.cpp`: the C++ XNA shim. Stubs now; backend code comes milestone by milestone.
- `AppResources.h` / `AppResources_data.cpp`: replaces the translated AppResources.
Files here are put FIRST on the include path, so a hand-written `X.h` replaces a generated `X.h` (exclude the generated `X.cpp` from the build).
