#!/usr/bin/env python3
"""Differential fuzzer for Machina.

Two campaigns, both seeded and deterministic:

1. Valid programs. A structured generator writes sealed numeric
   programs covering expressions, locals, branches, bounded loops,
   functions, recursion, arrays, float arrays, builders, records,
   maps, sets, string power, math, statistics, calculus,
   ownership clone/drop,
   contracts, and framebuffer drawing.
   Each program runs in the interpreter and as an emitted linux-x64
   binary on an x86_64 host; stdout and exit code must match exactly.
   Pack/unpack roundtrip output and explain (exit 0, no "unknown")
   are checked too. Clock, random, input, files, window, and audio
   are excluded from the generated core because they are
   nondeterministic or host dependent; crafted tests cover them.

2. Mutations. Sealed examples and generated programs are mutated at
   token level and byte level, in text form and packed form. Every
   command run must exit 0, 1, or 2 cleanly, never crash, never
   hang. Resealed mutations that pass the checker and use only
   console/graphics-framebuffer host operations are also run
   differentially, interpreter against linux-x64 native, in an
   isolated directory with no DISPLAY.

Run the big campaign with: make fuzz
Fast subset (what make test runs):
    python3 tests/fuzz.py --valid 60 --mutations 300

Shrink one failing program to a smaller one with the same
failure class (iteration 33):
    python3 tests/fuzz.py --shrink failing.machina
    python3 tests/fuzz.py --shrink failing.machina --shrink-mode run
"""
import argparse
import concurrent.futures
import os
import pathlib
import platform
import random
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
EXAMPLES = sorted((ROOT / "examples").glob("*.machina"))

# Entry local slots, one fixed type each.
ACC, I, J, TMP, FACC, B = 0, 1, 2, 3, 4, 5
S, S2, A, A2, FA, M, BD, FB, FB2 = 6, 7, 8, 9, 10, 11, 12, 13, 14
R, R2, R3, M2, R4 = 15, 16, 17, 18, 19
SET, SET2 = 20, 21
SA, SM, RES = 22, 23, 24
LOCALS = 25

WORDS = ["machina", "numbers", "car", "road", "speed", "light",
         "x", "hello world", "a b c", "engine", "turbo", ""]


class Builder:
    """Instruction list with label fixups for jumps."""

    def __init__(self):
        self.ins = []
        self.labels = {}
        self.fixups = []
        self.counter = 0

    def emit(self, *tokens):
        self.ins.append(list(tokens))

    def label(self):
        self.counter += 1
        return self.counter

    def place(self, label):
        self.labels[label] = len(self.ins)

    def jump(self, opcode, label):
        self.fixups.append((len(self.ins), label))
        self.ins.append([opcode, 0])

    def finish(self):
        for index, label in self.fixups:
            self.ins[index][1] = self.labels[label]
        return self.ins


def push_int(b, v):
    b.emit(101, 1 if v < 0 else 0, abs(v))


def push_float(b, mantissa, scale, sign=0):
    b.emit(102, sign, mantissa, scale)


def push_str(b, s):
    b.emit(104, len(s), *[ord(c) for c in s])


def load(b, slot):
    b.emit(401, slot)


def store(b, slot):
    b.emit(402, slot)


def newline(b):
    b.emit(705)


def print_int(b):
    b.emit(701)
    newline(b)


