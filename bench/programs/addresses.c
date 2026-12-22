// Globals that start out pointing at other globals.
int g = 5;
int a[4] = {10, 20, 30, 40};
short s[3] = {100, 200, 300};
char c[5] = "abcd";
double d[2] = {1.5, 2.5};

int *p = &g;
int *q = a;
int *r = &a[2];
int *t = a + 3;
int *u = &a[1] + 1;
int *v = 1 + a;
int *w = &a[3] - 2;
int **pp = &p;
int *table[4] = {&g, &a[1], 0, a};
int **tp = &table[1];
short *sp = &s[2];
char *cp = (char *) &g;
char *c2 = c + 1;
void *vp = &g;
double *dp = &d[1];
int *nul = 0;
int *later;

int main(void) {
	__out(*p); __out(*q); __out(*r); __out(*t); __out(*u); __out(*v); __out(*w);
	__out(**pp); __out(*table[0]); __out(*table[1]); __out(table[2] == 0); __out(*table[3]);
	__out(**tp); __out(*sp); __out(*cp); __out(*c2); __out(*(int *) vp);
	__out((int) (*dp * 10)); __out(nul == 0); __out(r - a); __out(t - w); __out(pp == &p);
	*p = 7; __out(g); *r = 99; __out(a[2]); table[0][0] = 8; __out(g);
	later = &a[1]; __out(*later);
	return p == &g;
}
