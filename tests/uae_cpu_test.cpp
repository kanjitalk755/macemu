/*
 *  uae_cpu_test.cpp - Checks 68k instructions of uae_cpu, in the interpreter
 *  and in the JIT, against a small model written from Motorola's M68000
 *  Family Programmer's Reference Manual
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 */

/*
 * test_uae_cpu.py builds and runs this. By itself:
 *   uae_cpu_test interp|jit|jitfpu [cases per group] [seed]
 *
 * Every case is a block of 68k code with a random instruction. It runs 30
 * times with random registers and memory, so the JIT compiles it. In half of
 * the cases the next instruction reads the flags; in the others it overwrites
 * them, for which the JIT takes the "noflags" handlers.
 */
#include "sysdeps.h"
#include <math.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/time.h>
#include "vm_alloc.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "emul_op.h"
#include "m68k.h"
#include "memory.h"
#include "readcpu.h"
#include "newcpu.h"
#include "fpu/fpu.h"
#if USE_JIT
/* The JIT's code reaches its block info by 32-bit addresses. malloc() can
 * give higher ones (macOS 27 with Rosetta does), so take low memory for it. */
static void *low_malloc(size_t n)
{
	static char *p, *end;
	n = (n + 15) & ~(size_t)15;
	if (!p) { p = (char *)vm_acquire(16 << 20, VM_MAP_DEFAULT | VM_MAP_32BIT); end = p + (16 << 20); }
	if (p == (char *)VM_MAP_FAILED || p + n > end || (uintptr)end > 0x7fffffff) { fprintf(stderr, "no low memory\n"); _exit(8); }
	p += n;
	return p - n;
}
#define malloc low_malloc
#define free(p) ((void)(p))
#include "compiler/compemu_support.cpp"	/* to look at its block info */
#undef malloc
#undef free
#endif
#undef abort

int CPUType = 4, FPUType = 1;
bool CPUIs68060 = false, TwentyFourBitAddressing = false;
uint32 InterruptFlags = 0;
uint16 emulated_ticks = 30000;
uint16 ROMVersion = 0x067c;
uint8 *ScratchMem;
static bool use_jit, use_jitfpu;
void cpu_do_check_ticks(void) { emulated_ticks = 30000; }
void EmulOp(uint16, M68kRegisters *) {}
void idle_resume(void) {}
void QuitEmulator(void) { _exit(9); }
const char *PrefsFindString(const char *, int) { return 0; }
bool PrefsFindBool(const char *n)
{
	return !strcmp(n, "jit") ? use_jit : !strcmp(n, "jitfpu") ? use_jitfpu :
	       !strcmp(n, "jitlazyflush") || !strcmp(n, "jitinline");
}
int32 PrefsFindInt32(const char *n) { return !strcmp(n, "jitcachesize") ? 8192 : 0; }
extern bool quit_program;

typedef uint32_t u32; typedef int32_t s32; typedef uint64_t u64;
enum { RAM = 16 << 20, DATA = 0x20000, DLEN = 2048, SLOT = 0x30000,
       STACK = 0x40000, HANDLER = 0x48000, CODE = 0x100000, ITER = 30 };

static u64 rs;
static u32 rnd(void)
{
	rs += 0x9e3779b97f4a7c15ull;
	u64 z = rs; z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
	return (u32)((z ^ (z >> 31)) >> 16);
}
static u32 pick(u32 n) { return rnd() % n; }
static s32 between(s32 a, s32 b) { return a + (s32)pick(b - a + 1); }

struct St { u32 d[8], a[8]; u32 ccr; uint8_t m[DLEN]; };
enum { CF = 1, VF = 2, ZF = 4, NF = 8, XF = 16 };

