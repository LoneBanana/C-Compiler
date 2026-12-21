// typedef, the wider integer types and floating point.
typedef unsigned long long u64;
typedef double real;

u64 factorial(int n) { return n <= 1 ? 1 : n * factorial(n - 1); }

real square_root(real x) {
    real guess = x;
    for (int i = 0; i < 6; i++) guess = (guess + x / guess) / 2;
    return guess;
}

int main() {
    u64 f = factorial(20);                  // too big for 32 bits
    __out(f >> 32);
    __out(f);                               // the low half
    __out(square_root(2) * 1000000);        // 1414213
    int x = 0x11223344;
    char *byte = (char *) &x;
    __out(byte[1]);                         // 0x33: memory is in bytes
    u64 pair[2];
    return (char *) &pair[1] - (char *) &pair[0];  // 8 bytes each
}