class Gen:
    def __init__(self, rng):
        self.rng = rng
        self.b = Builder()

    # ---------- expressions: each leaves one value ----------
    def int_expr(self, depth=0):
        rng, b = self.rng, self.b
        choices = ["lit", "lit", "acc", "i"]
        if depth < 3:
            choices += ["add", "sub", "mul", "div", "mod", "neg",
                        "call", "arrget", "strlen", "convert",
                        "absint", "minmaxint", "find", "parseint"]
        kind = rng.choice(choices)
        if kind == "lit":
            push_int(b, rng.choice([0, 1, -1, 2, 3, 7, 10, 42, -17,
                                    100, 999, -1000, 12345]))
        elif kind == "acc":
            load(b, ACC)
            push_int(b, 1000)
            b.emit(205)  # keep acc bounded in expressions
        elif kind == "i":
            load(b, I)
        elif kind in ("add", "sub", "mul"):
            self.int_expr(depth + 1)
            self.int_expr(depth + 1)
            b.emit({"add": 201, "sub": 202, "mul": 203}[kind])
            if kind == "mul":
                push_int(b, 10000)
                b.emit(205)
        elif kind in ("div", "mod"):
            self.int_expr(depth + 1)
            push_int(b, rng.choice([1, 2, 3, 7, -3, 11]))
            b.emit(204 if kind == "div" else 205)
        elif kind == "neg":
            self.int_expr(depth + 1)
            b.emit(206)
        elif kind == "call":
            self.int_expr(depth + 1)
            self.int_expr(depth + 1)
            b.emit(503, 2, 2)
        elif kind == "arrget":
            push_int(b, 4)
            b.emit(601)
            push_int(b, rng.randrange(4))
            push_int(b, rng.randrange(-50, 50))
            b.emit(603)
            push_int(b, rng.randrange(4))
            b.emit(602)  # array int
            b.emit(107); b.emit(105)  # swap, pop array, keep int
        elif kind == "strlen":
            push_str(b, rng.choice(WORDS))
            b.emit(605)  # string int
            b.emit(107); b.emit(105)
        elif kind == "convert":
            self.float_expr(depth + 1)
            b.emit(802)
        elif kind == "absint":
            self.int_expr(depth + 1)
            push_int(b, 100000)
            b.emit(205)
            b.emit(820)
        elif kind == "minmaxint":
            self.int_expr(depth + 1)
            self.int_expr(depth + 1)
            b.emit(rng.choice([822, 823]))
        elif kind == "find":
            push_str(b, rng.choice(WORDS) + " machina")
            push_str(b, rng.choice(WORDS + ["machina", "z", ""]))
            b.emit(651)  # string string index
            b.emit(107); b.emit(105)
            b.emit(107); b.emit(105)
        elif kind == "parseint":
            push_str(b, rng.choice(
                ["42", "-7", "+100", "12x", "", "9999999999999999999"]))
            b.emit(657)  # string value ok
            b.emit(105)  # pop ok
            b.emit(107); b.emit(105)  # pop string, keep value

    def float_expr(self, depth=0):
        rng, b = self.rng, self.b
        choices = ["lit", "lit", "facc"]
        if depth < 3:
            choices += ["add", "sub", "mul", "div", "neg", "call",
                        "fromint", "math1", "math2", "parsefloat"]
        kind = rng.choice(choices)
        if kind == "lit":
            push_float(b, rng.choice([0, 1, 15, 25, 314, 1000, 7,
                                      123456, 5]),
                       rng.choice([0, 1, 2, 3]),
                       rng.choice([0, 0, 1]))
        elif kind == "facc":
            load(b, FACC)
        elif kind in ("add", "sub", "mul", "div"):
            self.float_expr(depth + 1)
            self.float_expr(depth + 1)
            b.emit({"add": 201, "sub": 202, "mul": 203, "div": 204}[kind])
        elif kind == "neg":
            self.float_expr(depth + 1)
            b.emit(206)
        elif kind == "call":
            self.float_expr(depth + 1)
            self.float_expr(depth + 1)
            b.emit(503, 3, 2)
        elif kind == "fromint":
            self.int_expr(depth + 1)
            b.emit(801)
        elif kind == "math1":
            # Bounded input so sin, cos, exp, log, sqrt stay in
            # their stated accurate domains and finite.
            push_float(b, rng.randrange(0, 2000), 2,
                       rng.choice([0, 1]))
            b.emit(rng.choice([821, 826, 827, 828, 829, 831,
                               832, 834]))
        elif kind == "math2":
            push_float(b, rng.randrange(1, 500), 2)
            push_float(b, rng.randrange(0, 300), 2,
                       rng.choice([0, 1]))
            b.emit(rng.choice([824, 825, 833, 836]))
        elif kind == "parsefloat":
            push_str(b, rng.choice(
                ["2.5", "-0.75e2", ".5", "inf", "nan", "1e999",
                 "3x", "0.125"]))
            b.emit(658)  # string value ok
            b.emit(105)
            b.emit(107); b.emit(105)

    def bool_expr(self, depth=0):
        rng, b = self.rng, self.b
        choices = ["lit", "icmp", "fcmp", "eq", "seq", "affix",
                   "sethas"]
        if depth < 2:
            choices += ["and", "or", "not"]
        kind = rng.choice(choices)
        if kind == "lit":
            b.emit(103, rng.randrange(2))
        elif kind == "icmp":
            self.int_expr(depth + 1)
            self.int_expr(depth + 1)
            b.emit(rng.choice([301, 302, 303, 304, 305, 306]))
        elif kind == "fcmp":
            self.float_expr(depth + 1)
            self.float_expr(depth + 1)
            b.emit(rng.choice([301, 302, 303, 304, 305, 306]))
        elif kind == "eq":
            self.int_expr(depth + 1)
            b.emit(106); b.emit(301)
        elif kind == "seq":
            push_str(b, rng.choice(WORDS))
            push_str(b, rng.choice(WORDS))
            b.emit(rng.choice([301, 302]))
        elif kind == "affix":
            push_str(b, rng.choice(WORDS) + " machina")
            push_str(b, rng.choice(WORDS + ["machina", ""]))
            b.emit(rng.choice([652, 653]))
            b.emit(107); b.emit(105)
            b.emit(107); b.emit(105)
        elif kind == "sethas":
            push_int(b, rng.choice([0, 4]))
            b.emit(670)
            push_int(b, rng.randrange(-5, 20))
            b.emit(671)  # set inserted
            b.emit(105)
            push_int(b, rng.randrange(-5, 20))
            b.emit(673)  # set has
            b.emit(107); b.emit(105)
        elif kind in ("and", "or"):
            self.bool_expr(depth + 1)
            self.bool_expr(depth + 1)
            b.emit(307 if kind == "and" else 308)
        elif kind == "not":
            self.bool_expr(depth + 1)
            b.emit(309)

    def string_expr(self, depth=0):
        rng, b = self.rng, self.b
        choices = ["lit", "lit", "int2str"]
        if depth < 2:
            choices += ["concat", "pushcp", "call", "slice",
                        "trimcase", "repeat", "replace",
                        "float2str"]
        kind = rng.choice(choices)
        if kind == "lit":
            s = rng.choice(WORDS)
            if rng.random() < 0.1:
                s += chr(rng.choice([0xE9, 0x20AC, 0x1F600, 0x928]))
            push_str(b, s)
        elif kind == "int2str":
            self.int_expr(depth + 1)
            b.emit(609)
        elif kind == "concat":
            self.string_expr(depth + 1)
            self.string_expr(depth + 1)
            b.emit(607)
        elif kind == "pushcp":
            self.string_expr(depth + 1)
            push_int(b, rng.choice([33, 63, 97, 0xE9]))
            b.emit(608)
        elif kind == "call":
            self.string_expr(depth + 1)
            b.emit(503, 4, 1)
        elif kind == "slice":
            self.string_expr(depth + 1)
            push_int(b, rng.randrange(-3, 8))
            push_int(b, rng.randrange(-3, 12))
            b.emit(650)  # string slice
            b.emit(107); b.emit(105)
        elif kind == "trimcase":
            push_str(b, "  " + rng.choice(WORDS) + " \t")
            b.emit(rng.choice([654, 655, 656]))
            b.emit(107); b.emit(105)
        elif kind == "repeat":
            push_str(b, rng.choice(["ab", "x", "machina ", ""]))
            push_int(b, rng.randrange(0, 5))
            b.emit(660)  # string repeated
            b.emit(107); b.emit(105)
        elif kind == "replace":
            push_str(b, rng.choice(WORDS) + " a a")
            push_str(b, rng.choice(["a", "machina", "", "z"]))
            push_str(b, rng.choice(["b", "M", ""]))
            b.emit(661)  # s old new result
            b.emit(107); b.emit(105)
            b.emit(107); b.emit(105)
            b.emit(107); b.emit(105)
        elif kind == "float2str":
            self.float_expr(depth + 1)
            b.emit(659)

    # ---------- statements: stack empty before and after ----------
    def stmt(self, depth=0):
        rng = self.rng
        choices = ["acc", "facc", "bool", "string", "array", "farray",
                   "map", "builder", "record", "gfx", "contract",
                   "recurse", "set", "power", "stats", "calculus",
                   "json", "date", "data"]
        if depth < 2:
            choices += ["branch", "loop"]
        kind = rng.choice(choices)
        getattr(self, "stmt_" + kind)(depth)

    def stmt_acc(self, depth):
        b = self.b
        load(b, ACC)
        self.int_expr()
        b.emit(self.rng.choice([201, 202]))
        push_int(b, 100000)
        b.emit(205)
        store(b, ACC)
        load(b, ACC)
        print_int(b)

    def stmt_facc(self, depth):
        b = self.b
        self.float_expr()
        store(b, FACC)
        load(b, FACC)
        b.emit(702)
        newline(b)

    def stmt_bool(self, depth):
        b = self.b
        self.bool_expr()
        store(b, B)
        load(b, B)
        b.emit(703)
        newline(b)

    def stmt_string(self, depth):
        rng, b = self.rng, self.b
        self.string_expr()
        store(b, S)
        load(b, S)
        b.emit(108)  # clone: s s
        store(b, S2)
        store(b, S)
        load(b, S)
        b.emit(704); b.emit(105)  # print, pop
        newline(b)
        load(b, S2)
        push_str(b, rng.choice(["!", "?", "-end"]))
        b.emit(607)
        store(b, S2)
        load(b, S2)
        b.emit(605)  # s2 len
        print_int(b)  # consumes len, s2 stays
        b.emit(105)  # pop s2

    def stmt_array(self, depth):
        rng, b = self.rng, self.b
        n = rng.randrange(0, 9)
        push_int(b, n)
        b.emit(601)
        store(b, A)
        # fill with a bounded loop
        push_int(b, 0)
        store(b, TMP)
        top, end = b.label(), b.label()
        b.place(top)
        load(b, TMP)
        push_int(b, n)
        b.emit(303)
        b.jump(502, end)
        load(b, A)
        load(b, TMP)
        self.int_expr()
        b.emit(603)
        store(b, A)
        load(b, TMP)
        push_int(b, 1)
        b.emit(201)
        store(b, TMP)
        b.jump(501, top)
        b.place(end)
        for _ in range(rng.randrange(0, 4)):
            load(b, A)
            self.int_expr()
            b.emit(615)
            store(b, A)
        if rng.random() < 0.7:
            load(b, A)
            b.emit(617)  # sort
            store(b, A)
        load(b, A)
        b.emit(108)
        store(b, A2)
        store(b, A)
        load(b, A2)
        self.int_expr()
        b.emit(615)
        store(b, A2)
        for slot in (A, A2):
            load(b, slot)
            b.emit(604)  # slot len
            print_int(b)
            store(b, slot)
        load(b, A)
        b.emit(616)  # a val ok
        b.emit(703)  # print ok
        newline(b)
        print_int(b)  # print val, a stays
        store(b, A)
        b.emit(404, A2)
        b.emit(404, A)

    def stmt_farray(self, depth):
        rng, b = self.rng, self.b
        n = rng.randrange(0, 7)
        push_int(b, n)
        b.emit(640)
        store(b, FA)
        for idx in range(n):
            load(b, FA)
            push_int(b, idx)
            self.float_expr()
            b.emit(642)
            store(b, FA)
        for _ in range(rng.randrange(0, 3)):
            load(b, FA)
            self.float_expr()
            b.emit(644)
            store(b, FA)
        load(b, FA)
        b.emit(643)
        print_int(b)
        store(b, FA)
        load(b, FA)
        b.emit(645)  # fa val ok
        b.emit(703)
        newline(b)
        b.emit(702)  # print val, fa stays
        newline(b)
        store(b, FA)
        b.emit(404, FA)

    def stmt_map(self, depth):
        rng, b = self.rng, self.b
        push_int(b, rng.choice([0, 4, 16]))
        b.emit(630)
        store(b, M)
        keys = [rng.choice(WORDS) or "k" for _ in range(rng.randrange(1, 6))]
        for key in keys:
            load(b, M)
            push_str(b, key)
            self.int_expr()
            b.emit(631)  # m key replaced
            b.emit(703)
            newline(b)
            b.emit(105)  # pop key, m stays
            store(b, M)
        load(b, M)
        b.emit(108)
        store(b, M2)
        store(b, M)
        for key in keys + ["absent-key"]:
            load(b, M)
            push_str(b, key)
            b.emit(632)  # m key val ok
            b.emit(703)
            newline(b)
            print_int(b)
            b.emit(105)
            store(b, M)
        if keys:
            load(b, M)
            push_str(b, keys[0])
            b.emit(633)  # m key removed
            b.emit(703)
            newline(b)
            b.emit(105)
            store(b, M)
        for slot in (M, M2):
            load(b, slot)
            b.emit(634)
            print_int(b)
            store(b, slot)
        b.emit(404, M2)
        b.emit(404, M)

    def stmt_builder(self, depth):
        rng, b = self.rng, self.b
        push_int(b, rng.choice([0, 8, 64]))
        b.emit(610)
        store(b, BD)
        for _ in range(rng.randrange(1, 5)):
            load(b, BD)
            kind = rng.choice(["str", "int", "cp"])
            if kind == "str":
                self.string_expr()
                b.emit(611)  # bd string
                b.emit(105)
            elif kind == "int":
                self.int_expr()
                b.emit(612)
            else:
                push_int(b, rng.choice([33, 97, 0xE9]))
                b.emit(613)
            store(b, BD)
        load(b, BD)
        b.emit(614)  # finish -> string
        store(b, S)
        load(b, S)
        b.emit(704); b.emit(105)
        newline(b)

    def make_record1(self):
        b = self.b
        self.int_expr()
        self.string_expr()
        push_int(b, 3)
        b.emit(601)
        push_int(b, self.rng.randrange(-9, 10))
        b.emit(615)
        b.emit(620, 1)

    def stmt_record(self, depth):
        rng, b = self.rng, self.b
        self.make_record1()
        store(b, R)
        load(b, R)
        b.emit(621, 0)  # r int
        print_int(b)
        store(b, R)
        load(b, R)
        self.int_expr()
        b.emit(622, 0)
        store(b, R)
        load(b, R)
        self.string_expr()
        b.emit(622, 1)  # replace owned field, old dropped
        store(b, R)
        load(b, R)
        b.emit(108)
        store(b, R3)
        store(b, R)
        load(b, R3)
        push_int(b, rng.randrange(-100, 100))
        b.emit(622, 0)
        store(b, R3)
        for slot in (R, R3):
            load(b, slot)
            b.emit(621, 0)
            print_int(b)
            store(b, slot)
        b.emit(404, R3)
        # nested record shape 2: record1, float, bool
        self.make_record1()
        self.float_expr()
        self.bool_expr()
        b.emit(620, 2)
        store(b, R2)
        load(b, R2)
        b.emit(621, 1)  # r2 float
        b.emit(702)
        newline(b)
        store(b, R2)
        load(b, R2)
        b.emit(108)  # clone nested, split the clone
        b.emit(623)  # r2 rec1 float bool
        b.emit(703)
        newline(b)
        b.emit(702)
        newline(b)
        b.emit(623)  # r2 int string array
        b.emit(105); b.emit(105)  # pop array, string
        print_int(b)  # r2 stays below
        store(b, R2)
        # shape 3: map, framebuffer, builder, split and drop all
        push_int(b, 8)
        push_int(b, 6)
        b.emit(901)  # fb ok
        b.emit(703)
        newline(b)
        store(b, FB)
        push_int(b, 4)
        b.emit(630)  # map
        load(b, FB)
        push_int(b, 16)
        b.emit(610)  # builder
        b.emit(620, 3)
        store(b, R4)
        load(b, R4)
        b.emit(623)  # map fb builder
        b.emit(105); b.emit(105); b.emit(105)
        # split the originals
        load(b, R2)
        b.emit(623)
        b.emit(703)
        newline(b)
        b.emit(702)
        newline(b)
        b.emit(623)
        b.emit(105)  # pop array
        b.emit(704); b.emit(105)  # print string, pop
        newline(b)
        print_int(b)
        load(b, R)
        b.emit(623)
        b.emit(105)
        b.emit(704); b.emit(105)
        newline(b)
        print_int(b)

    def stmt_gfx(self, depth):
        rng, b = self.rng, self.b
        w, h = rng.randrange(4, 33), rng.randrange(4, 25)
        push_int(b, w)
        push_int(b, h)
        b.emit(901)
        b.emit(703)
        newline(b)
        store(b, FB)

        def color():
            push_int(b, rng.randrange(0, 0x1000000))

        def coord(limit):
            push_int(b, rng.randrange(-6, limit + 7))

        load(b, FB)
        color()
        b.emit(902)
        store(b, FB)
        for _ in range(rng.randrange(1, 6)):
            load(b, FB)
            kind = rng.choice(["set", "rect", "line", "disc"])
            if kind == "set":
                coord(w); coord(h); color(); b.emit(903)
            elif kind == "rect":
                coord(w); coord(h)
                push_int(b, rng.randrange(-2, w))
                push_int(b, rng.randrange(-2, h))
                color(); b.emit(904)
            elif kind == "line":
                coord(w); coord(h); coord(w); coord(h); color()
                b.emit(905)
            else:
                coord(w); coord(h)
                push_int(b, rng.randrange(-1, 12))
                color(); b.emit(906)
            store(b, FB)
        for _ in range(3):
            load(b, FB)
            coord(w); coord(h)
            b.emit(907)  # fb color
            print_int(b)
            store(b, FB)
        load(b, FB)
        b.emit(908)
        print_int(b)
        store(b, FB)
        load(b, FB)
        b.emit(909)
        print_int(b)
        store(b, FB)
        load(b, FB)
        b.emit(108)
        store(b, FB2)
        store(b, FB)
        load(b, FB)
        load(b, FB2)
        coord(w); coord(h)
        b.emit(911)  # fb fb2
        store(b, FB2)
        store(b, FB)
        load(b, FB)
        push_int(b, rng.randrange(w))
        push_int(b, rng.randrange(h))
        b.emit(907)
        print_int(b)
        store(b, FB)
        b.emit(404, FB2)
        b.emit(404, FB)

    def stmt_contract(self, depth):
        rng, b = self.rng, self.b
        load(b, ACC)
        load(b, ACC)
        b.emit(301)
        b.emit(rng.choice([810, 811, 812]))
        self.int_expr()
        b.emit(813, 1, 1000000, 0, 1000000)  # refine wide range
        print_int(b)
        self.int_expr()
        b.emit(814, 1, 10, 0, 10)  # int bool
        b.emit(703)
        newline(b)
        print_int(b)

    def stmt_recurse(self, depth):
        b = self.b
        push_int(b, self.rng.randrange(0, 60))
        b.emit(503, 5, 1)
        print_int(b)
        # owned value moved into a call, dropped by the callee
        push_int(b, 5)
        b.emit(601)
        b.emit(503, 6, 1)

    def stmt_set(self, depth):
        rng, b = self.rng, self.b
        push_int(b, rng.choice([0, 4, 16]))
        b.emit(670)
        store(b, SET)
        values = [rng.randrange(-20, 60)
                  for _ in range(rng.randrange(1, 12))]
        for value in values:
            load(b, SET)
            push_int(b, value)
            b.emit(671)  # set inserted
            b.emit(703)
            newline(b)
            store(b, SET)
        load(b, SET)
        b.emit(108)
        store(b, SET2)
        store(b, SET)
        for value in values[:3] + [999999]:
            load(b, SET)
            push_int(b, value)
            b.emit(673)
            b.emit(703)
            newline(b)
            store(b, SET)
        if values:
            load(b, SET)
            push_int(b, values[0])
            b.emit(672)
            b.emit(703)
            newline(b)
            store(b, SET)
        for slot in (SET, SET2):
            load(b, slot)
            b.emit(674)
            print_int(b)
            store(b, slot)
        load(b, SET)
        b.emit(675)
        b.emit(674)
        print_int(b)
        store(b, SET)
        b.emit(404, SET2)
        b.emit(404, SET)
        # Set nested in a record shape 4, split and dropped.
        push_int(b, 0)
        b.emit(670)
        push_int(b, rng.randrange(-9, 10))
        b.emit(671)
        b.emit(105)
        self.int_expr()
        b.emit(620, 4)  # record set int
        b.emit(623)  # set int
        print_int(b)
        b.emit(674)
        print_int(b)
        b.emit(105)

    def stmt_power(self, depth):
        rng, b = self.rng, self.b
        # String power with owners stored back, math printed.
        self.string_expr()
        store(b, S)
        load(b, S)
        push_int(b, rng.randrange(-2, 6))
        push_int(b, rng.randrange(0, 14))
        b.emit(650)  # s slice
        b.emit(704); b.emit(105)
        newline(b)
        store(b, S)
        load(b, S)
        push_str(b, rng.choice(WORDS + ["a", ""]))
        b.emit(651)  # s needle index
        print_int(b)
        b.emit(105)
        store(b, S)
        load(b, S)
        b.emit(rng.choice([654, 655, 656]))
        b.emit(704); b.emit(105)
        newline(b)
        store(b, S)
        b.emit(404, S)
        push_float(b, rng.randrange(0, 1000), 2,
                   rng.choice([0, 1]))
        b.emit(rng.choice([821, 826, 827, 828, 829, 830, 831,
                           832, 834, 835]))
        b.emit(702)
        newline(b)
        push_float(b, rng.randrange(1, 400), 2)
        push_float(b, rng.randrange(0, 200), 2)
        b.emit(rng.choice([824, 825, 833, 836]))
        b.emit(702)
        newline(b)


    def stmt_stats(self, depth):
        rng, b = self.rng, self.b
        # Float statistics on a bounded literal array, with an
        # occasional NaN or infinity element. The owner stays
        # on the stack below each result and ok flag.
        n = rng.randrange(0, 7)
        push_int(b, 0)
        b.emit(640)
        for _ in range(n):
            kind = rng.random()
            if kind < 0.08:
                push_float(b, 0, 0)
                push_float(b, 0, 0)
                b.emit(204)  # NaN
            elif kind < 0.14:
                push_float(b, 1, 0)
                push_float(b, 0, 0)
                b.emit(204)  # infinity
            else:
                push_float(b, rng.randrange(0, 1000), 2,
                           rng.choice([0, 1]))
            b.emit(644)
        for _ in range(rng.randrange(1, 4)):
            op = rng.choice(list(range(840, 852)))
            if op == 850:
                push_float(b, rng.choice([0, 25, 50, 75, 100,
                                          101]), 0,
                           rng.choice([0, 0, 1]))
            b.emit(op)
            b.emit(703); newline(b)
            b.emit(702); newline(b)
        if rng.random() < 0.5:
            m = rng.choice([n, rng.randrange(0, 7)])
            push_int(b, 0)
            b.emit(640)
            for _ in range(m):
                push_float(b, rng.randrange(0, 1000), 2,
                           rng.choice([0, 1]))
                b.emit(644)
            op = rng.choice([852, 853])
            b.emit(op)
            b.emit(703); newline(b)
            b.emit(702); newline(b)
            if op == 853:
                b.emit(702); newline(b)
            b.emit(105)
        b.emit(105)
        # Int statistics.
        push_int(b, 0)
        b.emit(601)
        for _ in range(rng.randrange(0, 7)):
            push_int(b, rng.choice([0, 1, -1, 7, -17, 100,
                                    9223372036854775807]))
            b.emit(615)
        for _ in range(rng.randrange(1, 3)):
            op = rng.choice(list(range(854, 859)))
            b.emit(op)
            b.emit(703); newline(b)
            if op == 855:
                b.emit(702); newline(b)
            else:
                print_int(b)
        b.emit(105)

    def stmt_data(self, depth):
        rng, b = self.rng, self.b
        # Split, count pieces, join back with another delimiter.
        text = rng.choice(["a,b,c", "x,", "", "one two three",
                           "machina", ",,"])
        delim = rng.choice([",", " ", ""])
        push_str(b, text)
        push_str(b, delim)
        b.emit(696)  # split: text delim parts
        store(b, SA)
        b.emit(105); b.emit(105)
        load(b, SA)
        b.emit(695)  # len
        print_int(b)
        store(b, SA)
        load(b, SA)
        push_str(b, rng.choice(["-", "|", ""]))
        b.emit(697)  # join
        b.emit(704); newline(b)
        b.emit(105); b.emit(105)
        store(b, SA)
        b.emit(404, SA)
        # String map put, get, remove, get absent.
        push_int(b, 16)
        b.emit(680)
        store(b, SM)
        key = rng.choice(WORDS)
        load(b, SM)
        push_str(b, key)
        push_str(b, rng.choice(WORDS))
        b.emit(681)  # put
        b.emit(703); newline(b)
        b.emit(105)
        store(b, SM)
        load(b, SM)
        push_str(b, key)
        b.emit(682)  # get
        b.emit(703); newline(b)
        b.emit(704); newline(b)
        b.emit(105); b.emit(105)
        store(b, SM)
        load(b, SM)
        push_str(b, key)
        b.emit(683)  # remove
        b.emit(703); newline(b)
        b.emit(105)
        store(b, SM)
        b.emit(404, SM)
        # Result ok and error paths.
        if rng.random() < 0.5:
            push_int(b, rng.randrange(-100, 100))
            b.emit(662)  # ok
        else:
            push_str(b, rng.choice(WORDS))
            b.emit(663, 1)  # err of int
        store(b, RES)
        load(b, RES)
        b.emit(664)  # is ok
        b.emit(703); newline(b)
        push_int(b, 7)
        b.emit(667)  # value or
        print_int(b)

    def stmt_json(self, depth):
        rng, b = self.rng, self.b
        docs = [
            '{"a":1,"b":"x","c":true,"d":[1,2,3]}',
            '{"a":1,"a":2}', '[10,"two",false,{"k":9}]',
            '"plain"', '42', '{"deep":{"x":[true,null]}}',
            '{"emoji":"\\ud83d\\ude00"}',
        ]
        doc = rng.choice(docs)
        # Hostile mutation: flip or drop one character.
        if rng.random() < 0.5 and doc:
            chars = list(doc)
            i = rng.randrange(len(chars))
            if rng.random() < 0.5:
                chars[i] = rng.choice('{}[],:"012ab\\ ')
            else:
                del chars[i]
            doc = "".join(chars)
        kind = rng.choice(["valid", "get_string", "get_number",
                           "get_bool", "get_raw", "array_len",
                           "array_get", "escape"])
        if kind == "valid":
            push_str(b, doc)
            b.emit(726)
            b.emit(703); newline(b)
            b.emit(105)
        elif kind in ("get_string", "get_number", "get_bool",
                      "get_raw"):
            push_str(b, doc)
            push_str(b, rng.choice(["a", "b", "c", "d", "deep",
                                    "emoji", "missing"]))
            b.emit({"get_string": 727, "get_number": 728,
                    "get_bool": 729, "get_raw": 730}[kind])
            b.emit(703); newline(b)
            if kind == "get_number":
                b.emit(702); newline(b)
            elif kind == "get_bool":
                b.emit(703); newline(b)
            else:
                b.emit(704); newline(b)
                b.emit(105)
            b.emit(105); b.emit(105)
        elif kind == "array_len":
            push_str(b, doc)
            b.emit(731)
            b.emit(703); newline(b)
            print_int(b)
            b.emit(105)
        elif kind == "array_get":
            push_str(b, doc)
            push_int(b, rng.randrange(-1, 5))
            op = rng.choice([732, 733, 734])
            b.emit(op)
            b.emit(703); newline(b)
            if op == 733:
                b.emit(702); newline(b)
            else:
                b.emit(704); newline(b)
                b.emit(105)
            b.emit(105)
        else:
            push_str(b, rng.choice(["plain", 'a"b', "back\\slash",
                                    "tab\there"]))
            b.emit(735)
            b.emit(704); newline(b)
            b.emit(105); b.emit(105)

    def stmt_date(self, depth):
        rng, b = self.rng, self.b
        kind = rng.choice(["format", "parse", "weekday",
                           "between"])
        if kind == "format":
            push_int(b, rng.choice([
                0, 86400000, -86400000, 1767225600000,
                rng.randrange(-62167219200000, 253402300800000)]))
            b.emit(736)
            b.emit(703); newline(b)
            b.emit(704); newline(b)
            b.emit(105)
        elif kind == "parse":
            push_str(b, rng.choice([
                "1970-01-01", "2024-02-29T12:00:00Z",
                "2023-02-29", "9999-12-31T23:59:59.999Z",
                "0000-01-01", "bad", "2026-13-40"]))
            b.emit(737)
            b.emit(703); newline(b)
            print_int(b)
            b.emit(105)
        elif kind == "weekday":
            push_int(b, rng.randrange(-10**12, 10**12))
            b.emit(738)
            print_int(b)
        else:
            push_int(b, rng.randrange(-10**10, 10**10))
            push_int(b, rng.randrange(-10**10, 10**10))
            b.emit(739)
            print_int(b)

    def stmt_calculus(self, depth):
        rng, b = self.rng, self.b
        # Safe callees: function 7 is sin, function 8 is
        # x squared plus y squared. Bounded inputs and steps.
        kind = rng.choice(["derivative", "integral", "root",
                           "minimize", "partial", "gradient"])
        if kind == "derivative":
            push_float(b, rng.randrange(0, 400), 2,
                       rng.choice([0, 1]))
            b.emit(860, 7)
            b.emit(702); newline(b)
        elif kind == "integral":
            push_float(b, rng.randrange(0, 200), 2,
                       rng.choice([0, 1]))
            push_float(b, rng.randrange(0, 400), 2,
                       rng.choice([0, 1]))
            push_int(b, rng.choice([0, 2, 3, 10, 100]))
            b.emit(863, 7)
            b.emit(703); newline(b)
            b.emit(702); newline(b)
        elif kind in ("root", "minimize"):
            push_float(b, rng.randrange(0, 200), 2,
                       rng.choice([0, 1]))
            push_float(b, rng.randrange(0, 400), 2,
                       rng.choice([0, 1]))
            b.emit(864 if kind == "root" else 865, 7)
            b.emit(703); newline(b)
            b.emit(702); newline(b)
        else:
            push_int(b, 0)
            b.emit(640)
            for _ in range(2):
                push_float(b, rng.randrange(0, 400), 2,
                           rng.choice([0, 1]))
                b.emit(644)
            if kind == "partial":
                push_int(b, rng.choice([-1, 0, 1, 2]))
                b.emit(861, 8)
                b.emit(703); newline(b)
                b.emit(702); newline(b)
            else:
                b.emit(862, 8)
                b.emit(703); newline(b)
                push_int(b, 0)
                b.emit(641)
                b.emit(702); newline(b)
                push_int(b, 1)
                b.emit(641)
                b.emit(702); newline(b)
                b.emit(105)
            b.emit(105)

    def stmt_branch(self, depth):
        b = self.b
        self.bool_expr()
        els, end = b.label(), b.label()
        b.jump(502, els)
        for _ in range(self.rng.randrange(1, 3)):
            self.stmt(depth + 1)
        b.jump(501, end)
        b.place(els)
        for _ in range(self.rng.randrange(1, 3)):
            self.stmt(depth + 1)
        b.place(end)

    def stmt_loop(self, depth):
        rng, b = self.rng, self.b
        slot = I if depth == 0 else J
        n = rng.randrange(0, 12)
        push_int(b, 0)
        store(b, slot)
        top, end = b.label(), b.label()
        b.place(top)
        load(b, slot)
        push_int(b, n)
        b.emit(303)
        b.jump(502, end)
        for _ in range(rng.randrange(1, 3)):
            self.stmt(depth + 1)
        load(b, slot)
        push_int(b, 1)
        b.emit(201)
        store(b, slot)
        b.jump(501, top)
        b.place(end)