static u32 rd(St &s, u32 ad, int sz) { u32 v = 0; for (int i = 0; i < sz; i++) v = v << 8 | s.m[ad - DATA + i]; return v; }
static void wr(St &s, u32 ad, int sz, u32 v) { for (int i = 0; i < sz; i++) s.m[ad - DATA + i] = v >> (8 * (sz - 1 - i)); }
static u32 szmask(int sz) { return sz == 4 ? ~0u : (1u << (sz * 8)) - 1; }
static u32 sext(u32 v, int sz) { return sz == 1 ? (u32)(s32)(int8_t)v : sz == 2 ? (u32)(s32)(int16_t)v : v; }
static void merge(u32 &r, u32 v, int sz) { r = (r & ~szmask(sz)) | (v & szmask(sz)); }
static void cmpflags(St &s, u32 src, u32 dst, int sz)	/* dst - src */
{
	u32 k = szmask(sz), top = 1u << (sz * 8 - 1);
	src &= k; dst &= k;
	u32 r = (dst - src) & k;
	s.ccr = (s.ccr & XF) | (r & top ? NF : 0) | (r ? 0 : ZF) |
	        ((dst ^ src) & (dst ^ r) & top ? VF : 0) | (src > dst ? CF : 0);
}

/* ---- a case ---- */
enum Group { G_CAS, G_CAS2, G_MOVES, G_BFREG, G_BFMEM, G_TRAP, G_DIVL, G_FSCALE, G_FSCALEBIG, GROUPS };
static const char *gname[] = { "CAS", "CAS2", "MOVES", "BFxxx Dn", "BFxxx memory",
	"TRAPcc/TRAPV", "DIVU.L/DIVS.L", "FSCALE", "FSCALE by 2^14 up" };

struct Case {
	int g, n; unsigned w[16]; bool live;
	int sz, mode, ar, ix, ixl, ixs, disp;	/* the operand */
	int kind, r1, r2, r3, r4, r5, r6, r7;
	bool off_reg, wid_reg; int off, wid;
};

/* An operand in memory: the mode's bits, extension words, address. */
static unsigned ea_make(Case &c, bool incdec)
{
	static const int with[] = { 2, 3, 4, 5, 6, 16, 7 }, without[] = { 2, 5, 6, 16, 7 };
	c.mode = incdec ? with[pick(7)] : without[pick(5)];
	c.ar = pick(4); c.ix = 6; c.ixl = pick(2); c.ixs = pick(4); c.disp = between(-60, 60);
	switch (c.mode) {
	case 7: return 071;			/* abs.l */
	case 16: return 060 | c.ar;
	default: return c.mode << 3 | c.ar;
	}
}
static void ea_words(Case &c)
{
	switch (c.mode) {
	case 5: c.w[c.n++] = c.disp & 0xffff; break;
	case 6: c.w[c.n++] = c.ix << 12 | c.ixl << 11 | c.ixs << 9 | (c.disp & 0xff); break;
	case 16: c.w[c.n++] = c.ix << 12 | c.ixl << 11 | c.ixs << 9 | 0x120; c.w[c.n++] = c.disp & 0xffff; break;
	case 7: c.w[c.n++] = DATA >> 16; c.w[c.n++] = (DATA & 0xffff) + 1024 + c.disp; break;
	}
}
static u32 ea_addr(Case &c, St &s)
{
	u32 x = s.d[c.ix];
	if (!c.ixl) x = (u32)(s32)(int16_t)x;
	x <<= c.ixs;
	switch (c.mode) {
	case 2: return s.a[c.ar];
	case 3: { u32 r = s.a[c.ar]; s.a[c.ar] += c.sz; return r; }
	case 4: return s.a[c.ar] -= c.sz;
	case 5: return s.a[c.ar] + c.disp;
	case 6: case 16: return s.a[c.ar] + x + c.disp;
	default: return DATA + 1024 + c.disp;
	}
}

