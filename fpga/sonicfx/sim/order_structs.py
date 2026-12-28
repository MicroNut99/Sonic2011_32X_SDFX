# order_structs.py lib_base out.sv - krikzz's structs.sv and sys_cfg.sv (MIT) with their typedefs in the order they
# depend on each other (Quartus takes them as they are; Verilator wants a type defined before its use). Simulation
# only: the Quartus build uses krikzz's files unchanged. Packed here too (Verilator 5.020 cannot connect krikzz's
# MemBus interface to an unpacked struct); every field is a bit vector, so the values are the same.
import re, sys
base, out = sys.argv[1], sys.argv[2]
src = open(base + '/sys_cfg.sv').read() + '\n' + open(base + '/structs.sv').read()
blocks, rest = {}, []
for m in re.finditer(r'typedef\s+struct\s*\{(.*?)\}\s*(\w+)\s*;', src, re.S):
    blocks[m.group(2)] = m.group(0)
others = re.sub(r'typedef\s+struct\s*\{.*?\}\s*\w+\s*;', '', src, flags=re.S)
done, order = set(), []
def visit(n):
    if n in done or n not in blocks: return
    done.add(n)
    for d in blocks:
        if d != n and re.search(r'\b' + d + r'\b', blocks[n].split('{', 1)[1].rsplit('}', 1)[0]): visit(d)
    order.append(n)
for n in blocks: visit(n)
packed = [re.sub(r'typedef\s+struct\s*\{', 'typedef struct packed {', blocks[n], count=1) for n in order]  # (packed for Verilator)
open(out, 'w').write('\n'.join(packed) + '\n' + others)
print(len(order), 'typedefs:', ' '.join(order))
