/* Wardlight: the camera's matrices.
 * Drawing and sound only (see blocks.c): the rules do not need it. */

/* ---- Matrices --------------------------------------------------------- */

static void mat_mul(float* out, const float* a, const float* b) {
    float r[16];
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[k * 4 + row] * b[c * 4 + k];
            r[c * 4 + row] = s;
        }
    memcpy(out, r, sizeof r);
}

/* The six planes of what a view-projection matrix shows (left, right,
 * bottom, top, near, far), each a, b, c, d with a x + b y + c z + d >= 0
 * inside; not normalized, for box_in_view only needs the sign. */
static void view_planes(const float* m, float planes[6][4]) {
    for (int p = 0; p < 6; p++) {
        int axis = p / 2;
        float sign = p % 2 ? -1.0f : 1.0f;
        for (int k = 0; k < 4; k++) planes[p][k] = m[k * 4 + 3] + sign * m[k * 4 + axis];
    }
}

/* Whether any of the box from lo to hi can be on the screen: its corner
 * farthest along each plane's normal is inside every plane (it may let in
 * a box just outside a corner of the view, never leave out one in it). */
static int box_in_view(const float planes[6][4], const float* lo, const float* hi) {
    for (int p = 0; p < 6; p++) {
        const float* q = planes[p];
        float x = q[0] > 0 ? hi[0] : lo[0], y = q[1] > 0 ? hi[1] : lo[1], z = q[2] > 0 ? hi[2] : lo[2];
        if (q[0] * x + q[1] * y + q[2] * z + q[3] < 0) return 0;
    }
    return 1;
}

/* fov: the vertical field of view in degrees (the player's setting); 0: 70. */
static void view_projection(float* out, const Player* p, float aspect, float far, int fov) {
    float half = (fov >= 50 && fov <= 110 ? fov : 70) * 0.5f;
    float fy = 1.0f / tanf(half * 3.14159265f / 180.0f), near = 0.1f;
    float proj[16] = {fy / aspect, 0, 0, 0, 0, fy, 0, 0, 0, 0, -(far + near) / (far - near), -1,
                      0, 0, -2 * far * near / (far - near), 0};
    float cy = cosf(p->yaw), sy = sinf(p->yaw), cp = cosf(p->pitch), sp = sinf(p->pitch);
    /* Rows of the camera basis: right, up, back. */
    float rx = cy, ry = 0, rz = sy;
    float fx = cp * sy, fyv = sp, fz = -cp * cy;
    float ux = ry * fz - rz * fyv, uy = rz * fx - rx * fz, uz = rx * fyv - ry * fx;
    float ex = p->x, ey = p->y + EYE_HEIGHT, ez = p->z;
    float view[16] = {rx, ux, -fx, 0, ry, uy, -fyv, 0, rz, uz, -fz, 0,
                      -(rx * ex + ry * ey + rz * ez), -(ux * ex + uy * ey + uz * ez), fx * ex + fyv * ey + fz * ez, 1};
    mat_mul(out, proj, view);
}
