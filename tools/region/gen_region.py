"""Generate recomp/region_<serial>.inc: the recompiler's USA addresses translated to another release of the game.

The recompiler's patch and hook tables (recomp/recomp.cpp) and extra_seeds.txt name USA (SLUS-00869) addresses.
This script finds the same instructions in another release, so one set of tables serves every release:

  * USA code: the instruction words in the splat assembly of the USA decompilation
    (https://github.com/hcbt/tbuddies-decomp, asm/**.s; no USA disc is needed)
  * the other release: its executables, read from your own disc image

Functions are matched by their instructions with addresses masked out (lui/addiu/ori/load/store immediates, j/jal
targets). A function changed in the other release is aligned instruction by instruction between its matched
neighbours. Patches whose instruction has another immediate there (a moved global) get their `from` / `to` text
rewritten, and the moved tables (k_move_imm) get the other release's offsets.

usage: python tools/region/gen_region.py <tbuddies-decomp dir> <disc .bin or .cue> [--out recomp/region_xxx.inc]
"""
import argparse
import bisect
import difflib
import os
import re
import struct
import sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from psxdisc import Disc  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OWN_IMAGES = {"LNG"}  # images only some releases have (recomp.cpp: k_own_images)
UNITS = {"slus_008_69": "EXE", "sys": "SYS", "eng": "ENG", "game": "GAME", "mnu": "MNU",
         "rot": "ROT", "mplr": "MPLR", "tuto": "TUTO"}
ASM_LINE = re.compile(r"/\*\s+[0-9A-F]+\s+(8[0-9A-F]{7})\s+([0-9A-F]{8})\s+\*/")
GLABEL = re.compile(r"^\s*glabel\s+\S+")


def s16(w):
    return ((w & 0xFFFF) ^ 0x8000) - 0x8000


def masked(w):
    op = w >> 26
    if op in (2, 3):
        return w & 0xFC000000
    if op in (9, 13, 15) or 32 <= op <= 46 or op in (50, 58):
        return w & 0xFFFF0000
    return w


# ------------------------------------------------------------------ inputs

def load_usa(decomp):
    """{img: (sorted [(addr, [words])], {addr: word})} from the decompilation's assembly"""
    out = {}
    for unit, img in UNITS.items():
        funcs, words = [], {}
        for dp, _, files in os.walk(os.path.join(decomp, "asm", unit)):
            code = "nonmatchings" in dp
            for fn in files:
                if not fn.endswith(".s"):
                    continue
                cur = None
                with open(os.path.join(dp, fn), encoding="utf-8", errors="replace") as f:
                    for line in f:
                        m = ASM_LINE.search(line)
                        if not m:
                            if code and GLABEL.match(line):
                                cur = None
                            continue
                        a, w = int(m.group(1), 16), int.from_bytes(bytes.fromhex(m.group(2)), "little")
                        words[a] = w
                        if code:
                            if cur is None:
                                cur = (a, [])
                                funcs.append(cur)
                            cur[1].append(w)
        if not funcs:
            sys.exit(f"no assembly for {unit} in {decomp}/asm: is it the tbuddies-decomp checkout?")
        out[img] = (sorted(funcs, key=lambda t: t[0]), words)
    return out


def load_disc(path):
    """(boot exe name, {img: (base, bytes)}) as recomp.cpp loads them"""
    if path.lower().endswith(".cue"):
        with open(path, encoding="utf-8", errors="replace") as f:
            m = re.search(r'FILE\s+"([^"]+)"', f.read())
        path = os.path.join(os.path.dirname(path), m.group(1))
    d = Disc(path)
    files = {n.strip("/").upper(): (lba, size) for n, lba, size in d.walk()}

    def read(n):
        return d.read_file(*files[n.upper()])

    boot = re.search(r"cdrom:\\+([^;\r\n]+)", read("SYSTEM.CNF").decode("ascii", "replace")).group(1)
    exe = read(boot)
    imgs = {"EXE": (struct.unpack_from("<I", exe, 0x18)[0], exe[0x800:])}
    ovl = read("OVERLAY.DAT")
    for p in range(0, 0x180, 0x30):
        nm = ovl[p:p + 16].split(b"\0")[0].decode("ascii").lstrip("\\").split(";")[0]
        if not nm:
            break
        load, size = struct.unpack_from("<II", ovl, p + 0x20)
        imgs[nm.split(".")[0]] = (load, read(nm)[:size])
    base, data = imgs["EXE"]
    first = min(b for k, (b, _) in imgs.items() if k != "EXE" and b > base)
    imgs["EXE"] = (base, data[:max(0, min(len(data), first - base))])
    return boot, imgs