static int cc_true(int cc, u32 f)
{
	int C = f & CF, V = !!(f & VF), Z = f & ZF, N = !!(f & NF), r;
	switch (cc >> 1) {
	case 0: r = 1; break;
	case 1: r = !C && !Z; break;
	case 2: r = !C; break;
	case 3: r = !Z; break;
	case 4: r = !V; break;
	case 5: r = !N; break;
	case 6: r = N == V; break;
	default: r = N == V && !Z; break;
	}
	return cc & 1 ? !r : r;
}

static void make(Case &c, int g)
{
	memset(&c, 0, sizeof c);
	c.g = g; c.live = pick(2); c.sz = 1 << pick(3);
	c.r1 = pick(6); c.r2 = pick(6); c.r3 = pick(6); c.r4 = pick(6);
	switch (g) {
	case G_CAS: {
		static const int op[] = { 0, 0x0ac0, 0x0cc0, 0, 0x0ec0 };
		unsigned e = ea_make(c, true);
		c.w[c.n++] = op[c.sz] | e;
		c.w[c.n++] = c.r2 << 6 | c.r1;		/* Du = r2, Dc = r1 */
		ea_words(c);
		break; }
	case G_CAS2:
		if (c.sz == 1) c.sz = 2;
		c.w[c.n++] = c.sz == 2 ? 0x0cfc : 0x0efc;
		c.kind = pick(3);			/* which of Rn1, Rn2 are Dn */
		c.w[c.n++] = (c.kind == 1 ? 0x7000 : 0x8000) | c.r3 << 6 | c.r1;
		c.w[c.n++] = (c.kind == 2 ? 0x7000 : 0x9000) | c.r4 << 6 | c.r2;
		break;
	case G_MOVES: {
		unsigned e = ea_make(c, true);
		c.kind = pick(2);			/* 1: to memory */
		c.r2 = pick(3) == 0;			/* An */
		if (c.r2) c.r1 = 4 + pick(2);
		c.w[c.n++] = 0x0e00 | (c.sz >> 1) << 6 | e;
		c.w[c.n++] = c.r2 << 15 | c.r1 << 12 | c.kind << 11;
		ea_words(c);
		break; }
	case G_BFREG: case G_BFMEM: {
		c.kind = pick(8); c.sz = 4;
		unsigned e = g == G_BFREG ? (unsigned)c.r2 : ea_make(c, false);
		c.off_reg = pick(2); c.wid_reg = pick(2); c.off = pick(32); c.wid = pick(32);
		if (c.off_reg) c.off = c.r3;
		if (c.wid_reg) c.wid = c.r4;
		c.w[c.n++] = 0xe8c0 | c.kind << 8 | e;
		c.w[c.n++] = c.r1 << 12 | c.off_reg << 11 | c.off << 6 | c.wid_reg << 5 | c.wid;
		if (g == G_BFMEM) ea_words(c);
		break; }
	case G_TRAP:
		c.kind = pick(17); c.sz = 2 + pick(3);
		if (c.kind == 16) c.w[c.n++] = 0x4e76;
		else {
			c.w[c.n++] = 0x50f8 | c.kind << 8 | c.sz;
			/* 2: a word follows, 3: a long, 4: nothing */
			for (int i = c.sz == 4 ? 0 : c.sz - 1; i > 0; i--) c.w[c.n++] = rnd() & 0xffff;
		}
		break;
	case G_DIVL: {
		c.sz = 4; c.kind = pick(2); c.r5 = pick(3) == 0;	/* from Dn */
		unsigned e = c.r5 ? (unsigned)c.r3 : ea_make(c, true);
		c.w[c.n++] = 0x4c40 | e;
		c.w[c.n++] = c.r1 << 12 | c.kind << 11 | c.r2;		/* Dq = r1, Dr = r2, 32 bits */
		if (!c.r5) ea_words(c);
		break; }
	case G_FSCALE: case G_FSCALEBIG:
		c.live = false;
		c.w[c.n++] = 0xf210; c.w[c.n++] = 0x5480;	/* FMOVE.D (A0),FP1 */
		c.w[c.n++] = 0xf211; c.w[c.n++] = 0x5500;	/* FMOVE.D (A1),FP2 */
		c.w[c.n++] = 0xf200; c.w[c.n++] = 0x0526;	/* FSCALE FP1,FP2 */
		c.w[c.n++] = 0xf212; c.w[c.n++] = 0x7500;	/* FMOVE.D FP2,(A2) */
		break;
	}
}

