#!/usr/bin/env python3
"""Builds uae_cpu as the Mac version of Basilisk II does and checks 68k
instructions in the interpreter and the JIT. See README.uae-cpu.md."""
import argparse
import os
import platform
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
CC = os.environ.get("CC", "clang")
CXX = os.environ.get("CXX", "clang++")
CORE = ["basilisk_glue", "memory", "newcpu", "readcpu"]

# name, processor, FPU core, JIT, definitions, how to run it
INTEL = [
    ("x86_64, JIT build, fpu_ieee (long double)", "x86_64", "fpu_ieee", True,
     ["-DCPU_x86_64", "-DJIT", "-DUSE_JIT=1"], ["interp", "jit", "jitfpu"]),
    ("x86_64, no JIT, fpu_ieee (long double)", "x86_64", "fpu_ieee", False,
     ["-DCPU_x86_64"], ["interp"]),
]
ARM = [
    ("arm64, fpu_mpfr", "arm64", "fpu_mpfr", False, [], ["interp"]),
    # config.h takes fpu_ieee where CPU_x86_64 is defined
    ("arm64, fpu_ieee (double)", "arm64", "fpu_ieee", False, ["-DCPU_x86_64"], ["interp"]),
]


def run(*command, **options):
    command = [str(c) for c in command]
    done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, **options)
    if done.returncode:
        raise RuntimeError(" ".join(command) + "\n" + done.stdout)
    return done.stdout


def generate(src, gen):
    """The steps of MacOSX/Makefile.gencpu, for this computer."""
    cpu = src / "uae_cpu"
    flags = ["-w", "-DUSE_XCODE=1", "-DUSE_JIT_FPU", f"-I{src}/MacOSX", f"-I{cpu}", f"-I{src}/Unix"]
    run(CC, *flags, "-o", gen / "build68k", cpu / "build68k.c")
    with open(cpu / "table68k") as table:
        (gen / "defs68k.c").write_text(run(gen / "build68k", stdin=table))
    run(CC, *flags, "-c", "-o", gen / "defs68k.o", gen / "defs68k.c")
    run(CXX, *flags, "-c", "-o", gen / "readcpu.o", cpu / "readcpu.cpp")
    for name, source in ("gencpu", cpu / "gencpu.c"), ("gencomp", cpu / "compiler" / "gencomp.c"):
        run(CC, *flags, "-c", "-o", gen / f"{name}.o", source)
        run(CXX, "-o", gen / name, gen / "defs68k.o", gen / "readcpu.o", gen / f"{name}.o")
        run(gen / name, cwd=gen)


def build(src, gen, out, config, pool, brew):
    _, arch, fpu, jit, defines, _ = config
    cpu = src / "uae_cpu"
    out.mkdir()
    flags = ["-arch", arch, "-O3", "-fwrapv", "-w", "-DUSE_XCODE=1", "-DHAVE_CONFIG_H", *defines, f"-I{gen}"]
    flags += [f"-I{src}/{d}" for d in ("MacOSX", "Unix", "include", "CrossPlatform", "uae_cpu", "slirp")]
    link = []
    if fpu == "fpu_mpfr":
        flags.append(f"-I{brew}/include")
        link = [f"-L{brew}/lib", "-lmpfr", "-lgmp"]
    sources = [HERE / "uae_cpu_test.cpp", src / "CrossPlatform" / "vm_alloc.cpp", cpu / "fpu" / f"{fpu}.cpp"]
    sources += [cpu / f"{n}.cpp" for n in CORE] + [gen / "cpuemu.cpp", gen / "cpustbl.cpp", gen / "defs68k.c"]
    if jit:
        # uae_cpu_test.cpp includes compemu_support.cpp
        sources += [cpu / "compiler" / "compemu_fpp.cpp"]
        sources += [gen / f"{n}.cpp" for n in ("compemu", "compstbl", "cpuemu_nf", "cpustbl_nf")]
        link += ["-Wl,-no_pie", "-pagezero_size", "0x1000"]
    objects = [out / f"{s.stem}.o" for s in sources]
    jobs = [pool.submit(run, CC if s.suffix == ".c" else CXX, *flags, "-c", "-o", o, s)
            for s, o in zip(sources, objects)]
    for job in jobs:
        job.result()
    run(CXX, "-arch", arch, "-o", out / "test", *objects, *link)
    return out / "test"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cases", type=int, default=500, help="cases for each group of instructions (default 500)")
    parser.add_argument("--seed", type=int, default=1, help="seed for the random numbers (default 1)")
    parser.add_argument("--source", type=Path, default=HERE.parent, help="another macemu folder to test")
    options = parser.parse_args()
    if sys.platform != "darwin":
        print("SKIP: this test builds with MacOSX/config.h, so it needs a Mac")
        return 0
    configs, brew = list(INTEL), None
    try:
        arm = subprocess.run(["sysctl", "-n", "hw.optional.arm64"], capture_output=True, text=True).stdout.strip() == "1"
    except OSError:
        arm = platform.machine() == "arm64"
    if arm:
        if subprocess.run(["arch", "-x86_64", "/usr/bin/true"], capture_output=True).returncode:
            print("SKIP: x86_64 (Rosetta isn't installed)")
            configs = []
        brew = next((d for d in ("/opt/homebrew", "/usr/local") if Path(d, "include/mpfr.h").exists()), None)
        if not brew:
            print("SKIP: arm64, fpu_mpfr (needs: brew install mpfr)")
        configs = [c for c in ARM if brew or c[2] != "fpu_mpfr"] + configs
    src = options.source.resolve() / "BasiliskII" / "src"
    failed = False
    with tempfile.TemporaryDirectory(prefix="uae-cpu-test-") as temporary:
        work = Path(temporary)
        with ThreadPoolExecutor(os.cpu_count() or 2) as pool:
            generate(src, work)
            for number, config in enumerate(configs):
                test = build(src, work, work / str(number), config, pool, brew)
                for mode in config[5]:
                    print(f"{config[0]}: {mode}", flush=True)
                    result = subprocess.run([str(test), mode, str(options.cases), str(options.seed)]).returncode
                    failed |= result != 0
                    if result not in (0, 1):
                        print(f"  the test program ended with {result}")
    print("FAIL" if failed else "PASS")
    return int(failed)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except RuntimeError as error:
        sys.exit(f"build failed: {error}")