# ------------------------------------------------------------------ matching

class Mapper:
    def __init__(self, usa, disc):
        self.usa, self.disc = usa, disc
        self.fmap = {}  # (img, usa function) -> other function
        self.stats = {}
        for img, (funcs, _) in usa.items():
            if img in disc:
                self._match(img, funcs)

    def word(self, img, a):
        base, data = self.disc[img]
        o = a - base
        return struct.unpack_from("<I", data, o)[0] if 0 <= o <= len(data) - 4 else None

    def _match(self, img, funcs):
        base, data = self.disc[img]
        words = [struct.unpack_from("<I", data, o)[0] for o in range(0, len(data) - 3, 4)]
        mw = [masked(w) for w in words]
        index = defaultdict(list)
        for i in range(len(mw) - 3):
            index[tuple(mw[i:i + 4])].append(i)
        delta, ok = None, 0
        for a, ws in funcs:
            m = [masked(w) for w in ws]
            n = len(m)
            if n >= 4:
                cands = [i for i in index.get(tuple(m[:4]), []) if mw[i:i + n] == m]
            else:
                cands = [i for i in range(len(mw) - n + 1) if mw[i:i + n] == m]
            if not cands or (delta is None and len(cands) > 1):
                continue
            if delta is None:
                pick = cands[0]
            else:
                expect = (a + delta - base) // 4
                pick = min(cands, key=lambda i: abs(i - expect))
                if len(cands) > 1 and abs(pick - expect) > 64:
                    continue
            self.fmap[(img, a)] = base + 4 * pick
            delta = base + 4 * pick - a
            ok += 1
        self.stats[img] = (len(funcs), ok)

    def map(self, img, a):
        """the other release's address of the USA instruction at a, or raise"""
        funcs, uwords = self.usa[img]
        starts = [f for f, _ in funcs]
        i = bisect.bisect_right(starts, a) - 1
        if i < 0 or a >= funcs[i][0] + 4 * len(funcs[i][1]):
            raise LookupError(f"{img} {a:08X}: not inside a USA function")
        f, ws = funcs[i]
        if (img, f) in self.fmap:
            ea = self.fmap[(img, f)] + (a - f)
            how = "matched"
        else:
            base, data = self.disc[img]
            lo = next((self.fmap[(img, g)] + 4 * len(w) for g, w in reversed(funcs[:i]) if (img, g) in self.fmap), None)
            hi = next((self.fmap[(img, g)] for g, w in funcs[i + 1:] if (img, g) in self.fmap), None)
            if hi is None:
                raise LookupError(f"{img} {a:08X}: function {f:08X} unmatched, no matched function after it")
            if lo is None or lo >= hi:
                lo = max(base, hi - 4 * (len(ws) + 256))
            other = [self.word(img, x) for x in range(lo, hi, 4)]
            sm = difflib.SequenceMatcher(None, [masked(w) for w in ws], [masked(w) for w in other], autojunk=False)
            k = (a - f) // 4
            ea = None
            for tag, i1, i2, j1, j2 in sm.get_opcodes():
                if tag == "equal" and i1 <= k < i2:
                    ea = lo + 4 * (j1 + k - i1)
            if ea is None:
                raise LookupError(f"{img} {a:08X}: inside code the other release changed (function {f:08X})")
            how = f"aligned in changed function {f:08X}"
        uw, ew = uwords[a], self.word(img, ea)
        if masked(uw) != masked(ew):
            raise LookupError(f"{img} {a:08X} -> {ea:08X}: instruction differs ({uw:08X} vs {ew:08X})")
        return ea, uw, ew, how

    def code_images(self, a):
        """the images with a USA function that holds address a"""
        out = []
        for img, (funcs, _) in self.usa.items():
            starts = [f for f, _ in funcs]
            i = bisect.bisect_right(starts, a) - 1
            if i >= 0 and a < funcs[i][0] + 4 * len(funcs[i][1]):
                out.append(img)
        return out

    def data_refs(self):
        """{referencing image: {USA data address: Counter(other address)}} from the matched functions' lui-based
        address computations, instruction for instruction"""
        if hasattr(self, "_refs"):
            return self._refs
        refs = defaultdict(lambda: defaultdict(Counter))
        for (img, f), ef in self.fmap.items():
            funcs, _ = self.usa[img]
            ws = next(w for g, w in funcs if g == f)
            ew = [self.word(img, ef + 4 * i) for i in range(len(ws))]
            ru, re_ = dict(address_refs(ws)), dict(address_refs(ew))
            for i, ua in ru.items():
                if i in re_ and (ws[i] >> 26) not in (2, 3):
                    refs[img][ua][re_[i]] += 1
        self._refs = refs
        return refs

    def map_data(self, a, imgs):
        """the other release's address of USA data address a, from the references of the code in imgs:
        (address, note); note starts with '!' when it needs a look"""
        votes = defaultdict(Counter)
        for img in imgs:
            for ua, c in self.data_refs().get(img, {}).items():
                votes[ua].update(c)
        if a in votes:
            (ea, n), = votes[a].most_common(1)
            return ea, (f"{n} refs" if len(votes[a]) == 1 else f"! {n} refs, others {dict(votes[a])}")
        keys = sorted(votes)
        i = bisect.bisect_right(keys, a)
        lo, hi = (keys[i - 1] if i > 0 else None), (keys[i] if i < len(keys) else None)
        dl = votes[lo].most_common(1)[0][0] - lo if lo is not None else None
        dh = votes[hi].most_common(1)[0][0] - hi if hi is not None else None
        if dl is not None and dl == dh:
            return a + dl, f"between {lo:08X} and {hi:08X}"
        if dl is not None and a - lo <= 0x40:
            return a + dl, f"! {a - lo:#x} past {lo:08X} (next {hi:08X} moves {dh:+#x}, this {dl:+#x})"
        raise LookupError(f"data {a:08X}: no reference close enough ({lo and f'{lo:08X}'} {dl}, {hi and f'{hi:08X}'} {dh})")


