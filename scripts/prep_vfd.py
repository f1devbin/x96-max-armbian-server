#!/usr/bin/env python3
"""Готовит dts для X96 Max: отключает spi-gpio и добавляет узел openvfd (TM1618)."""
import re
import sys

SRC = "/tmp/x96.dts"
DST = "/tmp/x96-vfd.dts"

s = open(SRC).read()


def phandle_of(bank):
    i = s.find(bank + " {")
    if i < 0:
        sys.exit("не найден " + bank)
    seg = s[i:i + 1200]
    m = re.search(r"phandle = <(0x[0-9a-f]+)>", seg)
    if not m:
        sys.exit("нет phandle у " + bank)
    return m.group(1)


gpio = phandle_of("bank@40")
gpio_ao = phandle_of("bank@14")
print("gpio =", gpio, " gpio_ao =", gpio_ao)

node = (
    "\topenvfd {\n"
    '\t\tcompatible = "open,vfd";\n'
    '\t\tstatus = "okay";\n'
    f"\t\topenvfd_gpio_clk = <{gpio} 0x40 0x00>;\n"
    f"\t\topenvfd_gpio_dat = <{gpio} 0x3f 0x00>;\n"
    f"\t\topenvfd_gpio_stb = <{gpio_ao} 0x0a 0x00>;\n"
    "\t\topenvfd_chars = <0x04 0x00 0x01 0x02 0x03>;\n"
    "\t\topenvfd_dot_bits = <0x00 0x01 0x02 0x03 0x04 0x05 0x06>;\n"
    "\t\topenvfd_display_type = <0x02 0x00 0x01 0x02>;\n"
    "\t};\n\n"
)

anchor = "\taliases {"
i = s.index(anchor)
s = s[:i] + node + s[i:]

old = '\t\tcompatible = "spi-gpio";'
if old in s:
    s = s.replace(old, old + '\n\t\tstatus = "disabled";', 1)
    print("spi-gpio отключён")
else:
    print("ВНИМАНИЕ: spi-gpio не найден")

open(DST, "w").write(s)
print("готово:", DST)
