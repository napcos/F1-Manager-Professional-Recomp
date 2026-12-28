#!/usr/bin/env python3
"""Tell code from data among the relocation targets of a DOS LE executable.

Usage: find_code_data.py F1.EXE hints/f1 [address of data ...]

Follows the code from the entry point and from every plausible function
pointer, then writes two hint files for SR into the given directory:

  fixup_interpret_as_code.sci         targets that start an instruction
  fixup_do_not_interpret_as_code.sci  all other targets in the code object

Some data looks like plausible code. Name it by its address, as in the hints:

  hints/f1          none
  hints/f1-english  B2D14 130618 13061C

Those were found by comparing the two editions, whose code is nearly the same.

Needs the "capstone" package.
"""
import collections
import re
import struct
import sys

from capstone import CS_ARCH_X86, CS_MODE_32, Cs
from capstone.x86 import X86_OP_IMM, X86_OP_MEM


class Image:
    def __init__(self, data):
        start = data.find(b"LE\0\0")
        le = data[start:]
        word = lambda at: struct.unpack_from("<I", le, at)[0]
        table, fixup_pages, records = word(0x40), word(0x68), word(0x6C)
        objects = [struct.unpack_from("<6I", le, table + 24 * i) for i in range(word(0x44))]
        size, self.base, _, first, count, _ = objects[0]
        if word(0x18) != 1:
            raise SystemExit("The entry point is not in object 1")
        self.entry = word(0x1C)
        # DataPagesOffset counts from the MZ header, which may follow a DOS stub.
        mz = next(m.start() for m in re.finditer(b"MZ", data)
                  if data[m.start() + 0x3C:m.start() + 0x40] == struct.pack("<I", start - m.start()))
        page = word(0x28)
        self.code = data[mz + word(0x80):][:count * page][:size].ljust(size, b"\0")
        self.sources = set()                        # patched dwords in the code object
        self.internal = {}                          # source offset -> target offset, both in object 1
        self.targets = collections.defaultdict(set)  # target offset -> referencing objects
        for index, (_, _, _, first, count, _) in enumerate(objects):
            for number in range(count):
                at, end = struct.unpack_from("<2I", le, fixup_pages + 4 * (first - 1 + number))
                while at < end:
                    record = le[records + at:records + at + 9]
                    source = struct.unpack_from("<h", record, 2)[0] + number * page
                    if record[0] == 2:
                        at += 5
                        continue
                    if record[0] != 7 or record[1] & ~16:
                        raise SystemExit("Unsupported relocation %r" % record)
                    wide = record[1] & 16
                    target = struct.unpack_from("<I" if wide else "<H", record, 5)[0]
                    at += 9 if wide else 7
                    if index == 0:
                        self.sources.add(source)
                    if record[4] == 1:
                        self.targets[target].add(index)
                        if index == 0:
                            self.internal[source] = target


# Compilers do not emit these; meeting one means the bytes are data.
IMPLAUSIBLE = {"hlt", "aam", "aad", "arpl", "bound", "into", "salc", "daa", "das", "aaa", "aas", "insb", "insd",
               "lcall", "ljmp", "int1", "icebp", "xlatb"}


