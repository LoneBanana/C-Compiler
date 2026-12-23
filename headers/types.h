#ifndef TYPES_H
#define TYPES_H

#include "parse_utils.h"

/* Sizes follow 32-bit ARM: char 1, short 2, int and long 4, long long 8,
 * float 4, double 8, pointers 4. Memory is addressed in bytes. */

/* How a value is held in registers. */
typedef enum {
	CLASS_INT32,      /* r0: integers up to 32 bits, and pointers */
	CLASS_INT64,      /* r1:r0 */
	CLASS_FLOAT,      /* r0: IEEE single */
	CLASS_DOUBLE      /* r1:r0: IEEE double */
} Class;

static inline bool is_array(Type t)    { return t.len >= 0; }
static inline bool is_pointer(Type t)  { return !is_array(t) && t.ptr > 0; }
static inline bool is_void(Type t)     { return !is_array(t) && t.ptr == 0 && t.base == TY_VOID; }
static inline bool is_floating(Type t) { return !is_array(t) && t.ptr == 0 && (t.base == TY_FLOAT || t.base == TY_DOUBLE); }
static inline bool is_integer(Type t)  { return !is_array(t) && t.ptr == 0 && t.base >= TY_CHAR && t.base <= TY_ULLONG; }
static inline bool is_arithmetic(Type t) { return is_integer(t) || is_floating(t); }
static inline bool is_scalar(Type t)   { return is_pointer(t) || is_arithmetic(t); }

static inline bool is_void_pointer(Type t) { return is_pointer(t) && t.ptr == 1 && t.base == TY_VOID; }

static inline Type basic(BaseType base) { return (Type) { .base = base, .len = -1 }; }

/* An array used as a value becomes a pointer to its first element. */
Type decay(Type t);
/* What a pointer points to. */
Type pointee(Type t);
/* Are a and b exactly the same type? */
bool same_type(Type a, Type b);

/* Bytes taken by a value of type t (for an array, all of it). */
int type_size(Type t);
/* Bytes taken by one element: what t points to or is an array of. */
int element_size(Type t);
bool is_unsigned_type(Type t);
Class type_class(Type t);
/* The type both sides of an arithmetic operator are converted to. */
Type common_type(Type a, Type b);
/* char and short become int before arithmetic. */
Type promoted(Type t);
const char *base_name(BaseType base);

#endif
