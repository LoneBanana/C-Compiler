/* Verilog for long long, float and double.
 *
 * Each unit is one wire computed from r0(:r1) and r2(:r3), so however often a
 * program uses an operation, the hardware for it exists once. A program that
 * never uses floating point gets no floating-point hardware.
 *
 * The float code follows IEEE 754 with "round to nearest, ties to even",
 * including infinities, NaN and very small (subnormal) numbers. float and
 * double share one description, written out with their own bit widths.
 */
#include <string.h>
#include "units.h"

#define FLAGS "{flag_n, flag_z, flag_c, flag_v}"
#define PAIR  "{r1, r0}"

enum { NEEDS_I64 = 1, NEEDS_F32 = 2, NEEDS_F64 = 4 };

static const struct {
	const char *name;    /* as in the assembly */
	const char *result;  /* what the instruction writes */
	int bits;            /* width of the answer */
	const char *value;   /* how it is computed */
	int needs;           /* which function libraries it calls */
} units[] = {
	{"add.i64",  PAIR, 64, "{r1, r0} + {r3, r2}", 0},
	{"sub.i64",  PAIR, 64, "{r1, r0} - {r3, r2}", 0},
	{"mul.i64",  PAIR, 64, "{r1, r0} * {r3, r2}", 0},
	{"and.i64",  PAIR, 64, "{r1, r0} & {r3, r2}", 0},
	{"orr.i64",  PAIR, 64, "{r1, r0} | {r3, r2}", 0},
	{"eor.i64",  PAIR, 64, "{r1, r0} ^ {r3, r2}", 0},
	{"lsl.i64",  PAIR, 64, "{r1, r0} << r2", 0},
	{"lsr.i64",  PAIR, 64, "{r1, r0} >> r2", 0},
	{"asr.i64",  PAIR, 64, "$signed({r1, r0}) >>> r2", 0},
	{"sdiv.i64", PAIR, 64, "i64_sdiv({r1, r0}, {r3, r2})", NEEDS_I64},
	{"udiv.i64", PAIR, 64, "i64_udiv({r1, r0}, {r3, r2})", NEEDS_I64},
	{"srem.i64", PAIR, 64, "i64_srem({r1, r0}, {r3, r2})", NEEDS_I64},
	{"urem.i64", PAIR, 64, "i64_urem({r1, r0}, {r3, r2})", NEEDS_I64},
	{"cmp.i64",  FLAGS, 4, "i64_compare({r1, r0}, {r3, r2})", NEEDS_I64},

	{"add.f32", "r0", 32, "f32_add(r0, r2)", NEEDS_F32},
	{"sub.f32", "r0", 32, "f32_add(r0, r2 ^ 32'h80000000)", NEEDS_F32},
	{"mul.f32", "r0", 32, "f32_mul(r0, r2)", NEEDS_F32},
	{"div.f32", "r0", 32, "f32_div(r0, r2)", NEEDS_F32},
	{"cmp.f32", FLAGS, 4, "f32_compare(r0, r2)", NEEDS_F32},

	{"add.f64", PAIR, 64, "f64_add({r1, r0}, {r3, r2})", NEEDS_F64},
	{"sub.f64", PAIR, 64, "f64_add({r1, r0}, {r3, r2} ^ 64'h8000000000000000)", NEEDS_F64},
	{"mul.f64", PAIR, 64, "f64_mul({r1, r0}, {r3, r2})", NEEDS_F64},
	{"div.f64", PAIR, 64, "f64_div({r1, r0}, {r3, r2})", NEEDS_F64},
	{"cmp.f64", FLAGS, 4, "f64_compare({r1, r0}, {r3, r2})", NEEDS_F64},

	/* cvt.to.from */
	{"cvt.f32.i32", "r0", 32, "f32_from_int({{32{r0[31]}}, r0}, 1'b1)", NEEDS_F32},
	{"cvt.f32.u32", "r0", 32, "f32_from_int({32'd0, r0}, 1'b0)", NEEDS_F32},
	{"cvt.f32.i64", "r0", 32, "f32_from_int({r1, r0}, 1'b1)", NEEDS_F32},
	{"cvt.f32.u64", "r0", 32, "f32_from_int({r1, r0}, 1'b0)", NEEDS_F32},
	{"cvt.f64.i32", PAIR, 64, "f64_from_int({{32{r0[31]}}, r0}, 1'b1)", NEEDS_F64},
	{"cvt.f64.u32", PAIR, 64, "f64_from_int({32'd0, r0}, 1'b0)", NEEDS_F64},
	{"cvt.f64.i64", PAIR, 64, "f64_from_int({r1, r0}, 1'b1)", NEEDS_F64},
	{"cvt.f64.u64", PAIR, 64, "f64_from_int({r1, r0}, 1'b0)", NEEDS_F64},
	{"cvt.i32.f32", "r0", 32, "f32_to_int(r0, 1'b1, 1'b0)", NEEDS_F32},
	{"cvt.u32.f32", "r0", 32, "f32_to_int(r0, 1'b0, 1'b0)", NEEDS_F32},
	{"cvt.i64.f32", PAIR, 64, "f32_to_int(r0, 1'b1, 1'b1)", NEEDS_F32},
	{"cvt.u64.f32", PAIR, 64, "f32_to_int(r0, 1'b0, 1'b1)", NEEDS_F32},
	{"cvt.i32.f64", "r0", 32, "f64_to_int({r1, r0}, 1'b1, 1'b0)", NEEDS_F64},
	{"cvt.u32.f64", "r0", 32, "f64_to_int({r1, r0}, 1'b0, 1'b0)", NEEDS_F64},
	{"cvt.i64.f64", PAIR, 64, "f64_to_int({r1, r0}, 1'b1, 1'b1)", NEEDS_F64},
	{"cvt.u64.f64", PAIR, 64, "f64_to_int({r1, r0}, 1'b0, 1'b1)", NEEDS_F64},
	{"cvt.f64.f32", PAIR, 64, "f64_from_f32(r0)", NEEDS_F32 | NEEDS_F64},
	{"cvt.f32.f64", "r0", 32, "f32_from_f64({r1, r0})", NEEDS_F32 | NEEDS_F64},
};

