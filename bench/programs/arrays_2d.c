// 2D and 3D arrays: declarations, indexing, parameters, typedefs, pointers to
// rows and addresses of elements. Several row sizes are not powers of two
// (5 doubles = 40 bytes, 3 ints = 12, 7 shorts = 14), so the index has to be
// multiplied, not shifted.
double A[4][5];
int B[3][4];
char C[2][3][5];
unsigned char U[3][3];
int *P[2][2];

typedef double row[5];
typedef int mat[3][4];

row R[4];                 // double R[4][5]
mat M;                    // int M[3][4]
mat M3[2];                // int M3[2][3][4]

double *gp = &A[2][3];    // addresses known before the program runs
double *gq = A[1];
row *grp = &A[1];
row *grp2 = A + 2;
int *bp = B[2];
char *cp = &C[1][2][3];

double sum_rows(int n, double X[][5]) {
	double s = 0;
	for (int i = 0; i < n; i++)
		for (int j = 0; j < 5; j++) s += X[i][j];
	return s;
}

double corner(double X[4][5]) {
	return X[3][4] - X[0][0];
}

int sum_one(int n, int v[]) {
	int s = 0;
	for (int i = 0; i < n; i++) s += v[i];
	return s;
}

double sum_row(int n, double *v) {
	double s = 0;
	for (int i = 0; i < n; i++) s += v[i];
	return s;
}

void fill3(int planes, char X[][3][5]) {
	for (int i = 0; i < planes; i++)
		for (int j = 0; j < 3; j++)
			for (int k = 0; k < 5; k++) X[i][j][k] = (char) (i * 100 + j * 10 + k);
}

int trace(mat X) {        // a typedef'd array parameter: int (*X)[4]
	return X[0][0] + X[1][1] + X[2][2];
}

void scale_rows(int n, int X[][3], int by) {
	for (int i = 0; i < n; i++)
		for (int j = 0; j < 3; j++) X[i][j] *= by;
}

int main(void) {
	short L[3][7];
	long long W[2][3];
	int T[5][3];
	double D[2][3][4];
	int x = 11, y = 22;

	for (int i = 0; i < 4; i++)
		for (int j = 0; j < 5; j++) A[i][j] = i * 10 + j + 0.5;
	for (int i = 0; i < 3; i++)
		for (int j = 0; j < 4; j++) B[i][j] = i * 4 + j;
	for (int i = 0; i < 3; i++)
		for (int j = 0; j < 7; j++) L[i][j] = (short) (-i * 7 - j);
	for (int i = 0; i < 2; i++)
		for (int j = 0; j < 3; j++) W[i][j] = (long long) (i + 1) * 4000000000LL + j;
	for (int i = 0; i < 5; i++)
		for (int j = 0; j < 3; j++) T[i][j] = i + j;
	for (int i = 0; i < 2; i++)
		for (int j = 0; j < 3; j++)
			for (int k = 0; k < 4; k++) D[i][j][k] = i * 100 + j * 10 + k;
	for (int i = 0; i < 3; i++)
		for (int j = 0; j < 3; j++) U[i][j] = (unsigned char) (250 + i * 3 + j);

	// plain indexing
	__out((int) (A[3][4] * 2)); __out(B[2][3]); __out(L[2][6]); __out(L[1][0]);
	__out((int) (W[1][2] >> 32)); __out((int) W[1][2]); __out(T[4][2]);
	__out((int) D[1][2][3]); __out(U[2][2]); __out(U[0][1]);

	// arrays passed to functions, whole and by row
	__out((int) (sum_rows(4, A) * 2)); __out((int) corner(A)); __out(sum_one(4, B[1]));
	__out((int) (sum_row(5, A[2]) * 2)); __out(trace(B));
	scale_rows(5, T, 3);
	__out(T[4][2]); __out(T[1][1]);

	// 3D arrays
	fill3(2, C);
	__out(C[1][2][4]); __out(C[0][1][3]);
	fill3(1, C + 1);          // a pointer to the second plane
	__out(C[1][2][4]);

	// typedefs
	for (int i = 0; i < 4; i++)
		for (int j = 0; j < 5; j++) R[i][j] = A[i][j] * 2;
	for (int i = 0; i < 3; i++)
		for (int j = 0; j < 4; j++) M[i][j] = 1000 + B[i][j];
	M3[1][2][3] = 77; M3[0][0][0] = 5;
	__out((int) R[3][4]); __out(M[2][3]); __out(M3[1][2][3] + M3[0][0][0]); __out(trace(M));

	// addresses of elements and rows, and pointer arithmetic on rows
	double *e = &A[1][2];
	row *r = &A[1];
	row *r2 = A;
	*e = 99.0;
	__out((int) A[1][2]); __out((int) (*r)[2]); __out((int) r[1][0]);
	__out((int) r2[3][4]); r2 += 2; __out((int) (*r2)[0]); r2++; __out((int) r2[0][1]);
	__out(r2 - r); __out((int) (r2 - A)); __out(&A[3][4] - &A[0][0]); __out((int) (A[2] - A[0]));
	__out(*(*(A + 1) + 2) == 99.0); __out(*(B[1] + 3));
	__out((int) *gp); __out((int) *gq); __out((int) (*grp)[2]); __out((int) grp2[1][1]);
	__out(*bp); __out(*cp); __out(r == grp); __out(e == &grp[0][2]);

	// rows of 12 bytes through a typedef'd pointer type
	typedef int three[3];
	three *t3 = T;
	__out(t3[4][1]); t3 = t3 + 3; __out((*t3)[2]); __out(t3 - T);

	// 2D array of pointers
	P[0][0] = &x; P[1][1] = &y; P[0][1] = &B[2][2]; P[1][0] = 0;
	__out(*P[0][0] + *P[1][1]); __out(*P[0][1]); __out(P[1][0] == 0);
	*P[1][1] = 5; __out(y);
	return 0;
}