def helper_functions():
    """Functions 2..6. Returns list of (id, params, locals, ret,
    effects, instructions)."""
    funcs = []
    # 2: int fn(int, int), contracts and refine
    b = Builder()
    load(b, 0)
    push_int(b, -1000000)
    b.emit(305); b.emit(811)  # require a > -1000000
    load(b, 0)
    push_int(b, 3)
    b.emit(203)
    load(b, 1)
    b.emit(201)
    push_int(b, 997)
    b.emit(205)
    store(b, 2)
    load(b, 2)
    push_int(b, 1000)
    b.emit(303); b.emit(812)  # ensure tmp < 1000
    load(b, 2)
    b.emit(813, 1, 1000, 0, 1000)
    b.emit(504)
    funcs.append((2, [1, 1], 1, 1, 0, b.finish()))
    # 3: float fn(float, float)
    b = Builder()
    load(b, 0)
    load(b, 1)
    b.emit(203)
    load(b, 0)
    push_float(b, 25, 1)
    b.emit(204)
    b.emit(201)
    b.emit(504)
    funcs.append((3, [2, 2], 0, 2, 0, b.finish()))
    # 4: string fn(string) -> string, clone then drop the copy
    b = Builder()
    load(b, 0)
    push_str(b, "!")
    b.emit(607)
    b.emit(108)  # s s
    push_str(b, "?")
    b.emit(607)  # s s?
    b.emit(105)  # pop s?
    b.emit(504)
    funcs.append((4, [4], 0, 4, 0, b.finish()))
    # 5: recursive sum, bounded by caller
    b = Builder()
    load(b, 0)
    push_int(b, 0)
    b.emit(304)  # a <= 0
    els = b.label()
    b.jump(502, els)
    push_int(b, 0)
    b.emit(504)
    b.place(els)
    load(b, 0)
    load(b, 0)
    push_int(b, 1)
    b.emit(202)
    b.emit(503, 5, 1)
    b.emit(201)
    b.emit(504)
    funcs.append((5, [1], 0, 1, 0, b.finish()))
    # 6: void fn(array), prints length, drops the array
    b = Builder()
    load(b, 0)
    b.emit(604)
    print_int(b)
    b.emit(105)
    b.emit(504)
    funcs.append((6, [5], 0, 0, 1, b.finish()))
    # 7: float fn(float), sine, the calculus callee
    b = Builder()
    load(b, 0)
    b.emit(831)
    b.emit(504)
    funcs.append((7, [2], 1, 2, 0, b.finish()))
    # 8: float fn(farray), x squared plus y squared. Callers
    # always pass a point of length 2, clones included.
    b = Builder()
    load(b, 0)
    push_int(b, 0)
    b.emit(641)
    store(b, 1)
    push_int(b, 1)
    b.emit(641)
    store(b, 2)
    b.emit(105)
    load(b, 1)
    load(b, 1)
    b.emit(203)
    load(b, 2)
    load(b, 2)
    b.emit(203)
    b.emit(201)
    b.emit(504)
    funcs.append((8, [9], 3, 2, 0, b.finish()))
    return funcs


