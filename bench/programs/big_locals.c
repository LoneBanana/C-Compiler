// Local arrays bigger than the old default memory of 1,024 words (4 KB).
// The default memory now has room for every function's frame at once, so
// this runs without -m. It once printed wrong values with no error.

int fill(int n) {
	int a[1500]; /* 6,000 bytes */
	for (int i = 0; i < n; i++) a[i] = i * 3;
	int s = 0;
	for (int i = 0; i < n; i++) s += a[i];
	return s;
}

int main() {
	double b[600]; /* 4,800 bytes, still in use while fill runs */
	for (int i = 0; i < 600; i++) b[i] = i * 0.5;
	__out(fill(1500));
	__out((int) b[599]);
	__out((int) (b[0] + b[100] + b[599]));
	return 0;
}
