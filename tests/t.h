// t.h - tiny host unit-test framework.
//   TEST(name) { ... }          defines a test, auto-registered at startup
//   CHECK(cond)                 counts pass/fail, prints file:line on failure
//   CHECK_NEAR(a, b, tol)       |a - b| <= tol (as doubles)
//   CHECK_MSG(cond, fmt, ...)   CHECK with a printf-style message on failure
// Checks never abort; tests/test_main.c runs everything and sets the exit code.
#ifndef SKY_T_H
#define SKY_T_H

typedef void (*t_fn)(void);

void t_register(const char *name, const char *file, t_fn fn);
void t_check(int ok, const char *file, int line, const char *expr);
void t_check_near(double a, double b, double tol, const char *file, int line,
                  const char *ea, const char *eb);
void t_check_msg(int ok, const char *file, int line, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

#define TEST(name)                                                         \
    static void t_test_##name(void);                                       \
    __attribute__((constructor)) static void t_reg_##name(void) {          \
        t_register(#name, __FILE__, t_test_##name);                        \
    }                                                                      \
    static void t_test_##name(void)

#define CHECK(cond) t_check(!!(cond), __FILE__, __LINE__, #cond)
#define CHECK_NEAR(a, b, tol)                                              \
    t_check_near((double)(a), (double)(b), (double)(tol), __FILE__, __LINE__, #a, #b)
#define CHECK_MSG(cond, ...) t_check_msg(!!(cond), __FILE__, __LINE__, __VA_ARGS__)

#endif
