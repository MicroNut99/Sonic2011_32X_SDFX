#!/usr/bin/env python3
"""sdfx_lint.py <sdfx/md/build/m68k.elf> <sdfx/md/build/sonic_sd.o> [<sdfx/sh2/build/boot.elf>]

Sonic2011_32X_SDFX: no code of the 68000's program that runs after the start-up may read the cart (0x880000-0x9FFFFF as
the 68000 sees it) - it runs with RV = 1 while it uses the Mega EverDrive PRO's MCU, where such a read never ends on
the console (SDCard-DeepStorage, medpro/).  Looks in the LINKED program:
  - every function of sonic_sd.o and every routine of crt0.s's work RAM part must be in work RAM,
  - and hold no cart address: a string or table gcc put in .rodata, a library call, a jump back into the start-up.
    The exceptions, by name: c_planes, sky_begin and sd_step read the act's / the sky's file through the 32X's bank
    window (0x900000) - with RV = 0, the MCU not in use.
With boot.elf: the SH2s' vector tables, interrupt handlers and resident loader are in SDRAM, and the command interrupt's
handlers (where both SH2s wait while RV = 1) call nothing and name no cart address.
Any one stops the build.  (After OpenLara32X_SDFX's sd/ol_sd_lint.py.)"""
import re, subprocess, sys
P = '/opt/toolchains/sega/m68k-elf/bin/m68k-elf-'
elf, obj = sys.argv[1:3]
out = lambda *a: subprocess.run([P + a[0], *a[1:]], capture_output=True, text=True, check=True).stdout
funcs = {l.split()[-1] for l in out('objdump', '-t', obj).splitlines() if re.search(r'\sF\s', l)}
sym = {}
for l in out('nm', elf).splitlines():
    f = l.split()
    if len(f) == 3:
        sym[f[2]] = int(f[0], 16) & 0xFFFFFF
bad = ['%s is not in work RAM (%06X)' % (n, sym[n]) for n in funcs if n in sym and sym[n] < 0xFF0000]
# crt0.s's work RAM code: do_main up to its tables, then the routines after the font up to its variables
spans = [(sym['do_main'], sym['InitVDPRegs']), (sym['md_clear_planes'], sym['sd_pad'])]
for a, b in spans:
    if not (0xFF0000 <= a < b):
        sys.exit('*** sdfx_lint: crt0.s\'s work RAM code is not where expected (%06X-%06X)' % (a, b))
seen, cur, incrt = 0, None, False
for l in out('objdump', '-D', '-j', '.data', elf).splitlines():
    m = re.match(r'^([0-9a-f]+) <(.+)>:', l)
    if m:
        cur = m.group(2) if m.group(2) in funcs else None
        seen += cur is not None
        continue
    m = re.match(r'^\s*([0-9a-f]+):\t', l)
    if not m or l.count('\t') < 2:
        continue
    at = int(m.group(1), 16) & 0xFFFFFF
    incrt = any(a <= at < b for a, b in spans)
    if not (cur or incrt):
        continue
    for a in re.findall(r'\b(?:0x)?((?:00)?(?:8[89]|9[0-9a-f])[0-9a-f]{4})\b', l.split('\t', 2)[2]):
        if cur in ('c_planes', 'sky_begin', 'sd_step') and int(a, 16) & 0xF00000 == 0x900000:
            continue
        bad.append('%s: %s' % (cur or 'crt0.s', l.strip()))
if seen < 20 or seen != len(funcs):
    sys.exit('*** sdfx_lint: %d of sonic_sd.o\'s %d functions found in %s' % (seen, len(funcs), elf))
if bad:
    sys.exit('*** sdfx_lint: code that runs with RV = 1 reads the cart:\n    ' + '\n    '.join(bad))
print('    sdfx_lint: %d functions of sonic_sd.c and crt0.s\'s routines, all in work RAM, none reads the cart' % seen)

if len(sys.argv) > 3:
    S = '/opt/toolchains/sega/sh-elf/bin/sh-elf-'
    so = lambda *a: subprocess.run([S + a[0], *a[1:]], capture_output=True, text=True, check=True).stdout
    names = {}
    for l in so('nm', sys.argv[3]).splitlines():
        f = l.split()
        if len(f) == 3:
            names[f[2]] = int(f[0], 16)
    bad = []
    for n in ('pri_vbr', 'sec_vbr', 'pri_irq', 'sec_irq', 'pri_cmd_irq', 'sec_cmd_irq', '_scd_load_file', '_secondary', '_pri_vbi_handler', '_scd_vbi_sample'):
        if names.get(n, 0) >> 16 != 0x0600:
            bad.append('%s is not in SDRAM (%08X)' % (n, names.get(n, 0)))
    if names.get('pri_vbr') != 0x06000000:
        bad.append('the vector table is not at 0x06000000')
    d = so('objdump', '-d', '-j', '.text', sys.argv[3]).splitlines()
    for who, nxt in (('pri_cmd_irq', 'pri_pwm_irq'), ('sec_cmd_irq', 'sec_pwm_irq')):
        a, b, n = names[who], names[nxt], 0
        # the handler's own code ends at its first rts (the tables and Chilly's unused words follow)
        done = False
        for l in d:
            m = re.match(r'^\s*([0-9a-f]+):\t([0-9a-f ]+)\t(\S+)(.*)', l)
            if not m or not (a <= int(m.group(1), 16) < b) or done:
                continue
            op, rest = m.group(3), m.group(4)
            n += 1
            if op in ('jsr', 'bsr', 'bsrf', 'jmp', 'braf', 'trapa'):
                bad.append('%s: %s' % (who, l.strip()))
            k = re.search(r'!\s*([0-9a-f]+)', rest)
            if k and (int(k.group(1), 16) & 0xDFFFFFFF) >> 24 in (0x02, 0x03):
                bad.append('%s: %s' % (who, l.strip()))
            if op == 'rts':
                done = True
        if not done or n < 12:
            bad.append('%s: its code was not found' % who)
    if bad:
        sys.exit('*** sdfx_lint (SH2): \n    ' + '\n    '.join(bad))
    print('    sdfx_lint: the SH2s\' resident code is in SDRAM; the command interrupt calls nothing and names no cart address')
