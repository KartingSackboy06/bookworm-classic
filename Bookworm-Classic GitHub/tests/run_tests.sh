#!/bin/sh
# Run from the translator folder (zuma-translator-v0.3) after unzipping zuma-ext-v0.1 over it.
set -e
CXX=${CXX:-clang++}
python3 tools/gen_resources.py /tmp/zx_gen.cpp cs_register_test tests/Test.resx tests/Test.fr.resx tests/Test.fr-CA.resx
$CXX -std=c++17 -Wall -Wextra -Wno-trigraphs -I runtime -I platform -I tests tests/resources_test.cpp /tmp/zx_gen.cpp platform/AppResources_data.cpp -o /tmp/zx_res && /tmp/zx_res
python3 tests/io_fixture.py /tmp/zx_io_fixture.bin >/dev/null && cp /tmp/zx_io_fixture.bin tests/io_fixture.bin
$CXX -std=c++17 -Wall -Wextra -I runtime tests/io_test.cpp -o /tmp/zx_io && /tmp/zx_io tests
$CXX -std=c++17 -Wall -Wextra -I runtime tests/array_test.cpp -o /tmp/zx_arr && /tmp/zx_arr
$CXX -std=c++17 -Wall -Wextra -I runtime tests/utf16_test.cpp -o /tmp/zx_u16 && /tmp/zx_u16
$CXX -std=c++17 -Wall -Wextra -I runtime tests/sets_test.cpp -o /tmp/zx_sets && /tmp/zx_sets
$CXX -std=c++17 -Wall -Wextra -I runtime tests/r8_test.cpp -o /tmp/zx_r8 && /tmp/zx_r8
