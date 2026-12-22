typedef long long ll; typedef char *str; typedef str list[3];
int calls;
double dsum(char a, double b, short c, ll d, float e, int f) { calls++; return a + b + c + d + e + f; }
ll fib(ll n) { if (n < 2) return n; return fib(n - 1) + fib(n - 2); }
double half(double x, int depth) { return depth == 0 ? x : half(x / 2, depth - 1); }
ll proto(short, ll, char);
void fill(double *p, int n) { while (n--) p[n] = n * 0.5; }
char low(int x) { return x; }
int len(str s) { int n = 0; while (*s++) n++; return n; }
int main() {
    int a = dsum(200, 1.5, 70000, 1LL << 40, 2.25f, -1) / 1000000; __out(a); __out(dsum(1, 2, 3, 4, 5, 6)); __out(calls);
    __out(fib(15)); __out(half(1000, 3)); __out(proto(5, 10, 3)); double buf[8]; fill(buf, 8); __out(buf[7] * 10);
    list l; l[0] = "one"; l[1] = "three"; l[2] = ""; for (int i = 0; i < 3; i++) __out(len(l[i]));
    str *pp = l; pp++; __out((*pp)[1]); __out(**pp);
    int x = 5, *p = &x, **q = &p; **q += 3; __out(x);
    short s[4] = {1, 2, 3, 4}; int i = 0; s[i++] += 10; s[++i] *= 5; __out(s[0] + s[1] * 100 + s[2] * 10000); __out(i);
    double d[3] = {1, 1, 1}; int k = 0; d[k++] += 2.5; d[k]++; __out(d[0] * 10 + d[1]); __out(k);
    __out(low(511)); __out(low(128)); char c = 127; c++; __out(c); c--; __out(c);
    signed char sc[] = "hi"; __out(sc[0] + sc[2]); unsigned big = 2147483647; big++; __out((int) big < 0);
    unsigned long long m = 1; for (int j = 0; j < 63; j++) m <<= 1; __out(m > 0); __out((int) (m >> 60));
    __out(0);
    return fib(10) + len("abcd");
}
ll proto(short a, ll b, char c) { return a * b + c; }