OVERLAY_AREA = (0x800C1D4C, 0x80118350)   # USA: GAME, MNU, ROT, MPLR are loaded here


def address_refs(ws):
    """(index, address) for each lui-based address an instruction of ws computes (as the recompiler's analysis)"""
    hi = {}
    for i, w in enumerate(ws):
        op, rs, rt, imm = w >> 26, (w >> 21) & 31, (w >> 16) & 31, w & 0xFFFF
        if op == 15:
            hi[rt] = imm << 16
            continue
        if rs in hi and (op in (9, 13) or 32 <= op <= 46 or op in (50, 58)):
            yield i, ((hi[rs] | imm) if op == 13 else (hi[rs] + s16(w)) & 0xFFFFFFFF)
        # what the instruction writes is no longer an upper half
        if op == 0:
            wr = (w >> 11) & 31
        elif 8 <= op <= 14 or 32 <= op <= 38:
            wr = rt
        elif op == 3:
            wr = 31
        else:
            wr = None
        if wr is not None and wr in hi and not (op == 9 and rs == wr):
            del hi[wr]


def runtime_addresses(mp, problems):
    """the runtime's GA(a) / GAI(img, a) (runtime/region.h): {USA address: (other address, image, note)}"""
    uses = {}
    for dp, _, files in os.walk(os.path.join(ROOT, "runtime")):
        for fn in sorted(files):
            if not fn.endswith((".cpp", ".h", ".inc")) or fn == "region.h":
                continue
            src = open(os.path.join(dp, fn), encoding="utf-8", errors="replace").read()
            for m in re.finditer(r"\bGA(I)?\(\s*(?:(\w+)\s*,\s*)?0x([0-9A-Fa-f]{8})u?\s*\)", src):
                a, img = int(m.group(3), 16), m.group(2)
                where = f"{fn}:{src.count(chr(10), 0, m.start()) + 1}"
                if a in uses and uses[a][1] != img:
                    problems.append(f"{where}: {a:08X} is also used as {uses[a][1] or 'GA'} ({uses[a][2]})")
                uses.setdefault(a, (a, img, where))
    out = {}
    for a, (_, img, where) in sorted(uses.items()):
        shared = OVERLAY_AREA[0] <= a < OVERLAY_AREA[1]
        if shared and not img:
            problems.append(f"{where}: {a:08X} is in the overlays' shared area: write GAI(<overlay>, ...)")
            continue
        try:
            code = mp.code_images(a)
            if img:
                code = [i for i in code if i == img]
            if len(code) > 1:
                raise LookupError(f"{a:08X} is code in {code}: write GAI(<overlay>, ...)")
            if code:
                ea, uw, ew, how = mp.map(code[0], a)
                out[a] = (ea, code[0], f"code{'' if how == 'matched' else ', ' + how}")
            else:
                imgs = [img] if shared else [i for i in mp.usa if i in mp.disc]
                ea, note = mp.map_data(a, imgs)
                out[a] = (ea, img or "", f"data, {note}")
        except LookupError as e:
            problems.append(f"{where}: {e}")
    return out


