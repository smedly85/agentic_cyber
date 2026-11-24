#define MKFN(n) int n(void) { return 1; }
struct S { int a; };
static int g = 3;
MKFN(made)
static inline int add(int a, int b) { return a + b; }
int proto(int);
int __attribute__((noinline)) va(const char *fmt, ...) { return 0; }