static void state(Case &c, St &s)
{
	for (int i = 0; i < 8; i++) s.d[i] = rnd() ^ rnd() << 13;
	for (int i = 0; i < DLEN; i++) s.m[i] = rnd();
	for (int i = 0; i < 4; i++) s.a[i] = DATA + 600 + i * 192 + 2 * pick(64);
	s.a[4] = rnd(); s.a[5] = rnd(); s.a[6] = rnd(); s.a[7] = STACK;
	s.ccr = pick(32);
	s.d[6] = between(-20, 20);
	if (pick(2)) s.d[6] = (s.d[6] & 0xffff) | (c.ixl ? s.d[6] & 0xffff0000 : rnd() << 16);
	St t = s;
	switch (c.g) {
	case G_CAS: {
		u32 ad = ea_addr(c, t);
		if (pick(2)) merge(s.d[c.r1], rd(s, ad, c.sz), c.sz);
		break; }
	case G_CAS2: {
		s.d[7] = DATA + 1600;
		u32 a1 = c.kind == 1 ? s.d[7] : s.a[0], a2 = c.kind == 2 ? s.d[7] : s.a[1];
		if (pick(4)) merge(s.d[c.r1], rd(s, a1, c.sz), c.sz);
		if (pick(4)) merge(s.d[c.r2], rd(s, a2, c.sz), c.sz);
		break; }
	case G_BFREG: case G_BFMEM:
		if (c.g == G_BFMEM && c.off_reg) s.d[c.r3] = between(-200, 200);
		if (c.g == G_BFREG && pick(4) == 0) s.d[c.r2] = 0;
		if (pick(4) == 0) s.d[c.r1] = c.off_reg && c.r1 == c.r3 ? s.d[c.r1] : s.d[c.r1] & 0xffffff00;
		break;
	case G_DIVL: {
		u32 v = pick(2) ? 0 : 1 + pick(100000);
		if (c.r5) s.d[c.r3] = v; else wr(s, ea_addr(c, t), 4, v);
		if (s.d[c.r1] == 0x80000000) s.d[c.r1]++;
		break; }
	case G_FSCALE: case G_FSCALEBIG: {
		double k = c.g == G_FSCALE ? between(-2200, 2200) / (pick(2) ? 1.0 : 100.0)
		                           : (pick(2) ? 1 : -1) * (pick(2) ? between(16384, 40000) : ldexp(1 + pick(1000) / 1000.0, between(16, 1000)));
		static const double sp[] = { 0.0, -0.0, 1.0, -1.5, INFINITY, -INFINITY };
		double x = pick(4) ? ldexp((s32)rnd() * 1.0 + rnd() / 4294967296.0, between(-900, 900)) : sp[pick(6)];
		u64 b; memcpy(&b, &k, 8); wr(s, s.a[0], 4, b >> 32); wr(s, s.a[0] + 4, 4, (u32)b);
		memcpy(&b, &x, 8); wr(s, s.a[1], 4, b >> 32); wr(s, s.a[1] + 4, 4, (u32)b);
		break; }
	}
}

