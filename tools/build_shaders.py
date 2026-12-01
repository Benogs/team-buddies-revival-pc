#!/usr/bin/env python3
"""Builds the shader include files from runtime/shaders/*.hlsl (run it after editing a shader):

  runtime/shaders/gpu_hlsl.inc, present_hlsl.inc   the HLSL text, which the Direct3D 11 renderer compiles at start
                                                    when it has no precompiled shaders for it
  runtime/shaders/gpu_dxbc.inc, present_dxbc.inc   the same shaders precompiled for Direct3D 11 (DXBC), made with
                                                    fxc.exe from the Windows SDK, with the SHA-256 of the HLSL text
  runtime/sdl/shaders_spirv.inc                     SPIR-V for the SDL GPU renderer (Vulkan), compiled here with DXC

The outputs are committed, so building the game needs no shader compiler. DXC (with SPIR-V support, as in
Microsoft's release builds or the Vulkan SDK): the DXC environment variable, else ../tools/dxc next to the
repository (bin/x64/dxc.exe on Windows, bin/dxc elsewhere), else dxc on the PATH. fxc.exe: the FXC environment
variable, else the newest one in the Windows 10/11 SDK (also found from WSL), else fxc on the PATH. Without fxc
(Linux, macOS) the DXBC files are kept as they are, with a warning when they no longer match the HLSL: build.bat
then stops until this runs again where fxc is.

  python tools/build_shaders.py
"""
import glob, hashlib, os, re, shutil, struct, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SHADERS = os.path.join(ROOT, "runtime", "shaders")

# name in shaders_spirv.inc, source, entry point, stage, defines
SPIRV = [
    ("vs_main", "gpu.hlsl", "vs_main", "vs", ["VERTEX"]),
    ("vs_rect", "gpu.hlsl", "vs_rect", "vs", ["VERTEX"]),
    ("vs_full", "gpu.hlsl", "vs_full", "vs", ["VERTEX"]),
    ("ps_main", "gpu.hlsl", "ps_main", "ps", []),
    ("ps_sample", "gpu.hlsl", "ps_main", "ps", ["PER_SAMPLE"]),  # SSAA: shaded per sample
    ("ps_upload", "gpu.hlsl", "ps_upload", "ps", []),
    ("ps_fill", "gpu.hlsl", "ps_fill", "ps", []),
    ("ps_down", "gpu.hlsl", "ps_down", "ps", []),
    ("ps_copy", "gpu.hlsl", "ps_copy", "ps", []),
    ("ps_fxaa", "gpu.hlsl", "ps_fxaa", "ps", []),
    ("ps_glyph", "gpu.hlsl", "ps_glyph", "ps", []),
    ("vs_bake", "gpu.hlsl", "vs_bake", "vs", ["VERTEX"]),  # xBR cache cells
    ("ps_bake", "gpu.hlsl", "ps_bake", "ps", []),
    ("vs_present", "present.hlsl", "vs_main", "vs", ["VERTEX"]),
    ("ps_present", "present.hlsl", "ps_main", "ps", []),
    ("ps_overlay", "present.hlsl", "ps_overlay", "ps", []),
    ("ps_fmv_deblock", "present.hlsl", "ps_fmv_deblock", "ps", []),  # movies, fmv_filter = sharp
    ("ps_fmv_scale", "present.hlsl", "ps_fmv_scale", "ps", []),
    ("ps_fmv_sharpen", "present.hlsl", "ps_fmv_sharpen", "ps", []),
]
# the Direct3D 11 shaders, as the game builds them (gpu_d3d11.cpp, platform.cpp): set, source, then per shader the
# entry point, the target and the text the game puts before the HLSL. The game looks a precompiled shader up by
# these three, so one it asks for differently is compiled at start instead of taken from here
DXBC = [
    ("gpu", "gpu.hlsl", [
        ("vs_main", "vs_5_0", ""), ("vs_rect", "vs_5_0", ""), ("vs_full", "vs_5_0", ""),
        ("ps_main", "ps_5_0", ""), ("ps_main", "ps_5_0", "#define PER_SAMPLE 1\n"),  # SSAA: shaded per sample
        ("ps_upload", "ps_5_0", ""), ("ps_fill", "ps_5_0", ""), ("ps_down", "ps_5_0", ""), ("ps_copy", "ps_5_0", ""),
        ("ps_resolve", "ps_5_0", ""), ("ps_copy_ms", "ps_5_0", ""), ("ps_fxaa", "ps_5_0", ""), ("ps_glyph", "ps_5_0", ""),
        ("vs_bake", "vs_5_0", ""), ("ps_bake", "ps_5_0", ""),  # xBR cache cells
    ]),
    ("present", "present.hlsl", [("vs_main", "vs_5_0", ""), ("ps_main", "ps_5_0", ""), ("ps_overlay", "ps_5_0", ""),
                             ("ps_fmv_deblock", "ps_5_0", ""), ("ps_fmv_scale", "ps_5_0", ""), ("ps_fmv_sharpen", "ps_5_0", "")]),
]
PIECE = 15000  # MSVC takes at most ~16 KB per string literal; the pieces are joined by the compiler


