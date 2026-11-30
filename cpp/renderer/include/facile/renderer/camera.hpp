#pragma once

// Port of crates/horizon-client-render/src/camera.rs.
// The JOML-derived Mat4/Quat operations retain the JOML 1.10.9 MIT notice
// carried by the Rust source (see THIRD_PARTY_NOTICES.md).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <utility>

#include "facile/core/jmath.hpp"
#include "facile/core/trig.hpp"

namespace facile::renderer::camera {

// (float) Math.PI.
inline constexpr float kPi = 3.14159265358979323846f;
// (float) (Math.PI / 180.0).
inline constexpr float kDegToRad = facile::core::trig::kDegToRad;

// Math.min(float, float): NaN wins and -0.0 is below 0.0.
[[nodiscard]] inline float java_min(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<float>::quiet_NaN();
  if (a == 0.0f && b == 0.0f) {
    std::uint32_t ab, bb; std::memcpy(&ab,&a,4); std::memcpy(&bb,&b,4); ab |= bb; float out; std::memcpy(&out,&ab,4); return out;
  }
  return a <= b ? a : b;
}
// Math.max(float, float).
[[nodiscard]] inline float java_max(float a, float b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<float>::quiet_NaN();
  if (a == 0.0f && b == 0.0f) {
    std::uint32_t ab, bb; std::memcpy(&ab,&a,4); std::memcpy(&bb,&b,4); ab &= bb; float out; std::memcpy(&out,&ab,4); return out;
  }
  return a >= b ? a : b;
}
// Mth.lerp(float, float, float).
[[nodiscard]] inline float lerp(float alpha, float p0, float p1) {
  return p0 + alpha * (p1 - p0);
}
// Mth.lerp(double, double, double).
[[nodiscard]] inline double lerp_d(double alpha, double p0, double p1) {
  return p0 + alpha * (p1 - p0);
}
// Mth.wrapDegrees(float).
[[nodiscard]] inline float wrap_degrees(float angle) {
  float normalized = std::fmod(angle, 360.0f);
  if (normalized >= 180.0f) normalized -= 360.0f;
  if (normalized < -180.0f) normalized += 360.0f;
  return normalized;
}
// Mth.clamp(float, float, float).
[[nodiscard]] inline float clamp(float value, float min, float max) {
  if (value < min) return min;
  return java_min(value, max);
}

namespace joml {

inline constexpr float kTau = 6.28318530717958647692f;
inline constexpr float kHalfPi = 1.57079632679489661923f;

// Math.sin(float): java.lang.Math.sin narrowed.
[[nodiscard]] inline float sin(float rad) {
  return static_cast<float>(std::sin(static_cast<double>(rad)));
}
// Math.cosFromSin(float, float).
[[nodiscard]] inline float cos_from_sin(float sin_v, float angle) {
  float cos_v = std::sqrt(1.0f - sin_v * sin_v);
  float a = angle + kHalfPi;
  float b = a - static_cast<float>(static_cast<int>(a / kTau)) * kTau;
  if (static_cast<double>(b) < 0.0) b += kTau;
  return b >= kPi ? -cos_v : cos_v;
}

struct Quat {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
  float w = 1.0f;

  static constexpr Quat identity() { return {0.0f, 0.0f, 0.0f, 1.0f}; }

  friend bool operator==(const Quat&, const Quat&) = default;

  // Quaternionf.rotationYXZ(angleY, angleX, angleZ).
  [[nodiscard]] static Quat rotation_yxz(float angle_y, float angle_x, float angle_z) {
    float sx = sin(angle_x * 0.5f);
    float cx = cos_from_sin(sx, angle_x * 0.5f);
    float sy = sin(angle_y * 0.5f);
    float cy = cos_from_sin(sy, angle_y * 0.5f);
    float sz = sin(angle_z * 0.5f);
    float cz = cos_from_sin(sz, angle_z * 0.5f);
    float x = cy * sx;
    float y = sy * cx;
    float z = sy * sx;
    float w = cy * cx;
    return {
        x * cz + y * sz,
        y * cz - x * sz,
        w * sz - z * cz,
        w * cz + z * sz,
    };
  }
  // Quaternionf.rotationX(angle).
  [[nodiscard]] static Quat rotation_x(float angle) {
    auto [s, c] = half_turn(angle);
    return {s, 0.0f, 0.0f, c};
  }
  // Quaternionf.rotationY(angle).
  [[nodiscard]] static Quat rotation_y(float angle) {
    auto [s, c] = half_turn(angle);
    return {0.0f, s, 0.0f, c};
  }
  // Quaternionf.rotationZ(angle).
  [[nodiscard]] static Quat rotation_z(float angle) {
    auto [s, c] = half_turn(angle);
    return {0.0f, 0.0f, s, c};
  }
  [[nodiscard]] static std::pair<float, float> half_turn(float angle) {
    float s = sin(angle * 0.5f);
    return {s, cos_from_sin(s, angle * 0.5f)};
  }
  // Quaternionf.transform(x, y, z, dest) (Vector3f.rotate).
  [[nodiscard]] std::array<float, 3> transform(std::array<float, 3> v) const {
    auto [vx, vy, vz] = v;
    float xx = x * x;
    float yy = y * y;
    float zz = z * z;
    float ww = w * w;
    float xy = x * y;
    float xz = x * z;
    float yz = y * z;
    float xw = x * w;
    float zw = z * w;
    float yw = y * w;
    float k = 1.0f / (xx + yy + zz + ww);
    return {
        (xx - yy - zz + ww) * k * vx + (2.0f * (xy - zw) * k * vy + 2.0f * (xz + yw) * k * vz),
        2.0f * (xy + zw) * k * vx + ((yy - xx - zz + ww) * k * vy + 2.0f * (yz - xw) * k * vz),
        2.0f * (xz - yw) * k * vx + (2.0f * (yz + xw) * k * vy + (zz - xx - yy + ww) * k * vz),
    };
  }
};

inline constexpr std::uint8_t kPerspective = 1;
inline constexpr std::uint8_t kAffine = 2;
inline constexpr std::uint8_t kIdentity = 4;
inline constexpr std::uint8_t kTranslation = 8;
inline constexpr std::uint8_t kOrthonormal = 16;

struct Mat4 {
  std::array<float, 16> m{};
  std::uint8_t properties = 0;