/* What the manual says. Returns the exception it takes, or 0. */
static int model(Case &c, St &s)
{
	const St o = s;
	switch (c.g) {
	case G_CAS: {
		u32 ad = ea_addr(c, s), v = rd(s, ad, c.sz);
		cmpflags(s, o.d[c.r1], v, c.sz);
		if (s.ccr & ZF) wr(s, ad, c.sz, o.d[c.r2]); else merge(s.d[c.r1], v, c.sz);
		return 0; }
	case G_CAS2: {
		u32 a1 = c.kind == 1 ? s.d[7] : s.a[0], a2 = c.kind == 2 ? s.d[7] : s.a[1];
		u32 v1 = rd(s, a1, c.sz), v2 = rd(s, a2, c.sz);
		cmpflags(s, o.d[c.r1], v1, c.sz);
		if (s.ccr & ZF) cmpflags(s, o.d[c.r2], v2, c.sz);
		if (s.ccr & ZF) { wr(s, a1, c.sz, o.d[c.r3]); wr(s, a2, c.sz, o.d[c.r4]); }
		else if (CPUType >= 4) { merge(s.d[c.r2], v2, c.sz); merge(s.d[c.r1], v1, c.sz); }
		else { merge(s.d[c.r1], v1, c.sz); merge(s.d[c.r2], v2, c.sz); }
		return 0; }
	case G_MOVES: {
		u32 ad = ea_addr(c, s);
		if (c.kind) wr(s, ad, c.sz, c.r2 ? o.a[c.r1] : o.d[c.r1]);
		else if (c.r2) s.a[c.r1] = sext(rd(s, ad, c.sz), c.sz);
		else merge(s.d[c.r1], rd(s, ad, c.sz), c.sz);
		return 0; }
	case G_BFREG: case G_BFMEM: {
		s32 off = c.off_reg ? (s32)o.d[c.r3] : c.off;
		int wid = (((c.wid_reg ? o.d[c.r4] : c.wid) - 1) & 31) + 1;
		u32 ad = 0, f = 0;
		if (c.g == G_BFMEM) ad = ea_addr(c, s);
		/* one bit at a time */
		for (int pass = 0; pass < 2; pass++) {
			u32 ins = c.kind == 2 ? ~f : c.kind == 4 ? 0 : c.kind == 6 ? ~0u : o.d[c.r1];
			if (pass && !(c.kind == 2 || c.kind == 4 || c.kind >= 6)) break;
			for (int i = 0; i < wid; i++) {
				u32 bit = ins >> (wid - 1 - i) & 1;
				if (c.g == G_BFREG) {
					int b = 31 - (((u32)off + (u32)i) & 31);
					if (!pass) f = f << 1 | (s.d[c.r2] >> b & 1);
					else s.d[c.r2] = (s.d[c.r2] & ~(1u << b)) | bit << b;
				} else {
					s32 p = off + i;
					uint8_t &y = s.m[ad - DATA + (p >> 3)]; int b = 7 - (p & 7);
					if (!pass) f = f << 1 | (y >> b & 1);
					else y = (y & ~(1 << b)) | bit << b;
				}
			}
		}
		if (c.kind == 7) f = wid == 32 ? o.d[c.r1] : o.d[c.r1] & ((1u << wid) - 1);
		s.ccr = (s.ccr & XF) | (f >> (wid - 1) & 1 ? NF : 0) | (f ? 0 : ZF);
		if (c.kind == 1) s.d[c.r1] = f;
		if (c.kind == 3) s.d[c.r1] = (u32)((s32)(f << (32 - wid)) >> (32 - wid));
		if (c.kind == 5) { int i = 0; while (i < wid && !(f >> (wid - 1 - i) & 1)) i++; s.d[c.r1] = (u32)off + (u32)i; }
		return 0; }
	case G_TRAP:
		return (c.kind == 16 ? !!(s.ccr & VF) : cc_true(c.kind, s.ccr)) ? 7 : 0;
	case G_DIVL: {
		u32 v = c.r5 ? s.d[c.r3] : rd(s, ea_addr(c, s), 4), q = s.d[c.r1];
		if (!v) return 5;
		u32 r;
		if (c.kind) { r = (u32)((s32)q % (s32)v); q = (u32)((s32)q / (s32)v); } else { r = q % v; q /= v; }
		s.d[c.r2] = r; s.d[c.r1] = q;		/* Dq wins where they are one */
		s.ccr = (s.ccr & XF) | (q >> 31 ? NF : 0) | (q ? 0 : ZF);
		return 0; }
	default: {
		u64 b = (u64)rd(s, s.a[0], 4) << 32 | rd(s, s.a[0] + 4, 4); double k, x;
		memcpy(&k, &b, 8);
		b = (u64)rd(s, s.a[1], 4) << 32 | rd(s, s.a[1] + 4, 4); memcpy(&x, &b, 8);
		x = ldexp(x, k > 99999 ? 99999 : k < -99999 ? -99999 : (int)k);
		memcpy(&b, &x, 8); wr(s, s.a[2], 4, b >> 32); wr(s, s.a[2] + 4, 4, (u32)b);
		return 0; }
	}
}

