#include "pch.h"

// True if `axis` separates the triangle (v0, v1, v2) from a box centred at the
// origin with half-extents `h`. A zero axis (parallel edges) never separates.
static bool separatedOnAxis(const Vec3f& axis, const Vec3f& v0, const Vec3f& v1,
    const Vec3f& v2, const Vec3f& h)
{
    const float p0 = v0.DotProduct(axis);
    const float p1 = v1.DotProduct(axis);
    const float p2 = v2.DotProduct(axis);
    const float r = h.x * std::fabs(axis.x) + h.y * std::fabs(axis.y) + h.z * std::fabs(axis.z);
    return std::max({ p0, p1, p2 }) < -r || std::min({ p0, p1, p2 }) > r;
}

// boxMin / boxMax: opposite corners of the AABB (boxMin <= boxMax per component).
// t0, t1, t2: triangle vertices.
bool aabbTriangleIntersect(const Vec3f& boxMin, const Vec3f& boxMax,
    const Vec3f& t0, const Vec3f& t1, const Vec3f& t2)
{
    // Move everything so the box is centred at the origin.
    const Vec3f c((boxMin.x + boxMax.x) * 0.5f, (boxMin.y + boxMax.y) * 0.5f, (boxMin.z + boxMax.z) * 0.5f);
    const Vec3f h((boxMax.x - boxMin.x) * 0.5f, (boxMax.y - boxMin.y) * 0.5f, (boxMax.z - boxMin.z) * 0.5f);

    const Vec3f v0 = t0 - c;
    const Vec3f v1 = t1 - c;
    const Vec3f v2 = t2 - c;

    // 1) Box face normals (x, y, z): compare the triangle's bounds with the box.
    if (std::max({ v0.x, v1.x, v2.x }) < -h.x || std::min({ v0.x, v1.x, v2.x }) > h.x) return false;
    if (std::max({ v0.y, v1.y, v2.y }) < -h.y || std::min({ v0.y, v1.y, v2.y }) > h.y) return false;
    if (std::max({ v0.z, v1.z, v2.z }) < -h.z || std::min({ v0.z, v1.z, v2.z }) > h.z) return false;

    const Vec3f e0 = v1 - v0;
    const Vec3f e1 = v2 - v1;
    const Vec3f e2 = v0 - v2;

    // 2) Triangle normal: the plane must pass through the box.
    if (separatedOnAxis(e0.CrossProduct(e1), v0, v1, v2, h)) return false;

    // 3) The 9 cross products of box axes with triangle edges.
    const Vec3f boxAxes[3] = { Vec3f(1, 0, 0), Vec3f(0, 1, 0), Vec3f(0, 0, 1) };
    const Vec3f edges[3] = { e0, e1, e2 };
    for (const Vec3f& a : boxAxes)
        for (const Vec3f& e : edges)
            if (separatedOnAxis(a.CrossProduct(e), v0, v1, v2, h)) return false;

    return true; // no separating axis found
}