def gen_program(seed):
    rng = random.Random(seed)
    gen = Gen(rng)
    b = gen.b
    push_int(b, rng.randrange(-100, 100))
    store(b, ACC)
    push_int(b, 0)
    store(b, I)
    push_int(b, 0)
    store(b, J)
    push_int(b, 0)
    store(b, TMP)
    push_float(b, rng.randrange(0, 1000), 2, rng.choice([0, 1]))
    store(b, FACC)
    b.emit(103, rng.randrange(2))
    store(b, B)
    for _ in range(rng.randrange(6, 20)):
        gen.stmt()
    if rng.random() < 0.08:
        # Trap tail: both backends must trap with the same exit code
        # after identical stdout.
        kind = rng.choice(["divzero", "overflow", "oob", "refine",
                           "assert", "repeat", "setcap", "absmin"])
        if kind == "divzero":
            load(b, ACC)
            push_int(b, 0)
            push_int(b, 0)
            b.emit(503, 2, 2)  # zero, unknown to checker
            b.emit(204)
            print_int(b)
        elif kind == "overflow":
            push_int(b, 9223372036854775807)
            push_int(b, 1)
            b.emit(201)
            print_int(b)
        elif kind == "oob":
            push_int(b, 2)
            b.emit(601)
            push_int(b, 5)
            b.emit(602)
            print_int(b)
            b.emit(105)
        elif kind == "refine":
            push_int(b, 50)
            push_int(b, 0)
            b.emit(503, 2, 2)  # unknown to checker, 150 at run time
            b.emit(813, 0, 0, 0, 10)
            print_int(b)
        elif kind == "repeat":
            push_str(b, "abcd")
            push_int(b, 30000000)
            load(b, ACC)
            b.emit(820)
            b.emit(201)
            b.emit(660)
            b.emit(105); b.emit(105)
        elif kind == "setcap":
            push_int(b, 100000001)
            load(b, ACC)
            b.emit(820)
            b.emit(201)
            b.emit(670)
            b.emit(105)
        elif kind == "absmin":
            push_str(b, "-9223372036854775808")
            b.emit(657)  # string value ok
            b.emit(105)
            b.emit(107); b.emit(105)
            b.emit(820)
            print_int(b)
        else:
            load(b, ACC)
            push_int(b, 1000001)
            b.emit(303); b.emit(810)
    b.emit(505)
    entry = (1, [], LOCALS, 0, 33, b.finish())
    funcs = [entry] + helper_functions()
    shapes = [(1, [1, 4, 5]), (2, [101, 2, 3]), (3, [8, 10, 6]),
              (4, [13, 1])]
    lines = [f"1001 3 1 {len(funcs)} {len(shapes)} 0 0 0 0", ""]
    for shape_id, fields in shapes:
        lines.append(" ".join(map(str, [3001, shape_id, len(fields)]
                                      + fields)))
    for fid, params, locals_, ret, effects, ins in funcs:
        header = [2001, fid, len(params)] + params + \
            [locals_, ret, effects, len(ins)]
        lines.append(" ".join(map(str, header)))
        lines += ["  " + " ".join(map(str, i)) for i in ins]
        lines.append("2999")
    return "\n".join(lines) + "\n"


