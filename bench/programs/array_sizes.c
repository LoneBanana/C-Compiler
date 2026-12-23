// Array sizes written as constant expressions. PolyBench writes them as
// `double A[40 + 0]` once the preprocessor is done.
int a[4 + 0];
char b[2 * 3 - 1];                  // 5
short c[(1 << 3) / 2 + 1];          // 5
int d[10 % 4 + 'b' - 'a'];          // 3
long e[-(-6) >> 1];                 // 3
int f[] = {1, 2, 3};

int sum(int n, int v[10 + 0]) {     // the size of a parameter is not used
	int s = 0;
	for (int i = 0; i < n; i++) s += v[i];
	return s;
}

int main(void) {
	int g[3 * (2 + 1)] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
	char h[2 + 1] = "ab";
	for (int i = 0; i < 4; i++) a[i] = i * 10;
	for (int i = 0; i < 5; i++) b[i] = 'a' + i;
	for (int i = 0; i < 5; i++) c[i] = -i;
	for (int i = 0; i < 3; i++) d[i] = 100 + i;
	for (int i = 0; i < 3; i++) e[i] = 1000 * i;

	__out(sum(4, a)); __out(b[4]); __out(c[4]); __out(sum(3, d)); __out(e[2]);
	__out(sum(9, g)); __out(h[1]); __out(h[2]); __out(sum(3, f));
	// the next variable starts right after each array, so writing to the
	// last element must not touch anything else
	__out(a[3]); __out(b[0]); __out(c[0]); __out(d[0]);
	return 0;
}