def find_dxc():
    if os.environ.get("DXC"):
        return os.environ["DXC"]
    local = os.path.join(os.path.dirname(ROOT), "tools", "dxc", "bin", "x64" if os.name == "nt" else "", "dxc.exe" if os.name == "nt" else "dxc")
    if os.path.isfile(local):
        return local
    found = shutil.which("dxc")
    if not found:
        sys.exit("DXC not found: set DXC to dxc's path (it needs SPIR-V support)")
    return found


def find_fxc():
    """fxc.exe, or None when there is none here"""
    if os.environ.get("FXC"):
        return os.environ["FXC"]
    pf = os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)") if os.name == "nt" else "/mnt/c/Program Files (x86)"
    kits = glob.glob(os.path.join(pf, "Windows Kits", "10", "bin", "10.*", "x64", "fxc.exe"))
    if kits:
        return max(kits, key=lambda p: [int(x) for x in re.findall(r"\d+", os.path.basename(os.path.dirname(os.path.dirname(p))))])
    return shutil.which("fxc") or shutil.which("fxc.exe")


def reflect(name, stage, words):
    """The resources an SDL GPU shader declares, from its SPIR-V: (samplers, uniform buffers). SDL's layout:
    vertex textures in set 0 and uniforms in set 1, fragment textures in set 2 and uniforms in set 3, each
    numbered from 0 (the slot). Textures must be combined image-samplers; anything else stops the build."""
    deco, types, var_type = {}, {}, {}
    i = 5
    while i < len(words):
        n, op = words[i] >> 16, words[i] & 0xFFFF
        if n == 0:
            sys.exit(name + ": bad SPIR-V")
        args = words[i + 1:i + n]
        if op == 71 and len(args) >= 3 and args[1] in (33, 34):  # OpDecorate <id> Binding|DescriptorSet <n>
            deco.setdefault(args[0], {})[args[1]] = args[2]
        elif op in (25, 27, 30):  # OpTypeImage, OpTypeSampledImage, OpTypeStruct <result>
            types[args[0]] = op
        elif op == 32:  # OpTypePointer <result> <storage class> <type>
            types[args[0]] = ("ptr", args[2])
        elif op == 59:  # OpVariable <type> <result> <storage class>
            var_type[args[1]] = args[0]
        i += n
    tex_set, ubo_set = (0, 1) if stage == "vs" else (2, 3)
    slots = {tex_set: set(), ubo_set: set()}
    for vid, d in deco.items():
        dset, binding = d.get(34), d.get(33)
        if dset is None or binding is None:
            continue
        ptr = types.get(var_type.get(vid))
        kind = types.get(ptr[1]) if isinstance(ptr, tuple) else None
        want = 27 if dset == tex_set else 30 if dset == ubo_set else None
        if want is None:
            sys.exit("%s: a resource in descriptor set %d (a %s shader uses sets %d and %d)" % (name, dset, stage, tex_set, ubo_set))
        if kind != want:
            sys.exit("%s: set %d binding %d is not a %s" % (name, dset, binding, "combined image-sampler" if want == 27 else "uniform buffer"))
        slots[dset].add(binding)
    return tuple(max(slots[k]) + 1 if slots[k] else 0 for k in (tex_set, ubo_set))


