#!/usr/bin/env python3
"""Build duskbloods_game native executable from lifted C and host runtime."""
import argparse
import concurrent.futures
import os
import shutil
import subprocess
import sys
import time
import env
import build_vk
import re

def parse_args():
    env_opt = os.environ.get("BUILD_CHUNK_OPT", "O2").upper()
    default_chunk_opt = env_opt if env_opt in ("O1", "O2") else "O2"
    p = argparse.ArgumentParser(description="Compile and link duskbloods_game")
    p.add_argument("--work", default=env.WORK_DIR)
    p.add_argument("--host", default=str(env.REPO / "host"))
    p.add_argument("--jobs", "-j", type=int, default=12)
    p.add_argument("--force", action="store_true", help="Recompile all files")
    p.add_argument("--chunk-opt", choices=["O1", "O2", "o1", "o2"], default=default_chunk_opt,
                   help="Optimization level for lifted chunks: O2 (default, adds -march=x86-64-v3) or O1")
    p.add_argument("--dry-run", "-n", action="store_true", help="Print compilation commands without running them")
    return p.parse_args()

def compile_file(cmd, src, obj):
    t0 = time.time()
    # drop the old depfile first so a failed compile cannot leave a stale one behind
    try:
        os.remove(obj + ".d")
    except OSError:
        pass
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if res.returncode != 0:
        return False, src, res.stderr or res.stdout, time.time() - t0
    return True, src, None, time.time() - t0

def read_depfile(depfile):
    """Parse a Makefile-style depfile written by clang -MD -MF."""
    try:
        with open(depfile, "r") as f:
            text = f.read()
    except OSError:
        return None
    text = text.replace("\\\n", " ")
    if ":" not in text:
        return None
    text = text.split(":", 1)[1]
    text = text.replace("\\ ", "\x00")  # keep escaped spaces inside a path
    deps = []
    for dep in text.split():
        dep = dep.replace("\x00", " ")
        if len(dep) > 1 and dep[0] == '"' and dep[-1] == '"':
            dep = dep[1:-1]
        deps.append(dep)
    return deps


def needs_build(src, obj, force=False):
    """True when obj must be recompiled: source newer, object missing, depfile
    missing, or any header listed in the depfile missing or newer than obj."""
    if force or not os.path.exists(obj):
        return True
    if not os.path.exists(src) or os.path.getmtime(src) > os.path.getmtime(obj):
        return True
    depfile = obj + ".d"
    if not os.path.exists(depfile):
        return True
    obj_mt = os.path.getmtime(obj)
    for dep in read_depfile(depfile) or ():
        try:
            if os.path.getmtime(dep) > obj_mt:
                return True
        except OSError:
            return True
    return False


# ---- ENTRY_HOOK(addr) (host/hos.h:44-47): splice `if (entry_0x<addr>(c)) return;` into the lifted function --------
# The hook body is ordinary host code (the macro makes `int entry_0x<addr>(Ctx *c)`); build.py only has to call it at
# the function's entry. The chunk is copied to <build>/sa/gen_hooked/, the call is inserted there, and the copy is
# compiled under the original object name, so one chunk recompiles and the link order does not move.
ENTRY_HOOK_RE = re.compile(r"^\s*ENTRY_HOOK\(\s*(0x[0-9a-fA-F]{1,8})\s*\)")


def collect_entry_hooks(host_dirs):
    """{addr: "file:line"} for every ENTRY_HOOK(0x........) in the host sources (never in a header or a #define)."""
    hooks = {}
    for d in host_dirs:
        if not os.path.isdir(d):
            continue
        for f in sorted(os.listdir(d)):
            if not f.endswith(".c"):
                continue
            path = os.path.join(d, f)
            try:
                with open(path, errors="replace") as fh:
                    for i, line in enumerate(fh, 1):
                        if line.lstrip().startswith("#"):
                            continue
                        m = ENTRY_HOOK_RE.match(line)
                        if m:
                            addr = int(m.group(1), 16)
                            if addr in hooks:
                                sys.exit(f"ENTRY_HOOK(0x{addr:08x}): defined twice, {hooks[addr]} and {path}:{i}")
                            hooks[addr] = f"{path}:{i}"
            except OSError:
                continue
    return hooks