  static Mat4 identity() {
    Mat4 out;
    out.m = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    out.properties = 30;
    return out;
  }

  friend bool operator==(const Mat4&, const Mat4&) = default;

  [[nodiscard]] float get(std::size_t column, std::size_t row) const { return m[column * 4 + row]; }
  void set(std::size_t column, std::size_t row, float v) { m[column * 4 + row] = v; }

  void reset_unless_identity() {
    if ((properties & kIdentity) == 0) m = identity().m;
  }

  // Matrix4f.translation(x, y, z).
  void translation(float x, float y, float z) {
    reset_unless_identity();
    set(3, 0, x);
    set(3, 1, y);
    set(3, 2, z);
    properties = 26;
  }
  // Matrix4f.setTranslation(x, y, z).
  void set_translation(float x, float y, float z) {
    set(3, 0, x);
    set(3, 1, y);
    set(3, 2, z);
    properties &= static_cast<std::uint8_t>(~(kPerspective | kIdentity));
  }
  // Matrix4f.translate(x, y, z).
  void translate(float x, float y, float z) {
    if ((properties & kIdentity) != 0) {
      translation(x, y, z);
      return;
    }
    for (std::size_t row = 0; row < 4; ++row) {
      float v = get(0, row) * x + (get(1, row) * y + (get(2, row) * z + get(3, row)));
      set(3, row, v);
    }
    properties &= static_cast<std::uint8_t>(~(kPerspective | kIdentity));
  }

 private:
  void rotation_axis(std::size_t axis, float ang) {
    float s = sin(ang);
    float c = cos_from_sin(s, ang);
    reset_unless_identity();
    if (axis == 0) {
      set(1, 1, c); set(1, 2, s); set(2, 1, -s); set(2, 2, c);
    } else if (axis == 1) {
      set(0, 0, c); set(0, 2, -s); set(2, 0, s); set(2, 2, c);
    } else {
      set(0, 0, c); set(0, 1, s); set(1, 0, -s); set(1, 1, c);
    }
    properties = 18;
  }
  void rotate_axis(std::size_t axis, float ang) {
    if ((properties & kIdentity) != 0) {
      rotation_axis(axis, ang);
      return;
    }
    if ((properties & kTranslation) != 0) {
      float tx = get(3, 0), ty = get(3, 1), tz = get(3, 2);
      rotation_axis(axis, ang);
      set_translation(tx, ty, tz);
      return;
    }
    float s = sin(ang);
    float c = cos_from_sin(s, ang);
    Mat4 src = *this;
    if (axis == 0) {
      for (std::size_t row = 0; row < 4; ++row) {
        float l1 = src.get(1, row), l2 = src.get(2, row);
        set(2, row, l1 * -s + l2 * c);
        set(1, row, l1 * c + l2 * s);
      }
    } else if (axis == 1) {
      for (std::size_t row = 0; row < 4; ++row) {
        float l0 = src.get(0, row), l2 = src.get(2, row);
        set(0, row, l0 * c + l2 * -s);
        set(2, row, l0 * s + l2 * c);
      }
    } else {
      // rotateTowardsXY(sin, cos).
      float dx = s, dy = c;
      for (std::size_t row = 0; row < 4; ++row) {
        float l0 = src.get(0, row), l1 = src.get(1, row);
        set(0, row, l0 * dy + l1 * dx);
        set(1, row, l0 * -dx + l1 * dy);
      }
    }
    properties &= static_cast<std::uint8_t>(~(kPerspective | kIdentity | kTranslation));
  }

 public:
  void rotate_x(float ang) { rotate_axis(0, ang); }
  void rotate_y(float ang) { rotate_axis(1, ang); }
  void rotate_z(float ang) { rotate_axis(2, ang); }

  // Matrix4f.rotation(Quaternionfc).
  void rotation(Quat q) {
    float w2 = q.w * q.w, x2 = q.x * q.x, y2 = q.y * q.y, z2 = q.z * q.z;
    float zw = q.z * q.w; float dzw = zw + zw;
    float xy = q.x * q.y; float dxy = xy + xy;
    float xz = q.x * q.z; float dxz = xz + xz;
    float yw = q.y * q.w; float dyw = yw + yw;
    float yz = q.y * q.z; float dyz = yz + yz;
    float xw = q.x * q.w; float dxw = xw + xw;
    reset_unless_identity();
    set(0, 0, w2 + x2 - z2 - y2);
    set(0, 1, dxy + dzw);
    set(0, 2, dxz - dyw);
    set(1, 0, -dzw + dxy);
    set(1, 1, y2 - z2 + w2 - x2);
    set(1, 2, dyz + dxw);
    set(2, 0, dyw + dxz);
    set(2, 1, dyz - dxw);
    set(2, 2, z2 - y2 - x2 + w2);
    properties = static_cast<std::uint8_t>(kAffine | kOrthonormal);
  }

