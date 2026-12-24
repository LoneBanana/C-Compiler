// Escape sequences in strings and character constants, byte by byte.
// "\012" was once read as \0 followed by the characters 1 and 2.

char octal[] = "\012\0\1\7\101\1012\377"; /* \1012 is \101 then '2': 8 bytes and a 0 */
char hex[] = "\x41\x7a\x0\xff\x9g";       /* \x9g is \x9 then 'g': 6 bytes and a 0 */
char simple[] = "\a\b\f\n\r\t\v\?\\\'\"";  /* 11 bytes and a 0 */

void dump(char *s, int n) {
	for (int i = 0; i < n; i++) __out(s[i]);
}

int main() {
	dump(octal, 9);
	dump(hex, 7);
	dump(simple, 12);

	char local[] = "a\tb\x63\0d"; /* a local array is filled differently from a global */
	dump(local, 7);

	__out('\0');
	__out('\12');
	__out('\x7f');
	__out('\377'); /* char is signed: -1 */
	__out('\xff');
	__out('\a');
	__out('\?');
	__out('\'');
	__out('"');
	__out('\"');
	return '\x2a';
}