def locate_entry_functions(gen_dir, addrs):
    """{addr: (file, line)}: the one code_*.c that defines void f_<addr>(Ctx *...). Hard error on 0 or >1."""
    if not addrs:
        return {}
    pat = "^void f_(%s)\\(" % "|".join("%08x" % a for a in addrs)
    chunks = [os.path.join(gen_dir, f) for f in sorted(os.listdir(gen_dir))
              if f.startswith("code_") and f.endswith(".c")]
    r = subprocess.run(["grep", "-n", "-H", "-E", pat] + chunks, capture_output=True, text=True)
    found = {}
    for line in r.stdout.splitlines():
        path, _, rest = line.partition(":")
        num, _, body = rest.partition(":")
        m = re.match(r"void f_([0-9a-f]{8})\(", body)
        if m and body.rstrip().endswith("{"):        # (a definition: declarations end with ");")
            found.setdefault(int(m.group(1), 16), []).append((path, int(num)))
    out = {}
    for addr in addrs:
        hits = found.get(addr, [])
        if len(hits) != 1:
            sys.exit(f"ENTRY_HOOK(0x{addr:08x}): expected one definition of f_{addr:08x} in {gen_dir}, "
                     f"found {len(hits)}: {hits}")
        out[addr] = hits[0]
    return out


def build_hooked_chunks(gen_dir, hook_dir, hooks):
    """{chunk basename: spliced copy} for the chunks that carry an entry hook."""
    located = locate_entry_functions(gen_dir, sorted(hooks))
    os.makedirs(hook_dir, exist_ok=True)
    by_chunk = {}
    for addr, (path, line) in located.items():
        by_chunk.setdefault(path, []).append((addr, line))
    out = {}
    for path, entries in by_chunk.items():
        base = os.path.splitext(os.path.basename(path))[0]
        dst = os.path.join(hook_dir, base + ".c")
        stamp = "/* build.py v3: %s from %s (%d bytes) */" % (
            " ".join("ENTRY_HOOK(0x%08x)" % a for a, _ in sorted(entries)),
            os.path.basename(path), os.path.getsize(path))
        fresh = False
        try:
            with open(dst) as fh:
                fresh = fh.readline().rstrip("\n") == stamp and os.path.getmtime(dst) >= os.path.getmtime(path)
        except OSError:
            pass
        if not fresh:
            with open(path, errors="replace") as fh:
                lines = fh.read().splitlines(keepends=True)
            for addr, line in sorted(entries, reverse=True):      # (back to front: the line numbers stay valid)
                head = lines[line - 1]
                if not head.rstrip().endswith("{"):
                    sys.exit(f"ENTRY_HOOK(0x{addr:08x}): {path}:{line} is not a one-line function head: {head!r}")
                lines[line - 1:line] = ["int entry_0x%08x(Ctx *c);\n" % addr,
                                         head,
                                         "  if (entry_0x%08x(c)) return;\n" % addr]
            with open(dst, "w") as fh:
                fh.write(stamp + "\n")
                fh.writelines(lines)
            os.utime(dst)                                          # (newer than the .o: exactly this chunk rebuilds)
        out[base] = dst
        print(f"ENTRY_HOOK: {', '.join('0x%08x' % a for a, _ in sorted(entries))} -> {os.path.basename(dst)} "
              f"(from {os.path.basename(path)})")
    return out


def find_static_libatomic(pkg_libs):
    # Locate static libatomic.a from wt/env.sh toolchain; fail if missing, no store scans
    gcc_dir = os.environ.get("HOS_GCC_DIR", "/nix/store/rp1zq1p0rjfdg99rb2cfs14871y6cqaj-gcc-16.2.0")
    atomic_a = os.path.join(gcc_dir, "lib", "libatomic.a")
    if os.path.exists(atomic_a):
        return atomic_a
    if shutil.which("gcc"):
        try:
            r = subprocess.run(["gcc", "-print-file-name=libatomic.a"], capture_output=True, text=True)
            p = r.stdout.strip()
            if r.returncode == 0 and os.path.isabs(p) and os.path.exists(p):
                return p
        except Exception:
            pass
    for arg in pkg_libs:
        if arg.startswith("-L"):
            cand = os.path.join(arg[2:], "libatomic.a")
            if os.path.exists(cand):
                return cand
    raise RuntimeError(
        f"libatomic.a not found in toolchain ({atomic_a}). "
        "Source wt/env.sh or sync toolchain closures."
    )


