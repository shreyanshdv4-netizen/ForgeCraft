// Forge Engine - math library (vectors, matrices, frustum, AABB).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace forge {

constexpr float PI = 3.14159265358979f;

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float smoothstepf(float t) { return t * t * (3.f - 2.f * t); }
inline int floorDiv(int a, int b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }
inline int floorMod(int a, int b) { int m = a % b; return m < 0 ? m + b : m; }
inline int ifloor(float v) { int i = (int)v; return (v < (float)i) ? i - 1 : i; }

struct Vec2 {
    float x = 0, y = 0;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}
    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    float length() const { return std::sqrt(x * x + y * y); }
};

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
    float operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
    float& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }
    float length() const { return std::sqrt(x * x + y * y + z * z); }
    float lengthSq() const { return x * x + y * y + z * z; }
    Vec3 normalized() const { float l = length(); return l > 1e-6f ? *this / l : Vec3(0, 0, 0); }
};
inline float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline Vec3 lerp(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }

struct IVec3 {
    int x = 0, y = 0, z = 0;
    IVec3() = default;
    IVec3(int x_, int y_, int z_) : x(x_), y(y_), z(z_) {}
    bool operator==(const IVec3& o) const { return x == o.x && y == o.y && z == o.z; }
    bool operator!=(const IVec3& o) const { return !(*this == o); }
};

struct Vec4 { float x = 0, y = 0, z = 0, w = 0; };

// Column-major 4x4 matrix (OpenGL convention).
struct Mat4 {
    float m[16];
    Mat4() { identity(); }
    void identity() { for (int i = 0; i < 16; i++) m[i] = (i % 5 == 0) ? 1.f : 0.f; }
    float& at(int row, int col) { return m[col * 4 + row]; }
    float at(int row, int col) const { return m[col * 4 + row]; }

    Mat4 operator*(const Mat4& b) const {
        Mat4 r;
        for (int c = 0; c < 4; c++)
            for (int rr = 0; rr < 4; rr++) {
                float s = 0;
                for (int k = 0; k < 4; k++) s += at(rr, k) * b.at(k, c);
                r.at(rr, c) = s;
            }
        return r;
    }
    Vec4 operator*(const Vec4& v) const {
        Vec4 r;
        r.x = at(0, 0) * v.x + at(0, 1) * v.y + at(0, 2) * v.z + at(0, 3) * v.w;
        r.y = at(1, 0) * v.x + at(1, 1) * v.y + at(1, 2) * v.z + at(1, 3) * v.w;
        r.z = at(2, 0) * v.x + at(2, 1) * v.y + at(2, 2) * v.z + at(2, 3) * v.w;
        r.w = at(3, 0) * v.x + at(3, 1) * v.y + at(3, 2) * v.z + at(3, 3) * v.w;
        return r;
    }
    Vec3 transformPoint(const Vec3& p) const {
        Vec4 r = (*this) * Vec4{p.x, p.y, p.z, 1.f};
        return {r.x, r.y, r.z};
    }