class Tracer:
    START, INSIDE = 1, 2

    def __init__(self, image):
        self.image = image
        self.decoder = Cs(CS_ARCH_X86, CS_MODE_32)
        self.decoder.detail = True
        self.owner = bytearray(len(image.code))
        self.done, self.data, self.tables, self.pointers, self.queue, self.weak = set(), set(), set(), [], [], set()

    def trace(self, seed, weak):
        """Decode from seed; keep the result only if it is consistent.

        Weak seeds are immediates that may point to data, so they get a
        stricter check than call and jump targets."""
        code, sources, internal = self.image.code, self.image.sources, self.image.internal
        found, stack, tables, pointers, calls = {}, [seed], [], [], []
        while stack:
            at = stack.pop()
            keys = None  # case values that a "repne scasd" switch searches
            while at not in found and (at >= len(code) or self.owner[at] != self.START):
                if at >= len(code) or self.owner[at] == self.INSIDE or code[at:at + 6] == bytes(6):
                    return
                ins = next(self.decoder.disasm(code[at:at + 16], at), None)
                if ins is None or any(at - back in sources for back in (1, 2, 3)):
                    return
                fixups = [s for s in range(at, at + ins.size) if s in sources]
                far = ins.mnemonic in ("lcall", "ljmp") and fixups  # a relocated operand makes these plausible
                if weak and ((ins.mnemonic in IMPLAUSIBLE and not far) or code[at:at + 2] == b"\0\0"):
                    return
                if any(s + 4 > at + ins.size for s in fixups):
                    return
                found[at] = ins
                name = ins.mnemonic
                if name[0] == "j" or name == "call" or name.startswith("loop"):
                    operand = ins.operands[0]
                    if operand.type == X86_OP_IMM:
                        if not 0 <= operand.imm < len(code):
                            return
                        (calls if name == "call" else stack).append(operand.imm)
                    elif operand.type == X86_OP_MEM and fixups and fixups[0] in internal and (
                            operand.mem.index or operand.mem.base):
                        tables.append((internal[fixups[0]], name == "call"))
                    elif operand.type == X86_OP_MEM and keys is not None and ins.reg_name(operand.mem.base) == "edi":
                        tables.append((keys + 4 + operand.mem.disp, False))
                    if name == "jmp":
                        break
                if name == "mov" and ins.op_str.startswith("edi, ") and fixups and fixups[0] in internal:
                    keys = internal[fixups[0]]
                if "scas" in name and keys is not None:
                    self.data.add(keys)
                for source in fixups:
                    if source in internal and name[0] != "j" and name != "call":
                        memory = ins.disp_offset and source - at == ins.disp_offset
                        if name == "lea" and not (ins.operands[1].mem.base or ins.operands[1].mem.index):
                            memory = False  # takes the address, like an immediate
                        if memory:
                            self.data.add(internal[source])
                        else:
                            pointers.append(internal[source])
                if name.startswith("ret") or name in ("iretd", "iret", "hlt"):
                    break
                at += ins.size
        for at, ins in found.items():
            if any(x in found or self.owner[x] == self.START for x in range(at + 1, at + ins.size)):
                return
        for at, ins in found.items():
            self.owner[at] = self.START
            for x in range(at + 1, at + ins.size):
                self.owner[x] = self.INSIDE
        for table, functions in tables:
            if table not in self.tables:
                self.tables.add(table)
                # Some switches index from before the first entry.
                table = next((t for t in range(table, table + 17) if t in internal), table)
                # Tables of functions, unlike those of switches, may have empty entries.
                empty = 0
                while table in internal or (functions and empty < 16 and code[table:table + 4] == bytes(4)):
                    if table in internal:
                        self.queue.append(internal[table])
                        empty = 0
                    else:
                        empty += 1
                    table += 4
        self.pointers += pointers
        self.queue += calls

    def drain(self):
        while self.queue:
            seed = self.queue.pop()
            if seed not in self.done:
                self.done.add(seed)
                self.trace(seed, seed in self.weak)

    def is_text(self, at):
        end = self.image.code.find(b"\0", at, at + 400)
        return end - at >= 3 and all(32 <= c < 127 or c in (9, 10, 13) for c in self.image.code[at:end])

    def table_entries(self):
        """Targets of pointers in a row among the data, such as method tables."""
        found = []
        for source, target in self.image.internal.items():
            if (target not in self.done and target not in self.data and not self.owner[source]
                    and not self.is_text(target)
                    and any(x in self.image.internal and not self.owner[x] for x in (source - 4, source + 4))):
                found.append(target)
        return found

    def run(self):
        self.queue.append(self.image.entry)
        self.drain()
        from_data = [t for t, users in self.image.targets.items() if users - {0}]
        while True:
            seeds = [t for t in self.pointers + from_data
                     if t not in self.done and t not in self.data and not self.is_text(t)]
            self.pointers = []
            if not seeds:
                seeds = self.table_entries()
            if not seeds:
                break
            self.weak.update(seeds)
            for seed in seeds:
                self.queue.append(seed)
                self.drain()
        starts = {t for t in self.image.targets if self.owner[t] == self.START}
        return starts, set(self.image.targets) - starts


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    with open(sys.argv[1], "rb") as file:
        image = Image(file.read())
    tracer = Tracer(image)
    tracer.data.update(int(address, 16) - image.base for address in sys.argv[3:])
    for name, targets in zip(("fixup_interpret_as_code", "fixup_do_not_interpret_as_code"), tracer.run()):
        with open("%s/%s.sci" % (sys.argv[2], name), "w", newline="\n") as out:
            out.writelines("loc_%X\n" % (image.base + target) for target in sorted(targets))


if __name__ == "__main__":
    main()
