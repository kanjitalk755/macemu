# uae_cpu instruction test

Run on a Mac with Python 3 and Xcode's command line tools:

```sh
python3 tests/test_uae_cpu.py
```

It needs no ROM or disk image. It builds `uae_cpu` with `MacOSX/config.h`, in a
temporary folder that it removes afterwards, and runs what the Mac can run:

| Mac | Builds | Runs |
|---|---|---|
| Intel, or Apple Silicon with Rosetta 2 | `fpu_ieee` with long doubles, with the JIT | interpreter, JIT, JIT with `jitfpu` |
| | the same without the JIT | interpreter |
| Apple Silicon | `fpu_mpfr` (needs `brew install mpfr`) | interpreter |
| | `fpu_ieee` with doubles | interpreter |

Random instructions run with random registers and memory. The results are
compared with a small model in `uae_cpu_test.cpp`, written from Motorola's
*M68000 Family Programmer's Reference Manual*. The groups are `CAS`, `CAS2`,
`MOVES`, the bit field instructions, the exception frames of `TRAPcc`, `TRAPV`
and `DIVU.L`/`DIVS.L`, and `FSCALE`. Every case runs 30 times, so that the JIT
compiles it; the last lines say how many cases it did compile.

Options:

- `--cases N`: cases for each group (default 500)
- `--seed N`: other random numbers
- `--source FOLDER`: test another macemu folder, such as one without a fix

The exit code is 0 if everything passes. With code that has faults, some cases
can crash or hang. They run in child processes, so the test counts them as wrong
and goes on.
