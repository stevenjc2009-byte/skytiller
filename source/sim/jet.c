// jet.c - air-breathing jet thrust curve and spool (FEAT-1).
#include <math.h>
#include "jet.h"

double jet_air_factor(const PartDef *d, double pfrac, double vAir) {
    double air, m, mm = (double)d->jetMach;
    if (mm <= 0.0) return 1.0;
    if (pfrac <= JET_MIN_P) return 0.0;
    air = sqrt((pfrac - JET_MIN_P) / (1.0 - JET_MIN_P));   // thinner air: less mass through the core
    m = vAir / JET_SOUND;
    if (m >= mm) return 0.0;
    if (m <= 1.0) return air * (1.0 + 0.3 * m);            // ram air helps up to Mach 1
    return mm > 1.0 ? air * 1.3 * (mm - m) / (mm - 1.0) : 0.0;
}

float jet_spool(float spool, float target, double dt) {
    float up = (float)dt / JET_SPOOL_UP, dn = (float)dt / JET_SPOOL_DOWN;
    if (spool < target) spool = spool + up > target ? target : spool + up;
    else if (spool > target) spool = spool - dn < target ? target : spool - dn;
    return spool < 0.0f ? 0.0f : spool > 1.0f ? 1.0f : spool;
}