def write_if_changed(path, text):
    old = open(path, encoding="utf-8").read() if os.path.isfile(path) else None
    if old == text:
        return False
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    os.replace(tmp, path)
    return True


def hlsl_text(name):
    """a shader's source as the game embeds it (lines end in \\n), and its SHA-256"""
    src = open(os.path.join(SHADERS, name), encoding="utf-8").read()
    return src, hashlib.sha256(src.encode("utf-8")).hexdigest()


def hlsl_inc(set_name, name):
    src, sha = hlsl_text(name)
    if ')HLSL"' in src:
        sys.exit(name + ' contains the raw string delimiter )HLSL"')
    pieces, cur = [], ""
    for line in src.splitlines(keepends=True):
        if cur and len(cur) + len(line) > PIECE:
            pieces.append(cur)
            cur = ""
        cur += line
    pieces.append(cur)
    out = "// generated by tools/build_shaders.py from runtime/shaders/%s - do not edit\n" % name
    out += '#define %s_HLSL_SHA256 "%s"\n' % (set_name.upper(), sha)  # build.bat compares it with the DXBC's
    out += "".join('R"HLSL(%s)HLSL"\n' % p for p in pieces)
    return out


def c_string(s):
    return '"%s"' % s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")


def dxbc_inc(fxc, set_name, name, shaders):
    """compiles one set with fxc from the exact text the game would compile (the HLSL after its prefix, with the
    game's flags: D3DCOMPILE_OPTIMIZATION_LEVEL3 is /O3) and returns the include file"""
    src, sha = hlsl_text(name)
    version = re.search(r"\d+\.\d+\.\d+\.\d+", fxc)
    out = ["// generated by tools/build_shaders.py from runtime/shaders/%s with fxc%s - do not edit" %
           (name, " " + version.group(0) if version else ""),
           '#define %s_DXBC_SHA256 "%s"' % (set_name.upper(), sha), ""]
    table = []
    wsl = os.name != "nt" and fxc.lower().endswith(".exe")  # fxc.exe run from WSL takes Windows paths
    with tempfile.TemporaryDirectory(dir=ROOT if wsl else None) as tmp:
        wtmp = subprocess.run(["wslpath", "-w", tmp], capture_output=True, text=True, check=True).stdout.strip() if wsl else tmp
        for i, (entry, target, prefix) in enumerate(shaders):
            hlsl, obj = os.path.join(tmp, "%d.hlsl" % i), os.path.join(tmp, "%d.dxbc" % i)
            with open(hlsl, "w", encoding="utf-8", newline="\n") as f:
                f.write(prefix + src)
            r = subprocess.run([fxc, "/nologo", "/O3", "/T", target, "/E", entry, "/Fo", "%s\\%d.dxbc" % (wtmp, i) if wsl else obj,
                                "%s\\%d.hlsl" % (wtmp, i) if wsl else hlsl],
                               capture_output=True, text=True)
            if r.returncode != 0 or not os.path.isfile(obj):
                sys.exit("%s %s (%s): %s" % (name, entry, target, (r.stderr or r.stdout).strip()))
            code = open(obj, "rb").read()
            if code[:4] != b"DXBC":
                sys.exit("%s %s (%s): fxc wrote no DXBC" % (name, entry, target))
            var = "k_dxbc_%s_%d" % (set_name, i)
            body = ",\n".join("    " + ", ".join("0x%02X" % b for b in code[j:j + 16]) for j in range(0, len(code), 16))
            out.append("static const unsigned char %s[] = {\n%s\n};" % (var, body))
            table.append('    {"%s", "%s", %s, %s, sizeof %s},' % (entry, target, c_string(prefix), var, var))
    out.append("")
    out.append("static const DxbcBlob k_dxbc_%s_blobs[] = {\n%s\n};" % (set_name, "\n".join(table)))
    out.append("static const DxbcSet k_dxbc_%s = {%s_DXBC_SHA256, k_dxbc_%s_blobs, sizeof k_dxbc_%s_blobs / sizeof k_dxbc_%s_blobs[0]};" %
               (set_name, set_name.upper(), set_name, set_name, set_name))
    return "\n".join(out) + "\n"