# ---------- running ----------
def run_cmd(argv, timeout=5, cwd=None, env=None):
    try:
        r = subprocess.run(argv, capture_output=True, timeout=timeout,
                           cwd=cwd, env=env)
        return r.returncode, r.stdout, r.stderr
    except subprocess.TimeoutExpired:
        return None, b"", b"timeout"


def clean_exit(rc):
    return rc in (0, 1, 2)


def save_failure(fail_dir, name, data, note):
    if not fail_dir:
        return note
    fail_dir = pathlib.Path(fail_dir)
    fail_dir.mkdir(parents=True, exist_ok=True)
    path = fail_dir / name
    if isinstance(data, bytes):
        path.write_bytes(data)
    else:
        path.write_text(data)
    (fail_dir / (name + ".note")).write_text(note + "\n")
    return f"{note} (saved {path})"


def valid_one(task):
    seed, bin_path, fail_dir = task
    counts = {"valid": 0, "differential": 0, "pack": 0, "explain": 0}
    text = gen_program(seed)
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        prog = td / "prog.machina"
        prog.write_text(text)
        rc, _, err = run_cmd([bin_path, "seal", str(prog)])
        if rc != 0:
            return counts, [save_failure(
                fail_dir, f"valid-{seed}.machina", text,
                f"seed {seed}: generator program refused by seal: "
                f"{err.decode(errors='replace')[:300]}")]
        counts["valid"] = 1
        sealed = prog.read_text()
        failures = []
        rc_i, out_i, err_i = run_cmd(
            [bin_path, "run", "--allow-effects", "33",
             "--max-steps", "5000000", str(prog)])
        if not clean_exit(rc_i):
            failures.append(save_failure(
                fail_dir, f"valid-{seed}.machina", sealed,
                f"seed {seed}: interpreter rc={rc_i} "
                f"{err_i.decode(errors='replace')[:300]}"))
            return counts, failures
        # explain: exit 0, no unknown
        rc, out, err = run_cmd([bin_path, "explain", str(prog)])
        counts["explain"] = 1
        if rc != 0 or b"unknown" in out.lower():
            failures.append(save_failure(
                fail_dir, f"valid-{seed}.machina", sealed,
                f"seed {seed}: explain rc={rc} "
                f"{(out + err).decode(errors='replace')[:300]}"))
        # pack/unpack roundtrip, output identical
        packed = td / "prog.machbin"
        unpacked = td / "unpacked.machina"
        rc1, _, e1 = run_cmd([bin_path, "pack", str(prog), str(packed)])
        rc2, _, e2 = run_cmd([bin_path, "unpack", str(packed),
                              str(unpacked)]) if rc1 == 0 else (1, b"", b"")
        counts["pack"] = 1
        if rc1 != 0 or rc2 != 0:
            failures.append(save_failure(
                fail_dir, f"valid-{seed}.machina", sealed,
                f"seed {seed}: pack rc={rc1} unpack rc={rc2} "
                f"{(e1 + e2).decode(errors='replace')[:300]}"))
        else:
            rc_u, out_u, _ = run_cmd(
                [bin_path, "run", "--allow-effects", "33",
                 "--max-steps", "5000000", str(unpacked)])
            if (rc_u, out_u) != (rc_i, out_i):
                failures.append(save_failure(
                    fail_dir, f"valid-{seed}.machina", sealed,
                    f"seed {seed}: unpacked run rc={rc_u} out={out_u[:200]!r} "
                    f"want rc={rc_i} out={out_i[:200]!r}"))
        # differential native run, x86_64 host only
        if platform.machine() in ("x86_64", "AMD64") and \
                sys.platform.startswith("linux"):
            native = td / "prog-native"
            rc, _, err = run_cmd([bin_path, "emit-bin", "--target",
                                  "linux-x64", str(prog), str(native)])
            if rc != 0:
                failures.append(save_failure(
                    fail_dir, f"valid-{seed}.machina", sealed,
                    f"seed {seed}: emit-bin linux-x64 rc={rc} "
                    f"{err.decode(errors='replace')[:300]}"))
            else:
                counts["differential"] = 1
                native.chmod(0o755)
                rc_n, out_n, err_n = run_cmd([str(native)], cwd=td)
                if (rc_n, out_n) != (rc_i, out_i):
                    failures.append(save_failure(
                        fail_dir, f"valid-{seed}.machina", sealed,
                        f"seed {seed}: native rc={rc_n} out={out_n[:200]!r} "
                        f"err={err_n[:200]!r} want rc={rc_i} "
                        f"out={out_i[:200]!r}"))
        return counts, failures


