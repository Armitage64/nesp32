#!/usr/bin/env python3
"""probes/measure.lua with the netplay ROM's addresses before it.

    measure.py NET_DBG probes/measure.lua OUT.lua
"""

import sys

NAMES = ("net_session", "net_stalls", "net_skips", "net_decide_catch", "net_irq", "net_irq_at")


def labels(path):
    found = {}
    with open(path) as handle:
        for line in handle:
            if not line.startswith("sym\t"):
                continue
            fields = dict(field.split("=", 1) for field in line[4:].strip().split(","))
            name = fields.get("name", "").strip('"')
            if name in NAMES and "val" in fields:
                found[name] = int(fields["val"], 16)
    missing = [name for name in NAMES if name not in found]
    if missing:
        sys.exit("not in %s: %s" % (path, ", ".join(missing)))
    return found


def main():
    dbg, script, out = sys.argv[1:4]
    found = labels(dbg)
    table = ", ".join("%s = 0x%04X" % (name, found[name]) for name in NAMES)
    with open(script) as handle:
        body = handle.read()
    with open(out, "w") as handle:
        handle.write("-- Made by tools/measure.py from %s: the netplay ROM's addresses.\n" % dbg)
        handle.write("L = { %s }\n\n" % table)
        handle.write(body)


if __name__ == "__main__":
    main()
