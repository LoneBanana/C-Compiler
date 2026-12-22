// Pointers of a different type than expected: clang accepts them with a
// warning, and so does this compiler.
int x = -5;
unsigned *global = &x;

unsigned *same_bits(int *p) { return p; }
int read(unsigned *p) { return (int) *p; }

int main(void) {
	int a[3] = {1, -2, 3};
	unsigned *u = a;
	unsigned char *bytes = (unsigned char *) a;
	signed char *sb = bytes;
	__out(*global); __out(u[1]); __out(*same_bits(&a[1])); __out(read(&a[2])); __out(read(a));
	__out(sb[4]); *sb = 9; __out(a[0]);
	return u == a;
}