# Host opcodes allowed in resealed-mutation differential runs:
# console prints and framebuffer drawing. Everything else that
# touches the host (clock, random, input, files, save, window,
# audio) makes the scan skip, conservatively, because operand
# numbers can look like opcodes.
HOST_SKIP = set(range(706, 714)) | {910} | set(range(912, 925))


def mutate_tokens(rng, tokens, max_changes=3):
    tokens = list(tokens)
    for _ in range(rng.randrange(1, max_changes + 1)):
        if not tokens:
            break
        kind = rng.choice(["replace", "delete", "insert", "dup",
                           "swap", "big", "truncate"])
        i = rng.randrange(len(tokens))
        if kind == "replace":
            tokens[i] = rng.choice([0, 1, 2, 3, 101, 105, 201, 401,
                                    501, 503, 620, 901, 1001, 2001,
                                    2999, 3001, rng.randrange(0, 1000)])
        elif kind == "delete":
            del tokens[i]
        elif kind == "insert":
            tokens.insert(i, rng.randrange(0, 1000))
        elif kind == "dup":
            tokens.insert(i, tokens[i])
        elif kind == "swap" and len(tokens) > 1:
            j = rng.randrange(len(tokens))
            tokens[i], tokens[j] = tokens[j], tokens[i]
        elif kind == "big":
            tokens[i] = rng.choice([2**31, 2**63 - 1, 2**64 - 1,
                                    999999999999])
        elif kind == "truncate":
            tokens = tokens[:i]
    return tokens


