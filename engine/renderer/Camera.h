// Forge Engine - 3D perspective camera and frustum helper.
#pragma once
#include <cmath>
#include "../core/Math.h"

namespace forge {

class Camera {
public:
    Vec3 position{0.f, 70.f, 0.f};
    float yaw = 0.f;        // radians; 0 = -Z, +PI/2 = +X
    float pitch = 0.f;      // radians; clamped to [-89 deg, +89 deg]
    float fovDeg = 72.f;
    float nearPlane = 0.08f;
    float farPlane = 260.f;

    Vec3 forward() const {
        float cp = std::cos(pitch);
        return Vec3(std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp).normalized();
    }
    Vec3 flatForward() const {
        return Vec3(std::sin(yaw), 0.f, -std::cos(yaw)).normalized();
    }
    Vec3 right() const {
        return Vec3(std::cos(yaw), 0.f, std::sin(yaw)).normalized();
    }
    Vec3 up() const {
        return cross(right(), forward()).normalized();
    }

    void rotate(float dYaw, float dPitch) {
        yaw += dYaw;
        while (yaw > PI) yaw -= 2.f * PI;
        while (yaw < -PI) yaw += 2.f * PI;
        const float lim = 89.0f * (PI / 180.0f);
        pitch = clampf(pitch + dPitch, -lim, lim);
    }

    Mat4 viewMatrix() const {
        return Mat4::lookDir(position, forward(), Vec3(0.f, 1.f, 0.f));
    }
    Mat4 projMatrix(float aspect) const {
        return Mat4::perspective(fovDeg * (PI / 180.f), std::max(0.2f, aspect), nearPlane, farPlane);
    }
    Mat4 viewProjMatrix(float aspect) const {
        return projMatrix(aspect) * viewMatrix();
    }
    Frustum extractFrustum(float aspect) const {
        Frustum f;
        f.extract(viewProjMatrix(aspect));
        return f;
    }
};

}  // namespace forge
