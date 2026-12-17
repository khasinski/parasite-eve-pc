#ifndef PE_CROWD_H
#define PE_CROWD_H
/* Ground movement in caller units. A body already inside another's
 * clearance may move apart. Check the swept segment to prevent crossing. */
static inline int pe_crowd_clear(double x, double z, double dx, double dz,
                                 double other_x, double other_z, double clearance) {
    const double rx = other_x - x, rz = other_z - z;
    const double forward = rx * dx + rz * dz;
    if (forward <= 0 || clearance <= 0) return 1;
    const double length2 = dx * dx + dz * dz;
    const double t = forward >= length2 ? 1 : forward / length2;
    const double gap_x = rx - t * dx, gap_z = rz - t * dz;
    return gap_x * gap_x + gap_z * gap_z >= clearance * clearance;
}
#endif