struct Shared { int next, checks, failed[GROUPS], done[GROUPS], shown[GROUPS], compiled, cases; int cur; };
static Shared *sh;
static Case cs;

static void say(const char *what, u32 got, u32 want, int it)
{
	if (sh->shown[cs.g]++ >= 2) return;
	printf("    %-14s", gname[cs.g]);
	for (int i = 0; i < cs.n; i++) printf(" %04x", cs.w[i]);
	printf(" (%s): %s %08x, not %08x [run %d]\n", cs.live ? "flags used" : "flags unused", what, got, want, it);
	fflush(stdout);
}
#define CHECK(what, got, want) do { u32 g_ = (got), w_ = (want); if (g_ != w_) { say(what, g_, w_, it); return false; } } while (0)

static bool run_case(int number)
{
	u32 code = CODE + number * 64, p = code;
	for (int i = 0; i < cs.n; i++, p += 2) put_word(p, cs.w[i]);
	if (cs.live) { put_word(p, 0x42f9); put_long(p + 2, SLOT); p += 6; }	/* MOVE CCR,SLOT */
	else { put_word(p, 0x44fc); put_word(p + 2, 0); p += 4; }		/* MOVE #0,CCR */
	put_word(p, 0x33fc); put_word(p + 2, 0x600d); put_long(p + 4, SLOT + 4); p += 8;
	while (p < code + 64) { put_word(p, M68K_EXEC_RETURN); p += 2; }

	for (int it = 0; it < ITER; it++) {
		St s; state(cs, s);
		for (int i = 0; i < 8; i++) { m68k_dreg(regs, i) = s.d[i]; m68k_areg(regs, i) = s.a[i]; }
		for (int i = 0; i < DLEN; i++) put_byte(DATA + i, s.m[i]);
		put_long(SLOT, 0xdeaddead); put_long(SLOT + 4, 0xdeaddead);
		regs.sr = 0x2700 | s.ccr; MakeFromSR();
		m68k_setpc(code); fill_prefetch_0();
		quit_program = false;
#if USE_JIT
		if (use_jit) m68k_compile_execute(); else
#endif
		m68k_execute();
		u32 ccr0 = s.ccr;
		int ex = model(cs, s);
		char nm[8];
		if (ex) {
			u32 sp = m68k_areg(regs, 7);
			CHECK("A7 after the exception", sp, STACK - 12);
			if (ex == 7) CHECK("CCR in the frame", get_word(sp) & 31, ccr0);
			CHECK("next PC in the frame", get_long(sp + 2), code + cs.n * 2);
			CHECK("format in the frame", get_word(sp + 6), 0x2000 + ex * 4);
			CHECK("instruction address in the frame", get_long(sp + 8), code);
			continue;
		}
		CHECK("the next instruction didn't run", get_word(SLOT + 4), 0x600d);
		if (cs.live) CHECK("CCR", get_word(SLOT), s.ccr);
		for (int i = 0; i < 8; i++) {
			snprintf(nm, sizeof nm, "D%d", i); CHECK(nm, m68k_dreg(regs, i), s.d[i]);
			snprintf(nm, sizeof nm, "A%d", i); CHECK(nm, m68k_areg(regs, i), s.a[i]);
		}
		for (int i = 0; i < DLEN; i += 4) {
			char t[24]; snprintf(t, sizeof t, "memory at %x", DATA + i);
			CHECK(t, get_long(DATA + i), rd(s, DATA + i, 4));
		}
	}
#if USE_JIT
	if (use_jit) {
		blockinfo *bi = get_blockinfo_addr((void *)get_real_address(code));
		if (bi && bi->optlevel > 0) sh->compiled++;
	}
#endif
	return true;
}