    static Mat4 perspective(float fovyRad, float aspect, float zn, float zf) {
        Mat4 r;
        float f = 1.f / std::tan(fovyRad * 0.5f);
        for (float& v : r.m) v = 0;
        r.at(0, 0) = f / aspect;
        r.at(1, 1) = f;
        r.at(2, 2) = (zf + zn) / (zn - zf);
        r.at(2, 3) = 2.f * zf * zn / (zn - zf);
        r.at(3, 2) = -1.f;
        return r;
    }
    static Mat4 ortho(float l, float rgt, float b, float t, float n, float f) {
        Mat4 r;
        r.at(0, 0) = 2.f / (rgt - l);
        r.at(1, 1) = 2.f / (t - b);
        r.at(2, 2) = -2.f / (f - n);
        r.at(0, 3) = -(rgt + l) / (rgt - l);
        r.at(1, 3) = -(t + b) / (t - b);
        r.at(2, 3) = -(f + n) / (f - n);
        return r;
    }
    static Mat4 lookDir(const Vec3& eye, const Vec3& fwd, const Vec3& upHint) {
        Vec3 f = fwd.normalized();
        Vec3 s = cross(f, upHint).normalized();
        Vec3 u = cross(s, f);
        Mat4 r;
        r.at(0, 0) = s.x; r.at(0, 1) = s.y; r.at(0, 2) = s.z;
        r.at(1, 0) = u.x; r.at(1, 1) = u.y; r.at(1, 2) = u.z;
        r.at(2, 0) = -f.x; r.at(2, 1) = -f.y; r.at(2, 2) = -f.z;
        r.at(0, 3) = -dot(s, eye);
        r.at(1, 3) = -dot(u, eye);
        r.at(2, 3) = dot(f, eye);
        return r;
    }
    static Mat4 translate(const Vec3& t) {
        Mat4 r;
        r.at(0, 3) = t.x; r.at(1, 3) = t.y; r.at(2, 3) = t.z;
        return r;
    }
    static Mat4 scale(const Vec3& s) {
        Mat4 r;
        r.at(0, 0) = s.x; r.at(1, 1) = s.y; r.at(2, 2) = s.z;
        return r;
    }
    static Mat4 rotateY(float a) {
        Mat4 r;
        float c = std::cos(a), s = std::sin(a);
        r.at(0, 0) = c; r.at(0, 2) = s; r.at(2, 0) = -s; r.at(2, 2) = c;
        return r;
    }
    static Mat4 rotateX(float a) {
        Mat4 r;
        float c = std::cos(a), s = std::sin(a);
        r.at(1, 1) = c; r.at(1, 2) = -s; r.at(2, 1) = s; r.at(2, 2) = c;
        return r;
    }
    static Mat4 rotateZ(float a) {
        Mat4 r;
        float c = std::cos(a), s = std::sin(a);
        r.at(0, 0) = c; r.at(0, 1) = -s; r.at(1, 0) = s; r.at(1, 1) = c;
        return r;
    }
};

struct AABB {
    Vec3 min, max;
    AABB() = default;
    AABB(const Vec3& a, const Vec3& b) : min(a), max(b) {}
    bool intersects(const AABB& o) const {
        return min.x < o.max.x && max.x > o.min.x && min.y < o.max.y && max.y > o.min.y &&
               min.z < o.max.z && max.z > o.min.z;
    }
    AABB offset(const Vec3& d) const { return {min + d, max + d}; }
    Vec3 center() const { return (min + max) * 0.5f; }
};

// View frustum extracted from a view-projection matrix (Gribb/Hartmann).
struct Frustum {
    float planes[6][4];
    void extract(const Mat4& vp) {
        for (int i = 0; i < 4; i++) {
            planes[0][i] = vp.at(3, i) + vp.at(0, i);  // left
            planes[1][i] = vp.at(3, i) - vp.at(0, i);  // right
            planes[2][i] = vp.at(3, i) + vp.at(1, i);  // bottom
            planes[3][i] = vp.at(3, i) - vp.at(1, i);  // top
            planes[4][i] = vp.at(3, i) + vp.at(2, i);  // near
            planes[5][i] = vp.at(3, i) - vp.at(2, i);  // far
        }
        for (auto& p : planes) {
            float l = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            if (l > 0) for (float& v : p) v /= l;
        }
    }
    bool boxVisible(const Vec3& mn, const Vec3& mx) const {
        for (const auto& p : planes) {
            // positive vertex
            float px = p[0] >= 0 ? mx.x : mn.x;
            float py = p[1] >= 0 ? mx.y : mn.y;
            float pz = p[2] >= 0 ? mx.z : mn.z;
            if (p[0] * px + p[1] * py + p[2] * pz + p[3] < 0) return false;
        }
        return true;
    }
};

// Small fast deterministic RNG (xorshift / splitmix).
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed = 0x9E3779B97F4A7C15ull) : s(seed ? seed : 1) {}
    uint64_t next() {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    float nextFloat() { return (float)((next() >> 40) * (1.0 / 16777216.0)); }
    int nextInt(int n) { return n <= 0 ? 0 : (int)(next() % (uint64_t)n); }
    float range(float a, float b) { return a + (b - a) * nextFloat(); }
};

inline uint64_t hash64(int64_t a, int64_t b, int64_t c, uint64_t seed) {
    uint64_t h = seed ^ 0x9E3779B97F4A7C15ull;
    h ^= (uint64_t)a * 0xBF58476D1CE4E5B9ull; h = (h << 31) | (h >> 33);
    h ^= (uint64_t)b * 0x94D049BB133111EBull; h = (h << 27) | (h >> 37);
    h ^= (uint64_t)c * 0xD6E8FEB86659FD93ull;
    h ^= h >> 32; h *= 0xD6E8FEB86659FD93ull; h ^= h >> 32;
    return h;
}

}  // namespace forge
