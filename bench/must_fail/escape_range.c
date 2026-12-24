// expect: escape sequence out of range
// An escape must fit in one byte: \400 is 256. clang refuses it too.
char c = '\400';

int main() {
	return 0;
}
