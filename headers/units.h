#ifndef UNITS_H
#define UNITS_H

#include <stdbool.h>
#include <stdio.h>

/* The hardware units: everything that 32-bit instructions cannot do in one
 * step, on long long, float and double. An instruction such as add.f64 names
 * one. Operands are always r0(:r1) and r2(:r3). */

#define MAX_UNITS 64

/* The number of the unit with this name, or -1. */
int unit_find(const char *name);
/* What the unit writes: a register, a pair, or the flags. */
const char *unit_result(int unit);
/* Writes "u_<name>", the wire carrying a unit's answer. */
void unit_wire(FILE *out, int unit);
/* Writes the Verilog for the units marked in used, and only those. */
void write_units(FILE *out, const bool used[MAX_UNITS]);

#endif