def mutate_bytes(rng, data):
    data = bytearray(data)
    for _ in range(rng.randrange(1, 5)):
        if not data:
            break
        kind = rng.choice(["flip", "set", "truncate", "append",
                           "insert"])
        i = rng.randrange(len(data))
        if kind == "flip":
            data[i] ^= 1 << rng.randrange(8)
        elif kind == "set":
            data[i] = rng.randrange(256)
        elif kind == "truncate":
            data = data[:i]
        elif kind == "append":
            data += bytes([rng.randrange(256)])
        elif kind == "insert":
            data.insert(i, rng.randrange(256))
    return bytes(data)


def mutation_one(task):
    seed, bin_path, asan_bin, fail_dir = task
    rng = random.Random(seed)
    counts = {"mutations": 1, "commands": 0, "asan": 0,
              "resealed": 0, "resealed_differential": 0, "packed": 0}
    failures = []
    env = dict(os.environ)
    env.pop("DISPLAY", None)
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        # Base program: example or generated, sealed either way.
        if rng.random() < 0.5:
            base_text = rng.choice(EXAMPLES).read_text()
            base_name = "example"
        else:
            base_text = gen_program(seed ^ 0x5EED)
            base_name = "generated"
            p = td / "base.machina"
            p.write_text(base_text)
            rc, _, _ = run_cmd([bin_path, "seal", str(p)])
            if rc != 0:
                return counts, [f"seed {seed}: base seal failed"]
            base_text = p.read_text()
        kind = rng.choice(["token", "token", "byte", "packed",
                           "reseal"])
        prog = td / "mut.machina"
        if kind == "packed":
            counts["packed"] = 1
            src = td / "src.machina"
            src.write_text(base_text)
            packed = td / "mut.machbin"
            rc, _, _ = run_cmd([bin_path, "pack", str(src), str(packed)])
            if rc != 0:
                return counts, [f"seed {seed}: base pack failed"]
            data = mutate_bytes(rng, packed.read_bytes())
            packed.write_bytes(data)
            target = packed
            saved = data
            saved_name = f"mut-{seed}.machbin"
        elif kind == "byte":
            data = mutate_bytes(rng, base_text.encode())
            prog.write_bytes(data)
            target = prog
            saved = data
            saved_name = f"mut-{seed}.machina"
        else:
            tokens = [int(t) for t in base_text.split()]
            tokens = mutate_tokens(rng, tokens)
            text = " ".join(map(str, tokens)) + "\n"
            prog.write_text(text)
            target = prog
            saved = text
            saved_name = f"mut-{seed}.machina"

        def run_checked(argv, what, timeout=2):
            counts["commands"] += 1
            rc, out, err = run_cmd(argv, timeout=timeout, cwd=td,
                                   env=env)
            if not clean_exit(rc) or b"AddressSanitizer" in err or \
                    b"runtime error:" in err:
                failures.append(save_failure(
                    fail_dir, saved_name, saved,
                    f"seed {seed} {base_name} {kind} {what}: rc={rc} "
                    f"err={err.decode(errors='replace')[:300]}"))
                return None, out, err
            return rc, out, err

        # Every mutation: check. Rotating second command so explain,
        # verify, run, and every emit target all get covered across
        # the campaign without 8 processes per mutation.
        run_checked([bin_path, "check", str(target)], "check")
        rotate = seed % 8
        if rotate == 0:
            run_checked([bin_path, "explain", str(target)], "explain")
        elif rotate == 1 and kind != "packed":
            run_checked([bin_path, "verify", str(target)], "verify")
        elif rotate == 2:
            run_checked([bin_path, "run", "--allow-effects", "33",
                         "--max-steps", "200000", str(target)], "run")
        elif rotate in (3, 4, 5, 6) and kind != "packed":
            target_name = ["linux-arm64", "macos-arm64", "windows-x64",
                           "linux-x64"][rotate - 3]
            run_checked([bin_path, "emit-bin", "--target", target_name,
                         str(target), str(td / "out-bin")],
                        f"emit-bin {target_name}")
        elif rotate == 7 and kind != "packed":
            run_checked([bin_path, "emit-asm", str(target),
                         str(td / "out.s")], "emit-asm")
        # ASan subset: every 20th mutation, check under sanitizers.
        if asan_bin and seed % 20 == 0:
            counts["asan"] = 1
            run_checked([asan_bin, "check", str(target)], "asan check")
        # Resealed mutations that pass: differential run when the
        # opcode scan shows only console/framebuffer host access.
        # Most mutations break the checker, so retry single-token
        # mutations a few times to reach a sealed program.
        if kind == "reseal":
            rc = 1
            base_tokens = [int(t) for t in base_text.split()]
            for attempt in range(8):
                if attempt:
                    tokens = mutate_tokens(rng, base_tokens,
                                           max_changes=1)
                    text = " ".join(map(str, tokens)) + "\n"
                    prog.write_text(text)
                    saved = text
                rc, _, _ = run_cmd([bin_path, "seal", str(prog)],
                                   cwd=td, env=env)
                counts["commands"] += 1
                if rc == 0:
                    break
            if rc == 0:
                counts["resealed"] = 1
                tokens = [int(t) for t in prog.read_text().split()]
                if not (set(tokens) & HOST_SKIP) and \
                        platform.machine() in ("x86_64", "AMD64") and \
                        sys.platform.startswith("linux"):
                    rc_i, out_i, err_i = run_cmd(
                        [bin_path, "run", "--allow-effects", "33",
                         "--max-steps", "200000", str(prog)],
                        timeout=2, cwd=td, env=env)
                    counts["commands"] += 1
                    if rc_i is not None and clean_exit(rc_i):
                        native = td / "mut-native"
                        rc_e, _, _ = run_cmd(
                            [bin_path, "emit-bin", "--target",
                             "linux-x64", str(prog), str(native)],
                            cwd=td, env=env)
                        counts["commands"] += 1
                        if rc_e == 0:
                            counts["resealed_differential"] = 1
                            native.chmod(0o755)
                            sandbox = td / "sandbox"
                            sandbox.mkdir()
                            rc_n, out_n, err_n = run_cmd(
                                [str(native)], timeout=2, cwd=sandbox,
                                env=env)
                            counts["commands"] += 1
                            # Native has no step budget. Where the
                            # interpreter hit its budget (R001),
                            # native finishing or timing out is
                            # not a mismatch.
                            if b"R001" in err_i or b"E200" in err_i:
                                pass
                            elif (rc_n, out_n) != (rc_i, out_i):
                                failures.append(save_failure(
                                    fail_dir, saved_name,
                                    prog.read_text(),
                                    f"seed {seed} resealed "
                                    f"differential: native rc={rc_n} "
                                    f"out={out_n[:200]!r} "
                                    f"err={err_n[:200]!r} want "
                                    f"rc={rc_i} out={out_i[:200]!r}"))
    return counts, failures


# ------------------------------------------------------------------
# Shrink mode, iteration 33. A failing program shrinks while the
# same failure class persists: token chunks are removed, then
# single tokens are simplified toward 0 and 1, greedy and bounded.
# Every candidate is resealed first, so the seal never masks the
# real failure with E100. The class is the first E or R code in
# stderr, so a checker rejection shrinks to a smaller program
# rejected for the same reason, and a trap to a smaller trap.
# ------------------------------------------------------------------

def seal_tokens(tokens):
    """The program seal, computed here so a checker-rejected
    candidate can still carry a valid seal: machina seal itself
    refuses checker-invalid programs, which is exactly the class
    being shrunk."""
    import hashlib
    tokens = list(tokens)
    if len(tokens) < 9:
        return tokens
    body = [v for i, v in enumerate(tokens) if not 5 <= i < 9]
    h = hashlib.sha256()
    h.update(b"machina-v3-seal\0")
    h.update((len(tokens) - 4).to_bytes(8, "little"))
    for v in body:
        h.update((v % (1 << 64)).to_bytes(8, "little"))
    digest = h.digest()
    for i in range(4):
        tokens[5 + i] = int.from_bytes(digest[i * 8:(i + 1) * 8],
                                       "big")
    return tokens


def shrink_class(bin_path, tokens, mode, td):
    prog = td / "shrink-candidate.machina"
    prog.write_text(" ".join(map(str, seal_tokens(tokens)))
                    + "\n")
    argv = [bin_path, mode]
    if mode == "run":
        argv += ["--allow-effects", "33", "--max-steps", "200000"]
    argv.append(str(prog))
    rc, _, err = run_cmd(argv, timeout=5, cwd=td)
    if rc == 0:
        return None
    import re
    match = re.search(rb"[ER][0-9]{3}", err)
    return match.group().decode() if match else f"rc{rc}"