def dxbc_stale(set_name, name):
    """without fxc: why the committed DXBC of a set does not fit its HLSL, or None when it does"""
    path = os.path.join(SHADERS, set_name + "_dxbc.inc")
    if not os.path.isfile(path):
        return "missing"
    m = re.search(r'#define %s_DXBC_SHA256 "([0-9a-f]{64})"' % set_name.upper(), open(path, encoding="utf-8").read())
    return None if m and m.group(1) == hlsl_text(name)[1] else "made from other HLSL"


def main():
    dxc = find_dxc()
    version = subprocess.run([dxc, "--version"], capture_output=True, text=True).stdout.strip().splitlines()
    out = ["// generated by tools/build_shaders.py from runtime/shaders/*.hlsl - do not edit",
           "// (%s)" % (version[0] if version else "dxc"), ""]
    table = []
    with tempfile.TemporaryDirectory() as tmp:
        for name, src, entry, stage, defines in SPIRV:
            spv = os.path.join(tmp, name + ".spv")
            # -HV 2018: vector && / || work per component, as with FXC, which compiles the same text for Direct3D 11
            cmd = [dxc, "-spirv", "-fspv-target-env=vulkan1.0", "-fvk-use-dx-layout", "-HV", "2018", "-O3", "-T", stage + "_6_0",
                   "-E", entry, "-Fo", spv, os.path.join(SHADERS, src)]
            for d in defines:
                cmd[1:1] = ["-D", d]
            r = subprocess.run(cmd, capture_output=True, text=True)
            if r.returncode != 0:
                sys.exit("%s (%s %s): %s" % (name, src, entry, (r.stderr or r.stdout).strip()))
            code = open(spv, "rb").read()
            words = struct.unpack("<%dI" % (len(code) // 4), code)
            body = ",\n".join("    " + ", ".join("0x%08X" % w for w in words[i:i + 8]) for i in range(0, len(words), 8))
            samplers, uniforms = reflect(name, stage, words)
            out.append("static const u32 k_spv_%s[] = {\n%s\n};" % (name, body))
            table.append('    {"%s", "%s", %s, k_spv_%s, sizeof k_spv_%s, %d, %d},' %
                         (name, entry, "true" if stage == "vs" else "false", name, name, samplers, uniforms))
    out.append("")
    out.append("// samplers: texture slots 0..n-1 (unused ones in between included); uniforms: uniform buffer slots")
    out.append("struct SpirvShader { const char* name; const char* entry; bool vertex; const u32* code; size_t size; int samplers, uniforms; };")
    out.append("static const SpirvShader k_spirv[] = {\n%s\n};" % "\n".join(table))
    files = [(os.path.join(SHADERS, "gpu_hlsl.inc"), hlsl_inc("gpu", "gpu.hlsl")),
             (os.path.join(SHADERS, "present_hlsl.inc"), hlsl_inc("present", "present.hlsl")),
             (os.path.join(ROOT, "runtime", "sdl", "shaders_spirv.inc"), "\n".join(out) + "\n")]
    fxc = find_fxc()
    warnings = []
    for set_name, name, shaders in DXBC:
        if fxc:
            files.append((os.path.join(SHADERS, set_name + "_dxbc.inc"), dxbc_inc(fxc, set_name, name, shaders)))
        else:
            why = dxbc_stale(set_name, name)
            if why:
                warnings.append("warning: runtime/shaders/%s_dxbc.inc is %s and fxc.exe is not here to remake it: the Windows "
                                "build stops until tools/build_shaders.py runs with the Windows SDK's fxc" % (set_name, why))
    changed = []
    for path, text in files:
        if write_if_changed(path, text):
            changed.append(os.path.relpath(path, ROOT))
    print("%d SPIR-V shaders, %s; %s" % (len(SPIRV), "%d DXBC shaders" % sum(len(s) for _, _, s in DXBC) if fxc else "no fxc: DXBC kept",
                                         ("updated " + ", ".join(changed)) if changed else "nothing changed"))
    for w in warnings:
        print(w)


if __name__ == "__main__":
    main()
