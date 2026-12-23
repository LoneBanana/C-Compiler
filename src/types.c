/* What the compiler knows about each type. */
#include "types.h"

static const struct {
	const char *name;
	int size;
	int rank;            /* C's ordering of the integer types */
	bool is_unsigned;
} info[] = {
	[TY_VOID]   = {"void",               0, 0, false},
	[TY_CHAR]   = {"char",               1, 1, false},
	[TY_UCHAR]  = {"unsigned char",      1, 1, true},
	[TY_SHORT]  = {"short",              2, 2, false},
	[TY_USHORT] = {"unsigned short",     2, 2, true},
	[TY_INT]    = {"int",                4, 3, false},
	[TY_UINT]   = {"unsigned",           4, 3, true},
	[TY_LONG]   = {"long",               4, 4, false},
	[TY_ULONG]  = {"unsigned long",      4, 4, true},
	[TY_LLONG]  = {"long long",          8, 5, false},
	[TY_ULLONG] = {"unsigned long long", 8, 5, true},
	[TY_FLOAT]  = {"float",              4, 0, false},
	[TY_DOUBLE] = {"double",             8, 0, false},
};

const char *base_name(BaseType base) {
	return info[base].name;
}

/* Arrays and row pointers keep their sizes in len and inner (see Type in
 * parse_utils.h). Moving between them only moves those sizes about. */

Type decay(Type t) {
	if (!is_array(t)) return t;
	if (t.inner[0] == 0) t.ptr++; /* int[4] -> int * */
	t.len = -1;                   /* double[4][5] -> pointer to double[5] */
	return t;
}

Type pointee(Type t) {
	if (is_row_pointer(t)) { /* the row: its first size comes back as len */
		t.len = t.inner[0];
		t.inner[0] = t.inner[1];
		t.inner[1] = 0;
	} else {
		t.ptr--;
	}
	return t;
}

bool pointer_to(Type t, Type *out) {
	if (is_row_pointer(t)) return false;
	if (is_array(t)) { /* double[5] -> pointer to double[5]: len moves into inner */
		if (t.inner[1] > 0) return false;
		t.inner[1] = t.inner[0];
		t.inner[0] = t.len;
		t.len = -1;
	} else {
		t.ptr++;
	}
	*out = t;
	return true;
}

bool same_type(Type a, Type b) {
	return a.base == b.base && a.ptr == b.ptr && a.len == b.len
	    && a.inner[0] == b.inner[0] && a.inner[1] == b.inner[1];
}

/* One element of a 2D array is a whole row, so this can be large. */
int element_size(Type t) {
	return type_size(pointee(decay(t)));
}

int type_size(Type t) {
	if (is_array(t)) return t.len * element_size(t);
	return is_pointer(t) ? 4 : info[t.base].size;
}

bool is_unsigned_type(Type t) {
	return is_pointer(t) || is_array(t) || info[t.base].is_unsigned;
}

Class type_class(Type t) {
	if (is_pointer(t) || is_array(t)) return CLASS_INT32;
	if (t.base == TY_FLOAT) return CLASS_FLOAT;
	if (t.base == TY_DOUBLE) return CLASS_DOUBLE;
	return info[t.base].size == 8 ? CLASS_INT64 : CLASS_INT32;
}

Type promoted(Type t) {
	if (is_integer(t) && info[t.base].rank < info[TY_INT].rank) return basic(TY_INT);
	return t;
}

/* The "usual arithmetic conversions" of C. */
Type common_type(Type a, Type b) {
	if (a.base == TY_DOUBLE || b.base == TY_DOUBLE) return basic(TY_DOUBLE);
	if (a.base == TY_FLOAT || b.base == TY_FLOAT) return basic(TY_FLOAT);
	a = promoted(a);
	b = promoted(b);
	if (info[a.base].is_unsigned == info[b.base].is_unsigned) {
		return info[a.base].rank >= info[b.base].rank ? a : b;
	}
	Type u = info[a.base].is_unsigned ? a : b;
	Type s = info[a.base].is_unsigned ? b : a;
	if (info[u.base].rank >= info[s.base].rank) return u;
	if (info[s.base].size > info[u.base].size) return s;
	return basic(s.base + 1); /* the unsigned twin of the signed type */
}