# ------------------------------------------------------------------ recomp.cpp tables

STR = r'"((?:[^"\\]|\\.)*)"'


def table(src, name):
    m = re.search(re.escape(name) + r"\[\]\s*=\s*\{", src)
    if not m:
        sys.exit(f"recomp.cpp: table {name} not found")
    depth, i = 1, m.end()
    while depth:
        depth += {"{": 1, "}": -1}.get(src[i], 0)
        i += 1
    return src[m.end():i - 1]


def imm_text(v):
    return f"- {-v}u" if v < 0 else f"+ {v}u"


def rewrite(text, us, eu, where):
    """the patch text for the other release, whose instruction has immediate eu where USA has us"""
    if text is None:
        return None
    a, b = imm_text(us), imm_text(eu)

    # "- (g_six ? 20048u : 20504u)": the six-player value moves with the original
    def pair(m):
        sign, six, orig = m.group(1), int(m.group(2)), int(m.group(3))
        if (-orig if sign == "-" else orig) != us:
            return m.group(0)
        six_v = (-six if sign == "-" else six) + (eu - us)
        if (six_v < 0) != (eu < 0):
            sys.exit(f"{where}: the six-player offset changes sign, write this patch by hand")
        s = "-" if eu < 0 else "+"
        return f"{s} (g_six ? {abs(six_v)}u : {abs(eu)}u)"

    out = re.sub(r"([-+]) \(g_six \? (\d+)u : (\d+)u\)", pair, text)
    out = out.replace(a, b)
    if re.search(r"(?<![\dx])" + str(abs(us)) + r"u", out) and abs(us) > 64:
        sys.exit(f"{where}: {abs(us)} is still in {out!r}; write this patch by hand")
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("decomp")
    ap.add_argument("disc")
    ap.add_argument("--out")
    args = ap.parse_args()

    usa = load_usa(args.decomp)
    boot, disc = load_disc(args.disc)
    serial = boot.replace("_", "").replace(".", "").upper()  # SCES_019.23 -> SCES01923
    if serial == "SLUS00869":
        sys.exit("this is the USA disc: it needs no translation")
    out_path = args.out or os.path.join(ROOT, "recomp", f"region_{serial.lower()}.inc")
    mp = Mapper(usa, disc)
    print(f"{boot}: overlays " + " ".join(f"{k}@{b:08X}" for k, (b, _) in disc.items()))
    for img, (n, ok) in mp.stats.items():
        print(f"  {img:5s} {ok:5d} of {n:5d} USA functions matched")

    src = open(os.path.join(ROOT, "recomp", "recomp.cpp"), encoding="utf-8").read()
    addrs = {}   # (img, usa) -> (other, how)
    texts = []   # (img, usa, from, to) for patches whose immediate moved
    problems = []

    def need(img, a, what):
        if img in OWN_IMAGES:  # recomp.cpp's k_own_images: their entries name their own addresses
            return a
        if (img, a) in addrs:
            return addrs[(img, a)][0]
        try:
            ea, uw, ew, how = mp.map(img, a)
        except LookupError as e:
            problems.append(f"{what}: {e}")
            return None
        addrs[(img, a)] = (ea, how)
        return ea

    def labels(img, text, what):
        for h in re.findall(r"L_([0-9A-F]{8})", text or ""):
            need(img, int(h, 16), what + " label")

    for m in re.finditer(r'\{"(\w+)",\s*0x([0-9A-F]{8})u,\s*' + STR + r"\}", table(src, "k_return_hooks")):
        need(m.group(1), int(m.group(2), 16), "return hook")
    for m in re.finditer(r'\{"(\w+)",\s*0x([0-9A-F]{8})u,\s*(nullptr|' + STR + r"),\s*" + STR + r"\}",
                         table(src, "k_patches")):
        img, a, frm, to = m.group(1), int(m.group(2), 16), m.group(4), m.group(5)
        where = f"patch {img} {a:08X}"
        ea = need(img, a, where)
        labels(img, to, where)
        if ea is None:
            continue
        uw, ew = usa[img][1][a], mp.word(img, ea)
        if uw != ew:
            op = uw >> 26
            if not (op == 9 or 32 <= op <= 46):
                if frm is not None:
                    problems.append(f"{where}: instruction {uw:08X} -> {ew:08X} changed, check the patch by hand")
                continue
            nf, nt = rewrite(frm, s16(uw), s16(ew), where), rewrite(to, s16(uw), s16(ew), where)
            if nf != frm or nt != to:
                texts.append((img, a, nf, nt))
    for name in ("k_entry_hooks", "k_call_hooks"):
        for m in re.finditer(r'\{"(\w+)",\s*0x([0-9A-F]{8})u,\s*' + STR + r"\}", table(src, name)):
            need(m.group(1), int(m.group(2), 16), name)
            labels(m.group(1), m.group(3), name)

    # moved tables: the functions they are in, and their offsets in the other release
    move_pairs = defaultdict(set)  # set -> {(usa imm, other imm)}
    move_text = table(src, "k_moves")
    for m in re.finditer(r'\{"(\w+)",\s*(\d+),\s*\{([^}]*)\}\}', move_text):
        img, st = m.group(1), int(m.group(2))
        for h in re.findall(r"0x([0-9A-F]{8})u", m.group(3)):
            a = int(h, 16)
            ea = need(img, a, f"moved table {st}")
            if ea is not None:
                uw, ew = usa[img][1][a], mp.word(img, ea)
                if (uw >> 26) == 9 or 32 <= (uw >> 26) <= 46:
                    move_pairs[st].add((s16(uw), s16(ew)))
    for h in re.findall(r"0x([0-9A-F]{8})u", table(src, "k_move_keep")):
        need("ENG", int(h, 16), "k_move_keep")
    move_imm = []
    for m in re.finditer(r"\{(\d+),\s*(-?\d+),\s*0x([0-9A-F]{8})u\}", table(src, "k_move_imm")):
        st, imm = int(m.group(1)), int(m.group(2))
        deltas = {e - u for u, e in move_pairs[st]}
        direct = [e for u, e in move_pairs[st] if u == imm]
        if direct:
            move_imm.append((imm, direct[0]))
        elif len(deltas) == 1:
            move_imm.append((imm, imm + deltas.pop()))
        else:
            problems.append(f"k_move_imm set {st} offset {imm}: no single shift ({sorted(deltas)})")

    seeds = []
    sp = os.path.join(ROOT, "extra_seeds.txt")
    if os.path.exists(sp):
        for line in open(sp).read().split("\n"):
            if line.strip():
                img, h = line.split()
                if img != "*":
                    need(img, int(h, 16), "extra seed")

    runtime = runtime_addresses(mp, problems)
    if problems:
        print("\n".join(problems))
        sys.exit(f"{len(problems)} address(es) need a look; nothing written")
    review = [(a, v) for a, v in runtime.items() if "!" in v[2]]
    for a, (ea, img, note) in review:
        print(f"check by hand: runtime {img or '-'} {a:08X} -> {ea:08X}  {note}")

    # the release: Europe's are PAL (50 Hz)
    prefix = serial[:4]
    region = {"SLUS": "USA", "SCUS": "USA", "SCES": "Europe", "SLES": "Europe", "SCED": "Europe"}.get(prefix)
    if not region:
        sys.exit(f"{boot}: unknown region prefix {prefix}")
    pal = region == "Europe"
    dashed = f"{serial[:4]}-{serial[4:]}"

    with open(out_path, "w", newline="\n") as f:
        f.write(f"// generated by tools/region/gen_region.py for {boot} - do not edit\n")
        f.write("// USA (SLUS-00869) addresses of recomp.cpp's tables and extra_seeds.txt, and where that code is in this release\n\n")
        f.write(f"static const char k_region_exe[] = \"{boot}\";\n")
        f.write(f"static const char k_region_serial[] = \"{dashed}\";\n")
        f.write(f"static const char k_region_title[] = \"Team Buddies ({region})\";\n")
        f.write(f"static const bool k_region_pal = {'true' if pal else 'false'};\n")
        f.write("static const RegionAddr k_region_addrs[] = {\n")
        for (img, a), (ea, how) in sorted(addrs.items(), key=lambda t: (t[0][0], t[0][1])):
            note = "" if how == "matched" else f" // {how}"
            f.write(f"    {{\"{img}\", 0x{a:08X}u, 0x{ea:08X}u}},{note}\n")
        f.write("};\n// patches whose instruction uses another offset here (a global that moved)\n")
        f.write("static const RegionText k_region_texts[] = {\n")
        for img, a, nf, nt in texts:
            fs = "nullptr" if nf is None else '"' + nf + '"'
            f.write(f"    {{\"{img}\", 0x{a:08X}u, {fs}, \"{nt}\"}},\n")
        if not texts:
            f.write("    {nullptr, 0, nullptr, nullptr},\n")
        f.write("};\n// k_move_imm: the moved tables' offsets here\n")
        f.write("static const RegionImm k_region_move_imm[] = {\n")
        for u, e in move_imm:
            f.write(f"    {{{u}, {e}}},\n")
        f.write("};\n// the runtime's GA() / GAI() (runtime/region.h): USA address, here\n")
        f.write("static const RegionAddr k_region_runtime[] = {\n")
        for a, (ea, img, note) in sorted(runtime.items()):
            f.write(f"    {{\"{img}\", 0x{a:08X}u, 0x{ea:08X}u}}, // {note.lstrip('! ')}\n")
        f.write("};\n")
    print(f"{len(runtime)} runtime addresses ({len(review)} to check by hand)")
    print(f"{len(addrs)} addresses ({sum(1 for v in addrs.values() if v[1] != 'matched')} aligned), "
          f"{len(texts)} patch texts, {len(move_imm)} table offsets -> {os.path.relpath(out_path, ROOT)}")


if __name__ == "__main__":
    main()