#define N_UNITS ((int) (sizeof units / sizeof *units))
_Static_assert(N_UNITS <= MAX_UNITS, "raise MAX_UNITS");

int unit_find(const char *name) {
	for (int i = 0; i < N_UNITS; i++) {
		if (strcmp(units[i].name, name) == 0) return i;
	}
	return -1;
}

const char *unit_result(int unit) {
	return units[unit].result;
}

void unit_wire(FILE *out, int unit) {
	fputs("u_", out);
	for (const char *c = units[unit].name; *c; c++) fputc(*c == '.' ? '_' : *c, out);
}

/* ---------- 64-bit whole numbers ---------- */

static const char *const i64_library =
"    // dividing by zero gives 0, as on ARM, so the remainder is then a\n"
"    function [63:0] i64_sdiv(input signed [63:0] a, input signed [63:0] b);\n"
"        if (b == 0) i64_sdiv = 0;\n"
"        else i64_sdiv = a / b;\n"
"    endfunction\n"
"    function [63:0] i64_udiv(input [63:0] a, input [63:0] b);\n"
"        if (b == 0) i64_udiv = 0;\n"
"        else i64_udiv = a / b;\n"
"    endfunction\n"
"    function [63:0] i64_srem(input [63:0] a, input [63:0] b);\n"
"        i64_srem = a - i64_sdiv(a, b) * b;\n"
"    endfunction\n"
"    function [63:0] i64_urem(input [63:0] a, input [63:0] b);\n"
"        i64_urem = a - i64_udiv(a, b) * b;\n"
"    endfunction\n"
"    function [3:0] i64_compare(input [63:0] a, input [63:0] b);\n"
"        reg [63:0] d;\n"
"        begin\n"
"            d = a - b;\n"
"            i64_compare = {d[63], d == 64'd0, a >= b, (a[63] ^ b[63]) & (a[63] ^ d[63])};\n"
"        end\n"
"    endfunction\n\n";

/* ---------- floating point ---------- */

/* A number is sig * 2^e with sig a whole number. Every operation works that out
 * exactly (or with a "sticky" 1 standing for what was dropped) and leaves the
 * rounding to one function, pack.
 *
 * In the text below: @N name, @E exponent bits, @M fraction bits, @T top bit,
 * @S working width, @U its top bit, @B exponent bias, @X all-ones exponent. */