  // Affine matrix of no more specific kind.
  [[nodiscard]] static Mat4 affine(const std::array<float, 16>& cols) {
    Mat4 out;
    out.m = cols;
    out.properties = kAffine;
    return out;
  }

  // Matrix4f.rotate(Quaternionfc) of an affine matrix that is neither identity nor translation.
  void rotate_affine(Quat q) {
    float w2 = q.w * q.w, x2 = q.x * q.x, y2 = q.y * q.y, z2 = q.z * q.z;
    float zw = q.z * q.w; float dzw = zw + zw;
    float xy = q.x * q.y; float dxy = xy + xy;
    float xz = q.x * q.z; float dxz = xz + xz;
    float yw = q.y * q.w; float dyw = yw + yw;
    float yz = q.y * q.z; float dyz = yz + yz;
    float xw = q.x * q.w; float dxw = xw + xw;
    float r[3][3] = {
        {w2 + x2 - z2 - y2, dxy + dzw, dxz - dyw},
        {-dzw + dxy, y2 - z2 + w2 - x2, dyz + dxw},
        {dyw + dxz, dyz - dxw, z2 - y2 - x2 + w2},
    };
    Mat4 src = *this;
    for (int column = 0; column < 3; ++column) {
      for (std::size_t row = 0; row < 3; ++row) {
        float v = src.get(0, row) * r[column][0] + src.get(1, row) * r[column][1] + src.get(2, row) * r[column][2];
        set(column, row, v);
      }
      set(column, 3, 0.0f);
    }
    properties &= static_cast<std::uint8_t>(~(kPerspective | kIdentity | kTranslation));
  }

  // Vector4f.mul(Matrix4fc) of an affine matrix (mulAffine): matrix times v, w kept.
  [[nodiscard]] std::array<float, 3> transform_affine(std::array<float, 4> v) const {
    auto [x, y, z, w] = v;
    std::array<float, 3> out{};
    for (std::size_t row = 0; row < 3; ++row) {
      out[row] = get(0, row) * x + (get(1, row) * y + (get(2, row) * z + get(3, row) * w));
    }
    return out;
  }