TEXPOOL_FUNC = "void f_81c11d30("
TEXPOOL_ANCHOR = "recomp_store32_sp(c,c->x[31] + 480,c->x[8]);"


def build_texpool_extra_chunk(gen_dir, hook_dir, hooked=None):
    """{chunk basename: spliced copy} for the chunk that holds f_81c11d30: the texture-pool size knob.
    The call lands after the last of the 13 descriptor stores, inert unless HOS_TEXPOOL_EXTRA_MB is set."""
    src = text = None
    for f in sorted(os.listdir(gen_dir)):
        if not (f.startswith("code_") and f.endswith(".c")):
            continue
        p = os.path.join(gen_dir, f)
        with open(p, errors="replace") as fh:
            t = fh.read()
        if TEXPOOL_FUNC in t:
            base = os.path.splitext(f)[0]
            if hooked and base in hooked:   # (IN77) this chunk already carries an ENTRY_HOOK splice: splice into that
                p = hooked[base]            # copy, or the call is dropped from the object that is compiled (CR? 020)
                with open(p, errors="replace") as fh:
                    t = fh.read()
            src, text = p, t
            break
    if src is None:
        sys.exit("texpool knob: no chunk defines f_81c11d30 in %s" % gen_dir)
    lines = text.splitlines(keepends=True)
    heads = [i for i, l in enumerate(lines) if TEXPOOL_FUNC in l and l.rstrip().endswith("{")]  # definitions only
    if len(heads) != 1:
        sys.exit("texpool knob: %d definitions of f_81c11d30 in %s" % (len(heads), src))
    head = heads[0]
    end = next((i for i in range(head + 1, len(lines)) if lines[i].startswith("}")), len(lines))
    hits = [i for i in range(head, end) if TEXPOOL_ANCHOR in lines[i]]
    if len(hits) != 1:
        sys.exit("texpool knob: %d anchor lines, need exactly 1, in %s" % (len(hits), src))
    lines.insert(hits[0] + 1, "  hos_texpool_extra_splice(c);\n")
    base = os.path.splitext(os.path.basename(src))[0]
    os.makedirs(hook_dir, exist_ok=True)
    dst = os.path.join(hook_dir, base + ".c")
    inc_end = 0                                                            # (IN77) after the includes of either copy:
    for i in range(min(len(lines), 60)):                                   # a hooked copy starts with a stamp line, so
        if lines[i].startswith("#include"):                                # the old "skip leading #include" loop would
            inc_end = i + 1                                                # put the prototype above #include "a64.h"
    while inc_end < len(lines) and (lines[inc_end].startswith("#pragma") or lines[inc_end].strip() == ""):
        inc_end += 1
    with open(dst, "w") as fh:
        fh.write("/* texture-pool size knob in %s */\n" % os.path.basename(src))
        fh.writelines(lines[:inc_end])
        fh.write("void hos_texpool_extra_splice(Ctx *c);\n")
        fh.writelines(lines[inc_end:])
    print("texpool knob: f_81c11d30 -> %s (from %s, anchor at line %d)"
          % (os.path.basename(dst), os.path.basename(src), hits[0] + 1))
    return {base: dst}


JOBS_MEM_PER_JOB_GB = 1.8


def jobs_memcap(jobs, meminfo_path=None):
    """Clamp jobs to MemAvailable/1.8 GB when AFTERGLOW_JOBS_MEMCAP=1 (T75), like host_picker.jobs_for_mem."""
    if os.environ.get("AFTERGLOW_JOBS_MEMCAP", "0").strip().lower() in ("", "0", "false", "no", "off"):
        return jobs
    path = meminfo_path or os.environ.get("AFTERGLOW_MEMINFO", "/proc/meminfo")
    avail = None
    try:
        with open(path) as f:
            for line in f:
                if line.startswith("MemAvailable:"):
                    avail = int(line.split()[1]) / (1024 * 1024)
                    break
    except (OSError, ValueError):
        avail = None
    if avail is None:
        print(f"[build] jobs memcap: no MemAvailable in {path}, keeping -j {jobs}")
        return jobs
    cap = max(1, int((avail - 1) / JOBS_MEM_PER_JOB_GB))
    effective = max(1, min(jobs, cap))
    if effective != jobs:
        print(f"[build] jobs memcap: MemAvailable {avail:.1f} GB -> -j {effective} (requested {jobs})")
    return effective


