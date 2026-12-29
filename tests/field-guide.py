#!/usr/bin/env python3
"""Write the code of docs/field-guide.typ as C, for make check to compile.

The first block is a whole program. The others go in a function, where the names
that they use for an app's own things exist.
"""
import re
import sys
from pathlib import Path

blocks = re.findall(r"```c\n(.*?)```", Path(sys.argv[1]).read_text(), re.S)
if len(blocks) < 8:
    sys.exit("field-guide.py: where are the blocks?")
program, *rest = blocks
print('#include "swan-icons.h"\n#include "swan-system.h"\n' + program + """
struct item { unsigned id; const char *name; };
void sheet(sw_ui *ui, sw_io *io, void (*start)(sw_io *, void *), bool (*tick)(sw_io *, void *));
void sheet(sw_ui *ui, sw_io *io, void (*start)(sw_io *, void *), bool (*tick)(sw_io *, void *)) {
    static sw_app app;
    static char text[80];
    static bool on;
    static int size, volume, tab, guests, count;
    static float x, y, values[60];
    static const char *names[3];
    static struct item items[1];
    static struct sw_sys_cpu cpu;
    static struct sw_sys_memory memory;
    static struct sw_sys_battery_info battery;
""")
for block in rest:
    print("{\n" + block + "}")
print("}")