  // Matrix4f.invert() of a rotation and translation (invertOrthonormal).
  [[nodiscard]] std::optional<Mat4> invert_orthonormal() const {
    if ((properties & kIdentity) != 0) return identity();
    Mat4 out = *this;
    if ((properties & kTranslation) != 0) {
      for (std::size_t row = 0; row < 3; ++row) out.set(3, row, -get(3, row));
      out.properties = static_cast<std::uint8_t>(kAffine | kTranslation | kOrthonormal);
      return out;
    }
    if ((properties & kOrthonormal) == 0) return std::nullopt;
    auto g = [this](std::size_t c, std::size_t r) { return get(c, r); };
    auto t = [&](std::size_t c) { return -(g(c, 0) * g(3, 0) + g(c, 1) * g(3, 1) + g(c, 2) * g(3, 2)); };
    out.m = {
        g(0,0), g(1,0), g(2,0), 0.0f,
        g(0,1), g(1,1), g(2,1), 0.0f,
        g(0,2), g(1,2), g(2,2), 0.0f,
        t(0),   t(1),   t(2),   1.0f,
    };
    out.properties = static_cast<std::uint8_t>(kAffine | kOrthonormal);
    return out;
  }
};

} // namespace joml

// Minimal glam-compatible types for the few functions that return glam types in Rust.
struct GlmVec3 { float x = 0.0f, y = 0.0f, z = 0.0f; };
struct GlmVec4 { float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f; };
struct GlmQuat {
  float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
  static GlmQuat from_xyzw(float x, float y, float z, float w) { return {x, y, z, w}; }
};
struct GlmMat4 {
  std::array<float, 16> m{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  static GlmMat4 identity() { return {}; }
  static GlmMat4 from_cols_array(const std::array<float, 16>& cols) { return {cols}; }
  [[nodiscard]] const std::array<float, 16>& to_cols_array() const { return m; }
  [[nodiscard]] GlmVec3 transform_vector3(GlmVec3 v) const;
  friend bool operator==(const GlmMat4&, const GlmMat4&) = default;
};

[[nodiscard]] inline GlmMat4 glm_from_quat(GlmQuat q) {
  // glam's Mat4::from_quat for normalized quaternion.
  float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
  float xx = q.x * x2, xy = q.x * y2, xz = q.x * z2;
  float yy = q.y * y2, yz = q.y * z2, zz = q.z * z2;
  float wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
  GlmMat4 out;
  out.m = {
      1.0f - (yy + zz), xy + wz,          xz - wy,          0.0f,
      xy - wz,          1.0f - (xx + zz), yz + wx,          0.0f,
      xz + wy,          yz - wx,          1.0f - (xx + yy), 0.0f,
      0.0f,             0.0f,             0.0f,             1.0f,
  };
  return out;
}

[[nodiscard]] inline GlmMat4 glm_from_axis_angle(GlmVec3 axis, float angle) {
  float c = std::cos(angle);
  float s = std::sin(angle);
  float t = 1.0f - c;
  float x = axis.x, y = axis.y, z = axis.z;
  GlmMat4 out;
  out.m = {
      t * x * x + c,     t * x * y + s * z, t * x * z - s * y, 0.0f,
      t * x * y - s * z, t * y * y + c,     t * y * z + s * x, 0.0f,
      t * x * z + s * y, t * y * z - s * x, t * z * z + c,     0.0f,
      0.0f,              0.0f,              0.0f,              1.0f,
  };
  return out;
}

[[nodiscard]] inline GlmMat4 glm_from_scale(GlmVec3 v) {
  GlmMat4 out;
  out.m = {v.x,0,0,0, 0,v.y,0,0, 0,0,v.z,0, 0,0,0,1};
  return out;
}

[[nodiscard]] inline GlmMat4 glm_mul(const GlmMat4& a, const GlmMat4& b) {
  GlmMat4 out{};
  for (int col = 0; col < 4; ++col) {
    for (int row = 0; row < 4; ++row) {
      float sum = 0.0f;
      for (int k = 0; k < 4; ++k) sum += a.m[k * 4 + row] * b.m[col * 4 + k];
      out.m[col * 4 + row] = sum;
    }
  }
  return out;
}

[[nodiscard]] inline GlmVec4 glm_mul_vec4(const GlmMat4& m, GlmVec4 v) {
  GlmVec4 out{};
  out.x = m.m[0] * v.x + m.m[4] * v.y + m.m[8] * v.z + m.m[12] * v.w;
  out.y = m.m[1] * v.x + m.m[5] * v.y + m.m[9] * v.z + m.m[13] * v.w;
  out.z = m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z + m.m[14] * v.w;
  out.w = m.m[3] * v.x + m.m[7] * v.y + m.m[11] * v.z + m.m[15] * v.w;
  return out;
}

[[nodiscard]] inline GlmVec3 glm_transform_vector3(const GlmMat4& m, GlmVec3 v) {
  GlmVec4 r = glm_mul_vec4(m, {v.x, v.y, v.z, 0.0f});
  return {r.x, r.y, r.z};
}
inline GlmVec3 GlmMat4::transform_vector3(GlmVec3 v) const { return glm_transform_vector3(*this, v); }

[[nodiscard]] inline GlmMat4 glm_inverse(const GlmMat4& mat) {
  // General 4x4 inverse (sufficient for tests/near_plane_bounds).
  const float* m = mat.m.data();
  float inv[16];
  inv[0] = m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
  inv[4] = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
  inv[8] = m[4]*m[9]*m[15] - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
  inv[12] = -m[4]*m[9]*m[14] + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
  inv[1] = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
  inv[5] = m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
  inv[9] = -m[0]*m[9]*m[15] + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
  inv[13] = m[0]*m[9]*m[14] - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
  inv[2] = m[1]*m[6]*m[15] - m[1]*m[7]*m[14] - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7] - m[13]*m[3]*m[6];
  inv[6] = -m[0]*m[6]*m[15] + m[0]*m[7]*m[14] + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7] + m[12]*m[3]*m[6];
  inv[10] = m[0]*m[5]*m[15] - m[0]*m[7]*m[13] - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7] - m[12]*m[3]*m[5];
  inv[14] = -m[0]*m[5]*m[14] + m[0]*m[6]*m[13] + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6] + m[12]*m[2]*m[5];
  inv[3] = -m[1]*m[6]*m[11] + m[1]*m[7]*m[10] + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7] + m[9]*m[3]*m[6];
  inv[7] = m[0]*m[6]*m[11] - m[0]*m[7]*m[10] - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7] - m[8]*m[3]*m[6];
  inv[11] = -m[0]*m[5]*m[11] + m[0]*m[7]*m[9] + m[4]*m[1]*m[11] - m[4]*m[3]*m[9] - m[8]*m[1]*m[7] + m[8]*m[3]*m[5];
  inv[15] = m[0]*m[5]*m[10] - m[0]*m[6]*m[9] - m[4]*m[1]*m[10] + m[4]*m[2]*m[9] + m[8]*m[1]*m[6] - m[8]*m[2]*m[5];
  float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
  GlmMat4 out{};
  if (det == 0.0f) return out;
  det = 1.0f / det;
  for (int i = 0; i < 16; ++i) out.m[i] = inv[i] * det;
  return out;
}

using joml::Mat4;
using joml::Quat;

// Camera.getViewRotationMatrix to the last bit.
[[nodiscard]] inline std::pair<GlmMat4, GlmMat4> view_rotation_matrix(float yaw, float pitch) {
  Quat q = Quat::rotation_yxz(kPi - yaw * kDegToRad, -pitch * kDegToRad, 0.0f);
  Mat4 m = Mat4::identity();
  m.rotation(Quat{-q.x, -q.y, -q.z, q.w});
  auto inv = m.invert_orthonormal();
  Mat4 inverse = inv ? *inv : Mat4::identity();
  return {GlmMat4::from_cols_array(m.m), GlmMat4::from_cols_array(inverse.m)};
}