static const char *const float_library =
"    function @N_is_nan(input [@T:0] a);\n"
"        @N_is_nan = a[@T-1:@M] == @X && a[@M-1:0] != 0;\n"
"    endfunction\n"
"    function @N_is_inf(input [@T:0] a);\n"
"        @N_is_inf = a[@T-1:@M] == @X && a[@M-1:0] == 0;\n"
"    endfunction\n"
"    function [@M:0] @N_sig(input [@T:0] a);\n"
"        @N_sig = {a[@T-1:@M] != 0, a[@M-1:0]};\n"
"    endfunction\n"
"    function integer @N_exp(input [@T:0] a);\n"
"        @N_exp = (a[@T-1:@M] == 0 ? 1 : a[@T-1:@M]) - @B - @M;\n"
"    endfunction\n\n"
"    // rounds sig * 2^e to the nearest number of this format\n"
"    function [@T:0] @N_pack(input sign, input [@U:0] sig, input integer e);\n"
"        integer i, lead, drop, biased;\n"
"        reg [@U:0] kept;\n"
"        reg half, rest;\n"
"        begin\n"
"            lead = 0;\n"
"            for (i = 0; i < @S; i = i + 1) if (sig[i]) lead = i;\n"
"            biased = e + lead + @B;\n"
"            drop = lead - @M;\n"
"            if (biased <= 0) begin // too small for a leading 1: keep fewer bits\n"
"                drop = drop + 1 - biased;\n"
"                biased = 0;\n"
"            end\n"
"            if (drop > @U) drop = @U;\n"
"            if (drop > 0) begin\n"
"                kept = sig >> drop;\n"
"                half = sig >> (drop - 1);\n"
"                rest = (sig << (@S - drop + 1)) != 0;\n"
"                if (half && (rest || kept[0])) kept = kept + 1;\n"
"            end else kept = sig << (-drop);\n"
"            if (kept[@M + 1]) begin kept = kept >> 1; biased = biased + 1; end\n"
"            if (biased == 0 && kept[@M]) biased = 1;\n"
"            if (sig == 0) @N_pack = {sign, {@T{1'b0}}};\n"
"            else if (biased >= @X) @N_pack = {sign, {@E{1'b1}}, {@M{1'b0}}};\n"
"            else @N_pack = {sign, biased[@E-1:0], kept[@M-1:0]};\n"
"        end\n"
"    endfunction\n\n"
"    function [@T:0] @N_add(input [@T:0] a, input [@T:0] b);\n"
"        reg [@T:0] x, y; // x has the larger size\n"
"        reg [@U:0] sx, sy, total;\n"
"        integer ex, gap, drop;\n"
"        begin\n"
"            if (a[@T-1:0] >= b[@T-1:0]) begin x = a; y = b; end\n"
"            else begin x = b; y = a; end\n"
"            sx = @N_sig(x);\n"
"            sy = @N_sig(y);\n"
"            ex = @N_exp(x);\n"
"            gap = ex - @N_exp(y);\n"
"            if (gap <= @M + 3) begin // line them up exactly\n"
"                sx = sx << gap;\n"
"                ex = ex - gap;\n"
"            end else begin // y is tiny: remember only that it was there\n"
"                drop = gap - (@M + 3);\n"
"                if (drop > @M + 1) drop = @M + 1;\n"
"                sx = sx << (@M + 3);\n"
"                ex = ex - (@M + 3);\n"
"                sy = (sy >> drop) | ((sy << (@S - drop)) != 0);\n"
"            end\n"
"            total = x[@T] == y[@T] ? sx + sy : sx - sy;\n"
"            if (@N_is_nan(a) || @N_is_nan(b) || (@N_is_inf(a) && @N_is_inf(b) && a[@T] != b[@T]))\n"
"                @N_add = {1'b0, {@E{1'b1}}, 1'b1, {@Q{1'b0}}};\n"
"            else if (@N_is_inf(x)) @N_add = x;\n"
"            else @N_add = @N_pack(total == 0 ? a[@T] & b[@T] : x[@T], total, ex);\n"
"        end\n"
"    endfunction\n\n"
"    function [@T:0] @N_mul(input [@T:0] a, input [@T:0] b);\n"
"        reg [@U:0] sx, sy;\n"
"        reg sign, a_zero, b_zero;\n"
"        begin\n"
"            sign = a[@T] ^ b[@T];\n"
"            a_zero = a[@T-1:0] == 0;\n"
"            b_zero = b[@T-1:0] == 0;\n"
"            sx = @N_sig(a);\n"
"            sy = @N_sig(b);\n"
"            if (@N_is_nan(a) || @N_is_nan(b) || (@N_is_inf(a) && b_zero) || (a_zero && @N_is_inf(b)))\n"
"                @N_mul = {1'b0, {@E{1'b1}}, 1'b1, {@Q{1'b0}}};\n"
"            else if (@N_is_inf(a) || @N_is_inf(b)) @N_mul = {sign, {@E{1'b1}}, {@M{1'b0}}};\n"
"            else @N_mul = @N_pack(sign, sx * sy, @N_exp(a) + @N_exp(b));\n"
"        end\n"
"    endfunction\n\n"
"    function [@T:0] @N_div(input [@T:0] a, input [@T:0] b);\n"
"        reg [@U:0] sx, sy, q;\n"
"        reg sign, a_zero, b_zero;\n"
"        integer i, ex, ey;\n"
"        begin\n"
"            sign = a[@T] ^ b[@T];\n"
"            a_zero = a[@T-1:0] == 0;\n"
"            b_zero = b[@T-1:0] == 0;\n"
"            sx = @N_sig(a);\n"
"            sy = @N_sig(b);\n"
"            ex = @N_exp(a);\n"
"            ey = @N_exp(b);\n"
"            for (i = 0; i < @M; i = i + 1) begin // give both a leading 1\n"
"                if (!sx[@M]) begin sx = sx << 1; ex = ex - 1; end\n"
"                if (!sy[@M]) begin sy = sy << 1; ey = ey - 1; end\n"
"            end\n"
"            sx = sx << (@M + 3);\n"
"            q = sx / sy;\n"
"            if (sx % sy != 0) q[0] = 1'b1;\n"
"            if (@N_is_nan(a) || @N_is_nan(b) || (@N_is_inf(a) && @N_is_inf(b)) || (a_zero && b_zero))\n"
"                @N_div = {1'b0, {@E{1'b1}}, 1'b1, {@Q{1'b0}}};\n"
"            else if (@N_is_inf(a) || b_zero) @N_div = {sign, {@E{1'b1}}, {@M{1'b0}}};\n"
"            else if (@N_is_inf(b) || a_zero) @N_div = {sign, {@T{1'b0}}};\n"
"            else @N_div = @N_pack(sign, q, ex - ey - (@M + 3));\n"
"        end\n"
"    endfunction\n\n"
"    // flags as ARM sets them: nothing is equal to, less or more than a NaN\n"
"    function [3:0] @N_compare(input [@T:0] a, input [@T:0] b);\n"
"        reg less;\n"
"        begin\n"
"            less = a[@T] != b[@T] ? a[@T] : a[@T] ? a[@T-1:0] > b[@T-1:0] : a[@T-1:0] < b[@T-1:0];\n"
"            if (@N_is_nan(a) || @N_is_nan(b)) @N_compare = 4'b0011;\n"
"            else if (a == b || (a[@T-1:0] == 0 && b[@T-1:0] == 0)) @N_compare = 4'b0110;\n"
"            else @N_compare = less ? 4'b1000 : 4'b0010;\n"
"        end\n"
"    endfunction\n\n"
"    function [@T:0] @N_from_int(input [63:0] v, input is_signed);\n"
"        reg sign;\n"
"        reg [63:0] size;\n"
"        reg [@U:0] sig;\n"
"        begin\n"
"            sign = is_signed && v[63];\n"
"            size = sign ? -v : v;\n"
"            sig = size;\n"
"            @N_from_int = @N_pack(sign, sig, 0);\n"
"        end\n"
"    endfunction\n\n"
"    // drops the fraction; out of range gives the nearest end, NaN gives 0\n"
"    function [63:0] @N_to_int(input [@T:0] a, input is_signed, input is_wide);\n"
"        integer e;\n"
"        reg [127:0] size;\n"
"        reg [63:0] limit;\n"
"        reg huge_value;\n"
"        begin\n"
"            e = @N_exp(a);\n"
"            size = @N_sig(a);\n"
"            huge_value = @N_is_inf(a) || e >= 64;\n"
"            if (e >= 0) size = size << e;\n"
"            else size = size >> (-e);\n"
"            if (a[@T]) limit = !is_signed ? 64'd0 : is_wide ? 64'h8000000000000000 : 64'h80000000;\n"
"            else if (is_signed) limit = is_wide ? 64'h7fffffffffffffff : 64'h7fffffff;\n"
"            else limit = is_wide ? 64'hffffffffffffffff : 64'hffffffff;\n"
"            if (huge_value || size > limit) size = limit;\n"
"            if (@N_is_nan(a)) @N_to_int = 0;\n"
"            else @N_to_int = a[@T] ? -size[63:0] : size[63:0];\n"
"        end\n"
"    endfunction\n\n";