/* Ends a child that crashed or hung without a macOS crash report. */
static void crashed(int sig) { _exit(128 + sig); }

int main(int argc, char **argv)
{
	const char *mode = argc > 1 ? argv[1] : "interp";
	int per = argc > 2 ? atoi(argv[2]) : 500;
	if (per < 1 || per > 20000) { printf("1 to 20000 cases\n"); return 2; }
	u64 seed = argc > 3 ? atoi(argv[3]) : 1;
	use_jit = !strncmp(mode, "jit", 3); use_jitfpu = !strcmp(mode, "jitfpu");
#if !USE_JIT
	if (use_jit) { printf("built without the JIT\n"); return 2; }
#endif
	vm_init();
	uint8 *mem = (uint8 *)vm_acquire(RAM + 0x100000, VM_MAP_DEFAULT | VM_MAP_32BIT);
	if (mem == VM_MAP_FAILED) { printf("no memory\n"); return 2; }
	MEMBaseDiff = (uintptr)mem;
	RAMBaseHost = mem; RAMSize = RAM; ROMBaseHost = mem + RAM; ROMSize = 0x100000;
	Init680x0();
	m68k_reset();
#if USE_JIT
	if (use_jit && !UseJIT) { printf("the JIT didn't start\n"); return 2; }
	if (use_jit) set_cache_state(1);
	if (use_jit && avoid_fpu == use_jitfpu) { printf("jitfpu isn't as asked\n"); return 2; }
#endif
	regs.vbr = 0;
	put_long(5 * 4, HANDLER); put_long(7 * 4, HANDLER);
	put_long(4 * 4, HANDLER); put_long(8 * 4, HANDLER); put_long(10 * 4, HANDLER); put_long(11 * 4, HANDLER);
	for (int i = 0; i < 16; i += 2) put_word(HANDLER + i, M68K_EXEC_RETURN);
	sh = (Shared *)mmap(0, sizeof *sh, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
	int total = per * GROUPS;
	fflush(stdout);
	/* A child runs the cases up to the first that fails; a new one goes on. */
	while (sh->next < total) {
		pid_t pid = fork();
		if (!pid) {
			static const int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT, SIGALRM };
			for (int sig : sigs) signal(sig, crashed);
			while (sh->next < total) {
				int n = sh->next++;
				rs = seed * 1000003 + n;
				make(cs, n / per);
				sh->cur = n; sh->done[cs.g]++;
				alarm(10);
				if (!run_case(n)) { sh->failed[cs.g]++; _exit(1); }
			}
			_exit(0);
		}
		int st; waitpid(pid, &st, 0);
		if (WIFSIGNALED(st) || (WIFEXITED(st) && WEXITSTATUS(st) > 1)) {
			int g = sh->cur / per;
			sh->failed[g]++;
			if (sh->shown[g]++ < 2) { printf("    %-14s case %d crashed or hung (signal %d)\n", gname[g], sh->cur, WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st) - 128); fflush(stdout); }
		}
	}
	int bad = 0;
	for (int g = 0; g < GROUPS; g++) { printf("  %-20s %4d of %4d cases wrong\n", gname[g], sh->failed[g], sh->done[g]); bad += sh->failed[g]; }
	if (use_jit) printf("  compiled by the JIT: %d of the %d cases that passed\n", sh->compiled, total - bad);
	printf("  %s: %d cases of %d runs, %d wrong\n", mode, total, ITER, bad);
	return bad != 0;
}