// Camera-relative world view used by terrain, sky and the first-person hand.
[[nodiscard]] inline GlmMat4 view_matrix(float yaw, float pitch) {
  Quat q = Quat::rotation_yxz(kPi - yaw * kDegToRad, -pitch * kDegToRad, 0.0f);
  return glm_from_quat(GlmQuat::from_xyzw(-q.x, -q.y, -q.z, q.w));
}

enum class CameraType {
  FirstPerson,
  ThirdPersonBack,
  ThirdPersonFront,
};

[[nodiscard]] inline bool is_first_person(CameraType t) { return t == CameraType::FirstPerson; }
[[nodiscard]] inline bool is_mirrored(CameraType t) { return t == CameraType::ThirdPersonFront; }
[[nodiscard]] inline CameraType cycle(CameraType t) {
  switch (t) {
    case CameraType::FirstPerson: return CameraType::ThirdPersonBack;
    case CameraType::ThirdPersonBack: return CameraType::ThirdPersonFront;
    case CameraType::ThirdPersonFront: return CameraType::FirstPerson;
  }
  return CameraType::FirstPerson;
}

enum class UseItem { Bow, Spyglass, Other };

struct FovPlayer {
  bool flying = false;
  float walking_speed = 0.0f;
  double movement_speed = 0.0;
  std::optional<std::pair<UseItem, int>> using_item;
};

[[nodiscard]] inline float field_of_view_modifier(const FovPlayer& p, bool first_person, float effect_scale) {
  float modifier = 1.0f;
  if (p.flying) modifier *= 1.1f;
  float walking_speed = p.walking_speed;
  if (walking_speed != 0.0f) {
    float speed_factor = static_cast<float>(p.movement_speed) / walking_speed;
    modifier *= (speed_factor + 1.0f) / 2.0f;
  }
  if (p.using_item.has_value()) {
    auto [item, ticks] = *p.using_item;
    if (item == UseItem::Bow) {
      float scale = java_min(static_cast<float>(ticks) / 20.0f, 1.0f);
      modifier *= 1.0f - scale * scale * 0.15f;
    } else if (item == UseItem::Spyglass && first_person) {
      return 0.1f;
    }
  }
  return lerp(effect_scale, 1.0f, modifier);
}

struct LivingCamera {
  float scale = 1.0f;
  double camera_distance = 0.0;
  std::optional<std::optional<float>> sleeping;
  std::optional<int> dead;
};

struct CameraEntity {
  std::array<double, 3> position{0, 0, 0};
  std::array<double, 3> previous{0, 0, 0};
  float x_rot = 0.0f;
  float y_rot = 0.0f;
  float x_rot_o = 0.0f;
  float y_rot_o = 0.0f;
  float eye_height = 0.0f;
  std::optional<LivingCamera> living;
  std::optional<std::pair<float, double>> mount;
};

[[nodiscard]] inline float view_x_rot(const CameraEntity& e, float partial) {
  if (partial == 1.0f) return e.x_rot;
  return lerp(partial, e.x_rot_o, e.x_rot);
}
[[nodiscard]] inline float view_y_rot(const CameraEntity& e, float partial) {
  if (partial == 1.0f) return e.y_rot;
  return e.y_rot_o + partial * wrap_degrees(e.y_rot - e.y_rot_o);
}

enum class CameraFluid { None, Water, Lava, PowderSnow };

struct NearPlane {
  std::array<double, 3> forward{0, 0, 0};
  std::array<double, 3> left{0, 0, 0};
  std::array<double, 3> up{0, 0, 0};

  [[nodiscard]] std::array<std::array<double, 3>, 5> points() const {
    auto corner = [&](double up_s, double left_s) -> std::array<double, 3> {
      return {
          forward[0] + up[0] * up_s + left[0] * left_s,
          forward[1] + up[1] * up_s + left[1] * left_s,
          forward[2] + up[2] * up_s + left[2] * left_s,
      };
    };
    return {forward, corner(1.0, 1.0), corner(1.0, -1.0), corner(-1.0, 1.0), corner(-1.0, -1.0)};
  }
};

struct Camera {
  float eye_height = 0.0f;
  float eye_height_old = 0.0f;
  float fov_modifier = 0.0f;
  float old_fov_modifier = 0.0f;
  std::array<double, 3> position{0, 0, 0};
  float x_rot = 0.0f;
  float y_rot = 0.0f;
  Quat rotation = Quat::identity();
  std::array<float, 3> forwards{0.0f, 0.0f, -1.0f};
  std::array<float, 3> up{0.0f, 1.0f, 0.0f};
  std::array<float, 3> left{-1.0f, 0.0f, 0.0f};
  bool detached = false;
  std::array<double, 3> eye{0, 0, 0};
  std::array<float, 2> eye_rotation{0.0f, 0.0f};

  void tick(std::optional<float> entity_eye_height, float target_fov_modifier) {
    if (entity_eye_height.has_value()) {
      eye_height_old = eye_height;
      eye_height += (*entity_eye_height - eye_height) * 0.5f;
    }
    old_fov_modifier = fov_modifier;
    fov_modifier += (target_fov_modifier - fov_modifier) * 0.5f;
    fov_modifier = clamp(fov_modifier, 0.1f, 1.5f);
  }

  void set_rotation(float y_rot_, float x_rot_) {
    x_rot = x_rot_;
    y_rot = y_rot_;
    rotation = Quat::rotation_yxz(kPi - y_rot_ * kDegToRad, -x_rot_ * kDegToRad, 0.0f);
    forwards = rotation.transform({0.0f, 0.0f, -1.0f});
    up = rotation.transform({0.0f, 1.0f, 0.0f});
    left = rotation.transform({-1.0f, 0.0f, 0.0f});
  }