def operand_counts():
    """Opcode operand counts parsed from the C source, so the
    shrinker never drifts from the language dictionary."""
    import re
    src = (ROOT / "src" / "machina.c").read_text()
    values = {name: int(num) for name, num in
              re.findall(r"(OP_[A-Z0-9_]+) = (\d+)", src)}
    counts = {}
    body = src.split("static int operand_count", 1)[1]
    body = body.split("default: return -2;", 1)[0]
    for cases, ret in re.findall(
            r"((?:case OP_[A-Z0-9_]+:\s*)+)return (-?\d+);", body):
        for name in re.findall(r"case (OP_[A-Z0-9_]+):", cases):
            if name in values:
                counts[values[name]] = int(ret)
    return counts


def structural_candidates(tokens, counts):
    """Smaller programs by structure: drop a whole function,
    drop one instruction, drop a shape. Counts in headers are
    fixed up; the failure class predicate decides acceptance,
    so a wrong jump target or dangling call simply rejects."""
    if len(tokens) < 9 or tokens[0] != 1001:
        return []
    out = []
    pos = 9
    shape_spans = []
    for _ in range(tokens[4]):
        if pos + 2 >= len(tokens) or tokens[pos] != 3001:
            return []
        span = 3 + tokens[pos + 2]
        shape_spans.append((pos, pos + span))
        pos += span
    funcs = []
    for _ in range(tokens[3]):
        if pos >= len(tokens) or tokens[pos] != 2001:
            return []
        start = pos
        fid = tokens[pos + 1]
        params = tokens[pos + 2]
        count_at = pos + 3 + params + 3
        if count_at >= len(tokens):
            return []
        instr_count = tokens[count_at]
        pos = count_at + 1
        instr_spans = []
        for _ in range(instr_count):
            if pos >= len(tokens):
                return []
            op = tokens[pos]
            if op == 104:  # PUSH_STRING, variable
                if pos + 1 >= len(tokens):
                    return []
                span = 2 + tokens[pos + 1]
            elif op in counts and counts[op] >= 0:
                span = 1 + counts[op]
            else:
                return []
            instr_spans.append((pos, pos + span))
            pos += span
        if pos >= len(tokens) or tokens[pos] != 2999:
            return []
        pos += 1
        funcs.append((start, pos, fid, count_at, instr_spans))
    for start, end in shape_spans:
        cand = tokens[:start] + tokens[end:]
        cand[4] -= 1
        out.append(cand)
    for start, end, fid, count_at, instr_spans in funcs:
        if fid != tokens[2] and tokens[3] > 1:
            cand = tokens[:start] + tokens[end:]
            cand[3] -= 1
            out.append(cand)
        for istart, iend in instr_spans:
            cand = tokens[:istart] + tokens[iend:]
            cand[count_at] -= 1
            out.append(cand)
    return out


def shrink_program(bin_path, path, mode, budget=500):
    tokens = [int(t) for t in pathlib.Path(path).read_text().split()]
    with tempfile.TemporaryDirectory() as td_text:
        td = pathlib.Path(td_text)
        want = shrink_class(bin_path, tokens, mode, td)
        if want is None:
            print(f"shrink: {path} does not fail under "
                  f"{mode}; nothing to shrink")
            return 1
        evals = 1
        # Structural removal first: whole functions, single
        # instructions, shapes, greedy until stable.
        counts = operand_counts()
        improved = True
        while improved and evals < budget:
            improved = False
            for cand in structural_candidates(tokens, counts):
                if evals >= budget:
                    break
                evals += 1
                if shrink_class(bin_path, cand, mode, td) == want:
                    tokens = cand
                    improved = True
                    break
        # Chunk removal, coarse to fine, repeated until stable.
        improved = True
        while improved and evals < budget:
            improved = False
            chunk = max(1, len(tokens) // 2)
            while chunk >= 1 and evals < budget:
                i = 0
                while i < len(tokens) and evals < budget:
                    cand = tokens[:i] + tokens[i + chunk:]
                    if len(cand) < 9:
                        i += chunk
                        continue
                    evals += 1
                    if shrink_class(bin_path, cand, mode,
                                    td) == want:
                        tokens = cand
                        improved = True
                    else:
                        i += chunk
                chunk //= 2
        # Token simplification toward 0 and 1.
        for i in range(len(tokens)):
            if evals >= budget:
                break
            for simpler in (0, 1):
                if tokens[i] == simpler or evals >= budget:
                    continue
                cand = list(tokens)
                cand[i] = simpler
                evals += 1
                if shrink_class(bin_path, cand, mode, td) == want:
                    tokens = cand
                    break
        out = pathlib.Path(str(path) + ".shrunk.machina")
        out.write_text(" ".join(map(str, seal_tokens(tokens)))
                       + "\n")
        print(f"shrink: class {want}, {evals} evaluations, "
              f"wrote {out} ({len(tokens)} tokens)")
        return 0


def campaign(tasks, fn, jobs):
    totals = {}
    failures = []
    if jobs > 1:
        with concurrent.futures.ProcessPoolExecutor(jobs) as pool:
            results = pool.map(fn, tasks, chunksize=16)
            for counts, fails in results:
                for k, v in counts.items():
                    totals[k] = totals.get(k, 0) + v
                failures += fails
    else:
        for task in tasks:
            counts, fails = fn(task)
            for k, v in counts.items():
                totals[k] = totals.get(k, 0) + v
            failures += fails
    return totals, failures


def main():
    ap = argparse.ArgumentParser(description="Machina differential "
                                     "fuzzer")
    ap.add_argument("--seed", type=int, default=20261231)
    ap.add_argument("--valid", type=int, default=2000)
    ap.add_argument("--mutations", type=int, default=10000)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--bin", default=str(ROOT / "machina"))
    ap.add_argument("--asan-bin", default="")
    ap.add_argument("--fail-dir",
                    default="/tmp/machina-fuzz-failures")
    ap.add_argument("--shrink", default="",
                    help="shrink one failing program file while "
                         "the same failure class persists")
    ap.add_argument("--shrink-mode", default="check",
                    choices=("check", "run"))
    args = ap.parse_args()
    bin_path = str(pathlib.Path(args.bin).resolve())
    asan_bin = str(pathlib.Path(args.asan_bin).resolve()) \
        if args.asan_bin and pathlib.Path(args.asan_bin).exists() \
        else ""
    if not pathlib.Path(bin_path).exists():
        print("machina binary missing; run make first")
        return 1
    if args.shrink:
        return shrink_program(bin_path, args.shrink,
                              args.shrink_mode)
    import time
    start = time.time()
    valid_tasks = [(args.seed + i, bin_path, args.fail_dir)
                   for i in range(args.valid)]
    totals, failures = campaign(valid_tasks, valid_one, args.jobs)
    mut_tasks = [(args.seed * 7 + 1000003 + i, bin_path, asan_bin,
                  args.fail_dir) for i in range(args.mutations)]
    mut_totals, mut_failures = campaign(mut_tasks, mutation_one,
                                        args.jobs)
    totals.update(mut_totals)
    failures += mut_failures
    elapsed = time.time() - start
    print(f"fuzz seed {args.seed}: "
          f"{totals.get('valid', 0)} valid programs, "
          f"{totals.get('differential', 0)} native differential runs, "
          f"{totals.get('pack', 0)} pack roundtrips, "
          f"{totals.get('explain', 0)} explains, "
          f"{totals.get('mutations', 0)} mutations "
          f"({totals.get('packed', 0)} packed), "
          f"{totals.get('commands', 0)} mutation commands, "
          f"{totals.get('asan', 0)} asan checks, "
          f"{totals.get('resealed', 0)} resealed passed, "
          f"{totals.get('resealed_differential', 0)} resealed "
          f"differential runs, {elapsed:.1f}s")
    if failures:
        print(f"fuzz FAILURES: {len(failures)}")
        for failure in failures[:20]:
            print(" ", failure)
        return 1
    print("fuzz: no mismatches, no crashes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
