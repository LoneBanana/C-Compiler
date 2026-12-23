// Initializers for 2D and 3D arrays: each row in { } of its own. A row or
// value left out is zero, as in C. Locals are written when their declaration
// runs, so one inside a loop starts afresh each time round.
int G[2][3] = {{1, 2, 3}, {4, 5, 6}};
double GD[3][2] = {{1.5, 2.5}, {3.5}};                 // the rest are zeros
char GS[3][4] = {"ab", "xyz", "abcd"};                 // "abcd" drops its zero
int G3[2][2][3] = {{{1, 2, 3}, {4, 5, 6}}, {{7}}};
int GI[][2] = {{1, 2}, {3, 4}, {5, 6},};               // size from the rows
int *GP[2][2] = {{&G[0][0], 0}, {&G[1][2]}};
unsigned short GU[2][2] = {{65535, 1}, {2, 3}};
long long GL[2][2] = {{1LL << 40, -2}, {3}};
float GF[2][2] = {{1, 2.5f}, {-0.0f}};                 // ints become floats

int main(void) {
	int x = 7;
	int L[2][3] = {{x, x + 1, x + 2}, {G[1][0]}};
	double LD[2][2] = {{1, 2}, {3, 4}};
	char LS[2][5] = {"hi", "you"};
	long long LL[2][2] = {{1LL << 40, 2}, {3}};
	int L3[2][2][2] = {{{1, 2}, {3, 4}}, {{5}}};
	int LI[][3] = {{9, 8, 7}, {6}};
	short LZ[3][3] = {{0}};
	int sum = 0;

	// globals
	__out(G[1][2]); __out((int) (GD[0][1] * 2)); __out(GD[1][1] == 0); __out(GD[2][0] == 0);
	__out(GS[0][1]); __out(GS[0][2]); __out(GS[1][2]); __out(GS[2][3]);
	__out(G3[0][1][2]); __out(G3[1][0][0]); __out(G3[1][0][1]); __out(G3[1][1][2]);
	__out(GI[2][1]); __out(*GP[0][0]); __out(GP[0][1] == 0); __out(*GP[1][0]); __out(GP[1][1] == 0);
	__out(GU[0][0]); __out((int) (GL[0][0] >> 32)); __out((int) GL[0][1]); __out((int) GL[1][1]);
	__out((int) (GF[0][1] * 2)); __out(GF[1][0] == 0);

	// locals
	__out(L[0][2]); __out(L[1][0]); __out(L[1][2]); __out((int) LD[1][0]);
	__out(LS[0][1]); __out(LS[0][2]); __out(LS[1][2]); __out(LS[1][4]);
	__out((int) (LL[0][0] >> 32)); __out((int) LL[1][1]);
	__out(L3[0][1][1]); __out(L3[1][0][0]); __out(L3[1][1][1]);
	__out(LI[1][0]); __out(LI[1][2]); __out(LZ[2][2]);

	// a local that starts afresh each time round
	for (int k = 1; k <= 3; k++) {
		int T[2][2] = {{k}};
		sum += T[0][0] + T[1][1];
		T[1][1] = 100;
	}
	__out(sum);
	return 0;
}