  [[nodiscard]] NearPlane near_plane(float fov, float width, float height) const {
    double z_near = static_cast<double>(0.05f);
    double aspect = static_cast<double>(width) / static_cast<double>(height);
    double plane_height = facile::core::jmath::tan(static_cast<double>(fov * kDegToRad) / 2.0) * z_near;
    auto scale = [](std::array<float, 3> v, double by) -> std::array<double, 3> {
      return {static_cast<double>(v[0]) * by, static_cast<double>(v[1]) * by, static_cast<double>(v[2]) * by};
    };
    return {scale(forwards, z_near), scale(left, plane_height * aspect), scale(up, plane_height)};
  }

  void move_by(float forwards_, float up_, float right_) {
    auto offset = rotation.transform({right_, up_, -forwards_});
    position[0] += static_cast<double>(offset[0]);
    position[1] += static_cast<double>(offset[1]);
    position[2] += static_cast<double>(offset[2]);
  }

  void align_with_entity(const CameraEntity& entity, float partial, CameraType camera_type,
                         const std::function<std::optional<std::array<double, 3>>(std::array<double, 3>, std::array<double, 3>)>& clip) {
    align_with_entity_distance(entity, partial, camera_type, [](float d) { return d; }, clip);
  }

  void align_with_entity_distance(
      const CameraEntity& entity, float partial, CameraType camera_type,
      const std::function<float(float)>& adjust_distance,
      const std::function<std::optional<std::array<double, 3>>(std::array<double, 3>, std::array<double, 3>)>& clip) {
    set_rotation(view_y_rot(entity, partial), view_x_rot(entity, partial));
    double p = static_cast<double>(partial);
    position = {
        lerp_d(p, entity.previous[0], entity.position[0]),
        lerp_d(p, entity.previous[1], entity.position[1]) + static_cast<double>(lerp(partial, eye_height_old, eye_height)),
        lerp_d(p, entity.previous[2], entity.position[2]),
    };
    eye = position;
    eye_rotation = {y_rot, x_rot};
    detached = !is_first_person(camera_type);
    if (detached) {
      if (is_mirrored(camera_type)) {
        set_rotation(y_rot + 180.0f, -x_rot);
      }
      float distance = 4.0f;
      float scale = 1.0f;
      if (entity.living.has_value()) {
        scale = entity.living->scale;
        distance = static_cast<float>(entity.living->camera_distance);
      }
      float mount_scale = scale;
      float mount_distance = distance;
      if (entity.mount.has_value()) {
        mount_scale = entity.mount->first;
        mount_distance = static_cast<float>(entity.mount->second);
      }
      float vanilla = java_max(scale * distance, mount_scale * mount_distance);
      float adjusted = adjust_distance(vanilla);
      float dist = (std::isfinite(adjusted) && adjusted >= 0.0f && adjusted <= 1024.0f) ? adjusted : vanilla;
      float zoom = max_zoom(dist, clip);
      move_by(-zoom, 0.0f, 0.0f);
    } else if (entity.living.has_value() && entity.living->sleeping.has_value()) {
      auto bed = *entity.living->sleeping;
      set_rotation(bed.has_value() ? (*bed - 180.0f) : 0.0f, 0.0f);
      move_by(0.0f, 0.15f, 0.0f);
    }
  }

  [[nodiscard]] float max_zoom(
      float distance,
      const std::function<std::optional<std::array<double, 3>>(std::array<double, 3>, std::array<double, 3>)>& clip) const {
    std::array<double, 3> at = position;
    for (int i = 0; i < 8; ++i) {
      std::array<float, 3> offset{
          static_cast<float>((i & 1) * 2 - 1),
          static_cast<float>(((i >> 1) & 1) * 2 - 1),
          static_cast<float>(((i >> 2) & 1) * 2 - 1),
      };
      std::array<double, 3> from{
          at[0] + static_cast<double>(offset[0] * 0.1f),
          at[1] + static_cast<double>(offset[1] * 0.1f),
          at[2] + static_cast<double>(offset[2] * 0.1f),
      };
      double back = static_cast<double>(-distance);
      std::array<double, 3> to{
          from[0] + static_cast<double>(forwards[0]) * back,
          from[1] + static_cast<double>(forwards[1]) * back,
          from[2] + static_cast<double>(forwards[2]) * back,
      };
      auto hit = clip(from, to);
      if (hit.has_value()) {
        double dx = (*hit)[0] - at[0], dy = (*hit)[1] - at[1], dz = (*hit)[2] - at[2];
        float dist_sq = static_cast<float>(dx * dx + dy * dy + dz * dz);
        if (dist_sq < distance * distance) distance = std::sqrt(dist_sq);
      }
    }
    return distance;
  }

  [[nodiscard]] float calculate_fov(float partial, int fov_option, float effect_scale,
                                    std::optional<int> dead, CameraFluid fluid, bool panoramic) const;
  [[nodiscard]] float calculate_hud_fov(float partial, float effect_scale,
                                        std::optional<int> dead, CameraFluid fluid) const;
};