def main():
    args = parse_args()
    args.jobs = jobs_memcap(args.jobs)
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'third_party', 'a64-kit', 'tools'))
    import toolchain
    win = toolchain.windows()
    import overload_check
    if not overload_check.check(args.host, args.work):
        print("Build stopped: fix the overload check above", file=sys.stderr)
        sys.exit(1)
    args.chunk_opt = args.chunk_opt.upper()
    gen_dir = os.path.join(args.work, "sa", "gen")
    build_dir = os.path.join(args.work, "sa", "build")
    # soft CPU write watch (A64_WRITE_TRACK), default on; AFTERGLOW_WRITE_TRACK=0 builds without it in obj_<opt>
    wt_flags = ["-DA64_WRITE_TRACK"] if os.environ.get("AFTERGLOW_WRITE_TRACK", "1") != "0" else []
    # FMA codegen changes every chunk object, so a nofma build needs its own obj dir: A64_FPX_FMA3=0
    # -> obj_O2_wt_nofma. Chunk flags only (host/gen sources never take -mfma).
    fma3_on = os.environ.get("A64_FPX_FMA3", "1") != "0"
    opt_tag = args.chunk_opt + ("_wt" if wt_flags else "") + ("" if fma3_on else "_nofma")
    obj_subdir = f"obj_win_{opt_tag}" if win else f"obj_{opt_tag}"
    obj_dir = os.path.join(build_dir, obj_subdir)
    if not args.dry_run:
        # Link legacy obj to obj_O1 when available to preserve seeded caches
        if opt_tag == "O1" and not os.path.exists(obj_dir) and os.path.exists(os.path.join(build_dir, "obj")):
            try:
                os.symlink("obj", obj_dir)
            except OSError:
                pass
        os.makedirs(obj_dir, exist_ok=True)
    exe_path = os.path.join(args.work, "duskbloods_game.exe" if win else "duskbloods_game")

    # ENTRY_HOOK(addr) (host/hos.h:44-47): a host function called at the entry of a lifted function. The chunk that
    # holds f_<addr> is copied under build/sa/gen_hooked and the call is spliced into the copy, so exactly that one
    # chunk recompiles (needs_build sees the copy) and the object name, hence the link order, is unchanged.
    hooked_chunks = {}
    entry_hooks = collect_entry_hooks([args.host, os.path.join(args.host, "posix")])
    if entry_hooks:
        hooked_chunks = build_hooked_chunks(gen_dir, os.path.join(build_dir, "gen_hooked"), entry_hooks)
    # pool-size knob in f_81c11d30 (host/hos_texpool.c), inert unless HOS_TEXPOOL_EXTRA_MB is set.
    hooked_chunks.update(build_texpool_extra_chunk(gen_dir, os.path.join(build_dir, "gen_texpool"), hooked_chunks))

    # Collect source files
    chunk_srcs = sorted([
        os.path.join(gen_dir, f) for f in os.listdir(gen_dir)
        if f.startswith("code_") and f.endswith(".c")
    ])
    gen_helper_srcs = [
        os.path.join(gen_dir, f) for f in [
            "a64_table.c", "a64_hooks.c", "a64_rt.c", "a64_suyu.c",
            "hos_image.c", "a64_stubs.c", "nvn2_exports.c"
        ]
        if os.path.exists(os.path.join(gen_dir, f))
    ]

    host_srcs = []
    for f in os.listdir(args.host):
        if f.endswith(".c"):
            host_srcs.append(os.path.join(args.host, f))
    posix_dir = os.path.join(args.host, "posix")
    if os.path.isdir(posix_dir):
        for f in os.listdir(posix_dir):
            if not f.endswith(".c"):
                continue
            if win and f not in ("display_sdl.c", "linux_stubs.c"):
                continue
            host_srcs.append(os.path.join(posix_dir, f))

    # C++: the vendored Kraken decoder and its C door (host/gparam_fx_ooz.cpp, third_party/ooz)
    host_cpp = []
    for f in sorted(os.listdir(args.host)):
        if f.endswith(".cpp"):
            host_cpp.append(os.path.join(args.host, f))
    ooz_dir = os.path.join(os.path.dirname(args.host), "third_party", "ooz")
    ooz_srcs = []
    if os.path.isdir(ooz_dir):
        for f in sorted(os.listdir(ooz_dir)):
            if f.endswith(".cpp"):
                ooz_srcs.append(os.path.join(ooz_dir, f))

    pkg_cflags = []
    pkg_libs = []
    # openssl is the host's TLS stack for nn::ssl (host/nn_ssl.c), the same "ssl"+"crypto" the SDK's ssl
    # service would have provided on the console
    win_sysroot = os.environ.get("RX_WIN_SYSROOT", "")
    if win and win_sysroot:
        pkg_cflags = [
            "-I" + os.path.join(win_sysroot, "include"),
            "-I" + os.path.join(win_sysroot, "include", "SDL2"),
            "-I" + os.path.join(win_sysroot, "include", "opus"),
        ]
        pkg_libs = [
            "-L" + os.path.join(win_sysroot, "lib"),
            "-lSDL2", "-lavcodec", "-lswscale", "-lswresample", "-lavutil", "-lopus", "-lssl", "-lcrypto",
        ]
    else:
        pkgs = ["sdl2", "libavcodec", "libswscale", "libswresample", "libavutil", "opus", "openssl"]
        try:
            r = subprocess.run(["pkg-config", "--cflags"] + pkgs,
                               capture_output=True, text=True, check=True)
            pkg_cflags = r.stdout.split()
            r = subprocess.run(["pkg-config", "--libs"] + pkgs,
                               capture_output=True, text=True, check=True)
            pkg_libs = r.stdout.split()
        except Exception as e:
            print(f"Warning: pkg-config failed: {e}", file=sys.stderr)
        # hos_sdl.c dlopens SDL3 first (window icon, newer input); its -L only becomes an rpath, nothing links it
        if not win and shutil.which("pkg-config"):
            r = subprocess.run(["pkg-config", "--libs-only-L", "sdl3"], capture_output=True, text=True)
            if r.returncode == 0:
                pkg_libs += r.stdout.split()

    win_cc = os.environ.get("RX_MINGW_CC") or (
        toolchain.find("clang") if toolchain.mingw() else (shutil.which("x86_64-w64-mingw32-clang") or "clang")
    )
    win_target = toolchain.native_target() if toolchain.mingw() else ["--target=x86_64-w64-mingw32", "-fms-extensions"]
    cc_bin = [win_cc] + win_target if win else ["clang"]
    win_cxx = os.environ.get("RX_MINGW_CXX") or (
        toolchain.find("clang++") if toolchain.mingw() else (shutil.which("x86_64-w64-mingw32-clang++") or "clang++")
    )
    cxx_bin = [win_cxx] + win_target if win else ["clang++"]   # (rc's ooz decoder is C++: it needs the Windows target too)

    all_jobs = []
    # 1. Chunks
    chunk_cflags = ["-O2", "-march=x86-64-v3"] if args.chunk_opt == "O2" else ["-O1"]
    chunk_cflags += [
        "-g0",
        "-fno-vectorize", "-fno-slp-vectorize",
        "-fno-unroll-loops",
        "-I" + gen_dir,
    ] + wt_flags
    if fma3_on:
        print("Build: A64_FPX_FMA3 enabled (-mfma -ffp-contract=off)")
        chunk_cflags += ["-mfma", "-ffp-contract=off"]
    for src in chunk_srcs:
        base = os.path.splitext(os.path.basename(src))[0]
        src = hooked_chunks.get(base, src)      # (ENTRY_HOOK: the spliced copy, same object name)
        o = os.path.join(obj_dir, base + ".o")
        cmd = cc_bin + chunk_cflags + [
            "-MD", "-MF", o + ".d",
            "-c", src, "-o", o
        ]
        all_jobs.append((cmd, src, o))

    # 2. Gen helpers
    for s in gen_helper_srcs:
        base = os.path.splitext(os.path.basename(s))[0]
        o = os.path.join(obj_dir, base + ".o")
        cmd = [
            *cc_bin, "-O1", "-g0",
            "-I" + gen_dir,
        ] + wt_flags + [
            "-MD", "-MF", o + ".d",
            "-c", s, "-o", o
        ]
        all_jobs.append((cmd, s, o))

    # 3. Host sources
    for s in host_srcs:
        base = os.path.splitext(os.path.basename(s))[0]
        if "posix" in s:
            base = "posix_" + base
        o = os.path.join(obj_dir, base + ".o")
        cmd = cc_bin + [
            "-O2", "-g0",
            "-I" + gen_dir,
            "-I" + args.host,
            *([] if win else ["-I" + os.path.join(args.host, "posix")]),
            "-I" + os.path.join(os.path.dirname(args.host), "third_party", "stb"),
            *(["-D_WIN32_WINNT=0x0A00"] if win else ["-D_GNU_SOURCE"]),
            build_vk.version_flag(os.path.dirname(os.path.abspath(args.host))),   # (the log's first line names the
            # same build the menu's header does: the host is <repo>/host)
        ] + wt_flags + pkg_cflags + [
            "-MD", "-MF", o + ".d",
            "-c", s, "-o", o
        ]
        all_jobs.append((cmd, s, o))

    # 4. C++ (the ooz decoder half): kraken.cpp carries its own main(), renamed so it does not clash
    for s_cpp in host_cpp + ooz_srcs:
        base = "cpp_" + os.path.splitext(os.path.basename(s_cpp))[0]
        o = os.path.join(obj_dir, base + ".o")
        cpp_cflags = ["-O2", "-g0", "-std=c++17", "-fno-exceptions", "-fno-rtti",
                      "-I" + ooz_dir, "-I" + args.host, "-I" + gen_dir]
        if s_cpp in ooz_srcs:
            cpp_cflags.append("-Dmain=ooz_vendored_main_unused")
        cmd = cxx_bin + cpp_cflags + wt_flags + [
            "-MD", "-MF", o + ".d",
            "-c", s_cpp, "-o", o
        ]
        all_jobs.append((cmd, s_cpp, o))

    # Filter needed compilations
    to_compile = []
    all_objs = []
    for cmd, s, o in all_jobs:
        all_objs.append(o)
        if needs_build(s, o, args.force):
            to_compile.append((cmd, s, o))

    if args.dry_run:
        print(f"Dry run ({args.chunk_opt}): {len(all_jobs)} targets, obj_dir={obj_dir}")
        for cmd, s, o in all_jobs:
            print(" ".join(cmd))
        return

    print(f"Total compilation targets: {len(all_jobs)} ({len(to_compile)} to rebuild, {len(all_jobs) - len(to_compile)} up-to-date)")

    if to_compile:
        t0 = time.time()
        completed = 0
        total = len(to_compile)
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
            futs = {ex.submit(compile_file, cmd, s, o): s for cmd, s, o in to_compile}
            for fut in concurrent.futures.as_completed(futs):
                ok, s, err, elap = fut.result()
                completed += 1
                bname = os.path.basename(s)
                if not ok:
                    print(f"\n[FAIL] {bname} failed ({elap:.1f}s):\n{err}", file=sys.stderr)
                    sys.exit(1)
                print(f"[{completed:3d}/{total:3d}] Compiled {bname:20s} in {elap:.1f}s")
        print(f"Compilation finished in {time.time() - t0:.1f}s")

    # Link executable
    print(f"Linking {exe_path} from {len(all_objs)} object files ({args.chunk_opt})...")
    rsp_path = os.path.join(build_dir, f"objs_{opt_tag}.rsp")
    with open(rsp_path, "w") as f:
        f.write("\n".join(f'"{o}"' for o in all_objs) + "\n")

    if win:
        res_path = write_win_icon(args.work, build_dir, toolchain)
        link_cmd = cc_bin + [
            "-fuse-ld=lld",
            "@" + rsp_path,
            *([res_path] if res_path else []),
        ] + pkg_libs + [
            "-Wl,-Bstatic", "-lpthread", "-Wl,-Bdynamic", "-lws2_32", "-lwinmm", "-lole32", "-lavrt", "-lbcrypt",
            "-lgdi32", "-luser32", "-lkernel32", "-ladvapi32", "-lshell32",
            "-o", exe_path
        ]
    else:
        rpaths = [f"-Wl,-rpath,{arg[2:]}" for arg in pkg_libs if arg.startswith("-L")]
        # Link libatomic.a statically from the fixed toolchain
        atomic_link = [find_static_libatomic(pkg_libs)]

        link_cmd = [
            "clang",
            "-fuse-ld=lld",
            "@" + rsp_path,
            "-lSDL2", "-lpthread", "-ldl", "-lm",
            # win32_posix.c and afterglow_vk.so find these through dlsym: unexported, pool imports failed on RADV and
            # input read the window as never focused and every key as up
            "-Wl,--export-dynamic-symbol=hos_posix_*",
        ] + atomic_link + pkg_libs + rpaths + [
            "-o", exe_path
        ]
    t_link = time.time()
    res = subprocess.run(link_cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if res.returncode != 0:
        # ld.lld deletes the output on a failed link: say so loudly, on stdout as well as stderr, and
        # name the usual cause. 98% of these are a shell without the toolchain (see $D/wt/env.sh).
        detail = (res.stderr or "") + (res.stdout or "")
        note = ""
        try:
            st = os.stat(exe_path)
            note = f"\nthe previous {os.path.basename(exe_path)} is still in place, unchanged since {time.strftime('%Y-%m-%d %H:%M:%S', time.localtime(st.st_mtime))}"
        except OSError:
            note = f"\n{os.path.basename(exe_path)} does not exist: nothing was produced"
        banner = (f"\n*** LINK FAILED ***  {os.path.basename(exe_path)} was NOT produced.{note}\n"
                  f"{detail.strip()}\n"
                  f"Hint: put clang, lld and pkg-config on PATH first (and "
                  f"LIBRARY_PATH); without lld the error is \"invalid linker name in argument '-fuse-ld=lld'\", "
                  f"without pkg-config it is '-lSDL2' or ffmpeg undefined symbols.\n"
                  f"Exit code 1.\n")
        print(banner, file=sys.stderr)
        print(banner)
        sys.exit(1)

    exe_size_mb = os.path.getsize(exe_path) / (1024 * 1024)
    print(f"Successfully linked {exe_path} ({exe_size_mb:.1f} MB) in {time.time() - t_link:.2f}s")
    if not win:
        write_icon(os.path.dirname(exe_path))


def write_win_icon(out_dir, build_dir, toolchain):
    """Embed afterglow.ico into the Windows executable via .rc -> .res."""
    ico = next((p for p in (os.path.join(build_dir, "afterglow.ico"), str(env.REPO / "branding" / "afterglow.ico"),
                            os.path.join(out_dir, "afterglow.ico")) if os.path.exists(p)), None)
    svg = str(env.REPO / "branding" / "afterglow-sigil.svg")
    if not ico and os.path.exists(svg) and shutil.which("magick"):
        ico = os.path.join(build_dir, "afterglow.ico")
        subprocess.run(["magick", "-background", "none", svg, "-define", "icon:auto-resize=256,128,64,48,32,16", ico])
        ico = ico if os.path.exists(ico) else None
    if not ico:
        print("Windows icon skipped: no branding/afterglow.ico, none in the work folder, and no magick to draw one")
        return None
    rc = os.path.join(build_dir, "afterglow.rc")
    res = os.path.join(build_dir, "afterglow.res")
    with open(rc, "w") as f:
        f.write(f'1 ICON "{ico.replace(os.sep, "/")}"\n')
    # llvm-mingw ships llvm-windres, which is llvm-rc under the windres name; -O coff is the object lld links as a resource
    for name in ("llvm-windres", "windres", "x86_64-w64-mingw32-windres", "llvm-rc"):
        tool = toolchain.find(name) if toolchain.mingw() else ""
        tool = tool if tool and os.path.isfile(tool) else shutil.which(name)
        if not tool:
            continue
        argv = [tool, "/fo", res, rc] if name == "llvm-rc" else [tool, "-O", "coff", "-o", res, rc]
        subprocess.run(argv, check=True)
        print(f"Windows icon: {ico} -> {os.path.basename(res)} ({os.path.getsize(res)} bytes) by {os.path.basename(tool)}")
        return res
    print("Windows icon skipped: no llvm-windres, windres or llvm-rc to compile the .rc")
    return None

def write_icon(out_dir):
    """afterglow.png beside the game: the window icon display_sdl.c loads (SDL 3.4+)."""
    svg = str(env.REPO / "branding" / "afterglow-sigil.svg")
    png = os.path.join(out_dir, "afterglow.png")
    if not os.path.exists(svg) or (os.path.exists(png) and os.path.getmtime(png) >= os.path.getmtime(svg)):
        return
    for tool in (["rsvg-convert", "-w", "256", "-h", "256", "-o", png, svg],
                 ["magick", "-background", "none", svg, "-resize", "256x256", png]):
        if shutil.which(tool[0]) and subprocess.run(tool).returncode == 0:
            print(f"Window icon: {png}")
            return
    print("Window icon skipped: needs rsvg-convert or magick on PATH")

if __name__ == "__main__":
    main()
