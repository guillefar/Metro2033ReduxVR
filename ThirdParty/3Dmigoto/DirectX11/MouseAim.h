#pragma once
// Keyboard and mouse mode. The Frame/Index/Touch controllers are ignored and
// the weapon hand is supplied by a virtual device instead: the head owns the
// view, mouse X keeps turning the body through Metro's own look input, and
// mouse Y (which head tracking otherwise discards) pitches only the weapon.
// Pure math in OpenVR tracking space: +X right, +Y up, -Z forward, row major.
#include <cmath>
#include <cstring>

namespace MouseAim {
// Unused OpenVR slots. Real devices are assigned from zero upwards.
constexpr unsigned SupportDevice = 62;
constexpr unsigned WeaponDevice = 63;
constexpr float MaxPitch = 1.3089969f; // 75 degrees
constexpr float AimSeconds = 0.12f;    // hip to sights

inline float ClampPitch(float pitch) {
    if (!std::isfinite(pitch)) return 0.f;
    return pitch > MaxPitch ? MaxPitch : pitch < -MaxPitch ? -MaxPitch : pitch;
}
inline void Multiply3(const float a[9], const float b[9], float out[9]) {
    float r[9];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            r[3*i+j] = a[3*i]*b[j] + a[3*i+1]*b[3+j] + a[3*i+2]*b[6+j];
    std::memcpy(out, r, sizeof(r));
}
// The older one-hand path assumes a tilted grip axis (see GetControllerAim).
// Give the virtual device that same fixed barrel axis, so every consumer of
// the raw pose and of the named aim pose agrees on one direction.
// Columns are the aim axes expressed in the device frame.
inline void DeviceFromAim(float out[9]) {
    constexpr float tilt = 64.6f * 0.0174532925f - 0.06720f, yaw = -0.46304f;
    const float v[3] = { -std::sin(yaw), -std::sin(tilt)*std::cos(yaw), -std::cos(tilt)*std::cos(yaw) };
    // Shortest rotation taking aim forward (0,0,-1) to the barrel axis v.
    const float ax = v[1], ay = -v[0], k = 1.f / (1.f - v[2]);
    const float r[9] = {
        1.f - ay*ay*k, ax*ay*k,       ay,
        ax*ay*k,       1.f - ax*ax*k, -ax,
        -ay,           ax,            1.f - (ax*ax + ay*ay)*k };
    std::memcpy(out, r, sizeof(r));
}
struct Input {
    float head[12];      // tracking from head
    float body[9];       // level body heading (the mod's yaw reference)
    float pitch;         // radians, positive up
    float sights;        // 0 hip, 1 eye on the sights
    float eyeRight;      // aiming eye, metres right of the head centre
    float sightGrip[3];  // grip from eye while sighted, in aim axes, metres
};
// Rotation of the barrel, and the grip point it is held at.
inline void Aim(const Input& in, float rotation[9], float grip[3]) {
    const float c = std::cos(in.pitch), s = std::sin(in.pitch);
    const float up[9] = { 1,0,0, 0,c,-s, 0,s,c };
    Multiply3(in.body, up, rotation);
    // At the hip the arm swings about a point near the right shoulder.
    constexpr float shoulder[3] = { .10f, -.16f, 0.f }, arm[3] = { 0.f, -.08f, -.34f };
    const float t = in.sights < 0 ? 0 : in.sights > 1 ? 1 : in.sights;
    const float w = t*t*(3 - 2*t);
    for (int i = 0; i < 3; ++i) {
        const float* b = in.body + 3*i; const float* r = rotation + 3*i;
        const float hip = b[0]*shoulder[0] + b[1]*shoulder[1] + b[2]*shoulder[2]
            + r[0]*arm[0] + r[1]*arm[1] + r[2]*arm[2];
        const float eye = in.head[4*i]*in.eyeRight
            + r[0]*in.sightGrip[0] + r[1]*in.sightGrip[1] + r[2]*in.sightGrip[2];
        grip[i] = in.head[4*i+3] + hip + (eye - hip)*w;
    }
}
inline void DevicePose(const float rotation[9], const float position[3], float out[12]) {
    float t[9], inverse[9], r[9];
    DeviceFromAim(t);
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) inverse[3*i+j] = t[3*j+i];
    Multiply3(rotation, inverse, r);
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) out[4*i+j] = r[3*i+j];
        out[4*i+3] = position[i];
    }
}
// Metro's own aimed pose puts the sights on the native view axis, so the
// native palm position is the grip offset for any gun and optic. Only the
// sideways and vertical parts matter for alignment. The hip pose, a draw or a
// reload fails these bounds and keeps an ordinary rifle offset.
inline void SightGrip(bool valid, const float palm[3], float units, float gunScale, float out[3]) {
    out[0] = 0.f; out[1] = -.08f; out[2] = -.30f;
    if (!valid || !(units > 0) || !(gunScale > 0)) return;
    const float x = palm[0]/units*gunScale, y = palm[1]/units*gunScale, z = palm[2]/units;
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)
        || std::fabs(x) > .06f || y > -.02f || y < -.20f) return;
    out[0] = x; out[1] = y;
    out[2] = -(z < .20f ? .20f : z > .45f ? .45f : z);
}
}