[[nodiscard]] inline float depth_far(int render_distance_chunks, int cloud_range_chunks) {
  return std::max(static_cast<float>(render_distance_chunks) * 16.0f * 4.0f,
                  static_cast<float>(cloud_range_chunks * 16));
}

[[nodiscard]] inline std::array<float, 16> perspective(float fov_degrees, float width, float height,
                                                       float near, float far, bool zero_to_one) {
  float h = static_cast<float>(facile::core::jmath::tan(static_cast<double>(fov_degrees * kDegToRad * 0.5f)));
  float aspect = width / height;
  std::array<float, 16> m{};
  m[0] = 1.0f / (h * aspect);
  m[5] = 1.0f / h;
  float e = 1.0e-6f;
  bool far_inf = far > 0.0f && std::isinf(far);
  bool near_inf = near > 0.0f && std::isinf(near);
  if (far_inf) {
    m[10] = e - 1.0f;
    m[14] = (e - (zero_to_one ? 1.0f : 2.0f)) * near;
  } else if (near_inf) {
    m[10] = (zero_to_one ? 0.0f : 1.0f) - e;
    m[14] = ((zero_to_one ? 1.0f : 2.0f) - e) * far;
  } else {
    m[10] = (zero_to_one ? far : far + near) / (near - far);
    m[14] = (zero_to_one ? far : far + far) * near / (near - far);
  }
  m[11] = -1.0f;
  return m;
}

