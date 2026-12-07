// test_fix_wrap_lead.c - wrap_angle must finish and stay in (-pi, pi] for any input (lead, from aufz report).
#include "t.h"
#include "core/vec.h"

TEST(lead_wrap_angle_huge_and_nonfinite_inputs_finish) {
    const double in[] = { 1e5, -1e5, 1e6, 1e17, -1e17, 1e20, -1e20, 1e300, -1e300 };
    unsigned i;
    for (i = 0; i < sizeof in / sizeof in[0]; i++) {
        double r = wrap_angle(in[i]);
        CHECK_MSG(r > -SKY_PI && r <= SKY_PI, "wrap_angle(%g) = %g is outside (-pi, pi]", in[i], r);
    }
    CHECK(wrap_angle(INFINITY) == 0.0);
    CHECK(wrap_angle(-INFINITY) == 0.0);
    CHECK(wrap_angle(NAN) == 0.0);
}

TEST(lead_wrap_angle_ordinary_values_unchanged) {
    CHECK(wrap_angle(3.0) == 3.0);
    CHECK(wrap_angle(0.0) == 0.0);
    CHECK(fabs(wrap_angle(7.0) - (7.0 - SKY_TAU)) < 1e-12);
    CHECK(fabs(wrap_angle(-3.2) - (-3.2 + SKY_TAU)) < 1e-12);
}