static const char *const between_formats =
"    function [63:0] f64_from_f32(input [31:0] a);\n"
"        reg [111:0] sig;\n"
"        begin\n"
"            sig = f32_sig(a);\n"
"            if (f32_is_nan(a)) f64_from_f32 = 64'h7ff8000000000000;\n"
"            else if (f32_is_inf(a)) f64_from_f32 = {a[31], 11'h7ff, 52'd0};\n"
"            else f64_from_f32 = f64_pack(a[31], sig, f32_exp(a));\n"
"        end\n"
"    endfunction\n"
"    function [31:0] f32_from_f64(input [63:0] a);\n"
"        reg [71:0] sig;\n"
"        begin\n"
"            sig = f64_sig(a);\n"
"            if (f64_is_nan(a)) f32_from_f64 = 32'h7fc00000;\n"
"            else if (f64_is_inf(a)) f32_from_f64 = {a[63], 8'hff, 23'd0};\n"
"            else f32_from_f64 = f32_pack(a[63], sig, f64_exp(a));\n"
"        end\n"
"    endfunction\n\n";

/* Writes the float functions for one format, filling in the @ marks. */
static void write_format(FILE *out, int exponent_bits, int fraction_bits) {
	int top = exponent_bits + fraction_bits;
	int working = 2 * fraction_bits + 8 < 72 ? 72 : 2 * fraction_bits + 8;
	for (const char *c = float_library; *c; c++) {
		if (*c != '@' || c[1] == '(') {
			fputc(*c, out);
			continue;
		}
		switch (*++c) {
		case 'N': fprintf(out, "f%d", top + 1); break;
		case 'E': fprintf(out, "%d", exponent_bits); break;
		case 'M': fprintf(out, "%d", fraction_bits); break;
		case 'Q': fprintf(out, "%d", fraction_bits - 1); break;
		case 'T': fprintf(out, "%d", top); break;
		case 'S': fprintf(out, "%d", working); break;
		case 'U': fprintf(out, "%d", working - 1); break;
		case 'B': fprintf(out, "%d", (1 << (exponent_bits - 1)) - 1); break;
		case 'X': fprintf(out, "%d", (1 << exponent_bits) - 1); break;
		}
	}
}

void write_units(FILE *out, const bool used[MAX_UNITS]) {
	int needs = 0, any = 0;
	for (int i = 0; i < N_UNITS; i++) {
		if (!used[i]) continue;
		needs |= units[i].needs;
		any = 1;
	}
	if (!any) return;

	if (needs & NEEDS_I64) fputs(i64_library, out);
	if (needs & NEEDS_F32) write_format(out, 8, 23);
	if (needs & NEEDS_F64) write_format(out, 11, 52);
	if ((needs & (NEEDS_F32 | NEEDS_F64)) == (NEEDS_F32 | NEEDS_F64)) fputs(between_formats, out);

	fputs("    // one unit of each kind this program uses\n", out);
	for (int i = 0; i < N_UNITS; i++) {
		if (!used[i]) continue;
		fprintf(out, "    wire [%d:0] ", units[i].bits - 1);
		unit_wire(out, i);
		fprintf(out, " = %s;\n", units[i].value);
	}
	fputc('\n', out);
}