[[nodiscard]] inline std::pair<std::array<double, 3>, std::array<double, 3>> near_plane_bounds(
    float fov_degrees, float width, float height, float yaw, float pitch, float far) {
  GlmMat4 projection = GlmMat4::from_cols_array(perspective(fov_degrees, width, height, 0.05f, far, true));
  GlmMat4 clip_to_world = glm_inverse(glm_mul(projection, view_matrix(yaw, pitch)));
  std::array<double, 3> min{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
  std::array<double, 3> max{-std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
  std::array<std::pair<float, float>, 4> corners{{{-1.0f,-1.0f},{1.0f,-1.0f},{1.0f,1.0f},{-1.0f,1.0f}}};
  for (auto [x, y] : corners) {
    GlmVec4 p = glm_mul_vec4(clip_to_world, {x, y, -1.0f, 1.0f});
    std::array<double, 3> pt{static_cast<double>(p.x / p.w), static_cast<double>(p.y / p.w), static_cast<double>(p.z / p.w)};
    for (int k = 0; k < 3; ++k) {
      min[k] = std::min(min[k], pt[k]);
      max[k] = std::max(max[k], pt[k]);
    }
  }
  return {min, max};
}

[[nodiscard]] inline std::array<float, 16> hand_projection(float hud_fov, float width, float height, float far) {
  return perspective(hud_fov, width, height, far, 0.05f, true);
}

[[nodiscard]] inline float modify_fov_based_on_death_or_fluid(
    float partial, float fov, float effect_scale, std::optional<int> dead, CameraFluid fluid) {
  if (dead.has_value()) {
    float duration = java_min(static_cast<float>(*dead) + partial, 20.0f);
    fov /= (1.0f - 500.0f / (duration + 500.0f)) * 2.0f + 1.0f;
  }
  if (fluid == CameraFluid::Lava || fluid == CameraFluid::Water) {
    fov *= lerp(effect_scale, 1.0f, 0.85714287f);
  }
  return fov;
}

inline float calculate_fov(const Camera& cam, float partial, int fov_option, float effect_scale,
                           std::optional<int> dead, CameraFluid fluid, bool panoramic) {
  if (panoramic) return 90.0f;
  float fov = static_cast<float>(fov_option) * lerp(partial, cam.old_fov_modifier, cam.fov_modifier);
  return modify_fov_based_on_death_or_fluid(partial, fov, effect_scale, dead, fluid);
}
inline float calculate_hud_fov(const Camera&, float partial, float effect_scale,
                               std::optional<int> dead, CameraFluid fluid) {
  return modify_fov_based_on_death_or_fluid(partial, 70.0f, effect_scale, dead, fluid);
}
inline float Camera::calculate_fov(float partial, int fov_option, float effect_scale,
                                   std::optional<int> dead, CameraFluid fluid, bool panoramic) const {
  return camera::calculate_fov(*this, partial, fov_option, effect_scale, dead, fluid, panoramic);
}
inline float Camera::calculate_hud_fov(float partial, float effect_scale,
                                       std::optional<int> dead, CameraFluid fluid) const {
  return camera::calculate_hud_fov(*this, partial, effect_scale, dead, fluid);
}

struct AvatarBob {
  float walk_dist = 0.0f;
  float walk_dist_o = 0.0f;
  float bob = 0.0f;
  float bob_o = 0.0f;
  std::array<double, 3> cloak{0, 0, 0};
  std::array<double, 3> cloak_o{0, 0, 0};

  void tick(std::array<double, 3> position) {
    walk_dist_o = walk_dist;
    cloak_o = cloak;
    for (int i = 0; i < 3; ++i) {
      double d = position[i] - cloak[i];
      if (d > 10.0 || d < -10.0) {
        cloak[i] = position[i];
        cloak_o[i] = position[i];
      } else {
        cloak[i] += d * 0.25;
      }
    }
  }

  [[nodiscard]] float interpolated_bob(float partial) const { return lerp(partial, bob_o, bob); }
  [[nodiscard]] float backwards_interpolated_walk_distance(float partial) const {
    float wda = walk_dist - walk_dist_o;
    return -(walk_dist + wda * partial);
  }

  [[nodiscard]] std::array<float, 3> cape(float partial, std::array<double, 3> position,
                                          float body_yaw, float fall_flying_scale) const {
    std::array<double, 3> d{
        lerp_d(static_cast<double>(partial), cloak_o[0], cloak[0]) - position[0],
        lerp_d(static_cast<double>(partial), cloak_o[1], cloak[1]) - position[1],
        lerp_d(static_cast<double>(partial), cloak_o[2], cloak[2]) - position[2],
    };
    double rad = static_cast<double>(body_yaw * kDegToRad);
    double sin_v = static_cast<double>(facile::core::trig::sin(rad));
    double cos_v = static_cast<double>(-facile::core::trig::cos(rad));
    float flap = std::clamp(static_cast<float>(d[1]) * 10.0f, -6.0f, 32.0f);
    float lean = std::clamp(static_cast<float>((d[0] * sin_v + d[2] * cos_v)) * 100.0f * (1.0f - fall_flying_scale),
                            0.0f, 150.0f);
    float lean2 = std::clamp(static_cast<float>((d[0] * cos_v - d[2] * sin_v)) * 100.0f, -20.0f, 20.0f);
    float bob_i = interpolated_bob(partial);
    float walk = lerp(partial, walk_dist_o, walk_dist);
    flap += facile::core::trig::sin(static_cast<double>(walk * 6.0f)) * 32.0f * bob_i;
    return {flap, lean, lean2};
  }

  void add_walked(float dx, float dz) { walk_dist += std::sqrt(dx * dx + dz * dz) * 0.6f; }

  void update_bob(bool on_ground_alive_not_swimming, std::array<double, 3> velocity) {
    float target = 0.0f;
    if (on_ground_alive_not_swimming) {
      target = java_min(0.1f, static_cast<float>(std::sqrt(velocity[0] * velocity[0] + velocity[2] * velocity[2])));
    }
    bob_o = bob;
    bob += (target - bob) * 0.4f;
  }
  void reset_bob() { bob_o = bob; bob = 0.0f; }
};

struct HurtBob {
  float hurt_time = 0.0f;
  int hurt_duration = 0;
  float hurt_dir = 0.0f;
  std::optional<float> death_time;
};

struct BobState {
  std::optional<HurtBob> living;
  std::optional<std::pair<float, float>> player; // (walk, bob)
};

inline void rotate_degrees(Mat4& m, int axis, float degrees) {
  float ang = degrees * kDegToRad;
  if (axis == 0) m.rotate_x(ang);
  else if (axis == 1) m.rotate_y(ang);
  else m.rotate_z(ang);
}

inline void bob_hurt(const BobState& state, double damage_tilt_strength, Mat4& pose) {
  if (!state.living.has_value()) return;
  const HurtBob& living = *state.living;
  float hurt = living.hurt_time;
  if (living.death_time.has_value()) {
    float duration = java_min(*living.death_time, 20.0f);
    rotate_degrees(pose, 2, 40.0f - 8000.0f / (duration + 200.0f));
  }
  if (hurt < 0.0f) return;
  hurt /= static_cast<float>(living.hurt_duration);
  hurt = facile::core::trig::sin(static_cast<double>(hurt * hurt * hurt * hurt * kPi));
  float rr = living.hurt_dir;
  rotate_degrees(pose, 1, -rr);
  float tilt = static_cast<float>(static_cast<double>(-hurt) * 14.0 * damage_tilt_strength);
  rotate_degrees(pose, 2, tilt);
  rotate_degrees(pose, 1, rr);
}

inline void bob_view(const BobState& state, Mat4& pose) {
  if (!state.player.has_value()) return;
  auto [walk, bob] = *state.player;
  pose.translate(facile::core::trig::sin(static_cast<double>(walk * kPi)) * bob * 0.5f,
                 -std::abs(facile::core::trig::cos(static_cast<double>(walk * kPi)) * bob),
                 0.0f);
  rotate_degrees(pose, 2, facile::core::trig::sin(static_cast<double>(walk * kPi)) * bob * 3.0f);
  rotate_degrees(pose, 0, std::abs(facile::core::trig::cos(static_cast<double>(walk * kPi - 0.2f)) * bob) * 5.0f);
}

[[nodiscard]] inline Mat4 bob_matrix(const BobState& state, double damage_tilt_strength, bool bob_view_option) {
  Mat4 pose = Mat4::identity();
  bob_hurt(state, damage_tilt_strength, pose);
  if (bob_view_option) bob_view(state, pose);
  return pose;
}

[[nodiscard]] inline GlmMat4 spinning_effect_matrix(float intensity, float angle_degrees) {
  if (intensity <= 0.0f) return GlmMat4::identity();
  float skew = 5.0f / (intensity * intensity + 5.0f) - intensity * 0.04f;
  skew *= skew;
  GlmVec3 axis{0.0f, std::sqrt(2.0f) / 2.0f, std::sqrt(2.0f) / 2.0f};
  float angle = angle_degrees * kDegToRad;
  return glm_mul(glm_mul(glm_from_axis_angle(axis, angle),
                         glm_from_scale({1.0f / skew, 1.0f, 1.0f})),
                 glm_from_axis_angle(axis, -angle));
}

} // namespace facile::renderer::camera
