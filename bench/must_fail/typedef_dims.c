// expect: arrays may have at most 3 dimensions
// Three sizes written after a 3D typedef make six in all. The compiler once
// wrote the sixth past the end of its list of sizes and crashed.
typedef int cube[2][3][4];
cube x[1][2][3];

int main() {
	return 0;
}
