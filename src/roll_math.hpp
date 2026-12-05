#pragma once
#include "camera_math.hpp"
#include <array>
#include <cstdint>

namespace dirt_town_tobii {
// Verified full-build View constant-buffer layout. Matrices are column-major.
inline constexpr std::size_t kNativeViewSize = 0x850;
inline constexpr std::size_t kNativeInverseVpOffset = 64;
inline constexpr std::size_t kNativeViewOffset = 192;
using CameraMatrix = std::array<float, 16>;
using NativeViewBytes = std::array<unsigned char, kNativeViewSize>;

struct RollMatrices {
    CameraMatrix view_projection{}, inverse_view_projection{}, view{};
};

inline CameraMatrix matrix_product(const CameraMatrix& a, const CameraMatrix& b) {
    CameraMatrix result{};
    for (unsigned c = 0; c < 4; ++c)
        for (unsigned r = 0; r < 4; ++r) {
            double value = 0;
            for (unsigned k = 0; k < 4; ++k)
                value += static_cast<double>(a[k * 4 + r]) * b[c * 4 + k];
            result[c * 4 + r] = static_cast<float>(value);
        }
    return result;
}

inline bool finite_matrix(const CameraMatrix& matrix) {
    for (float value : matrix) if (!std::isfinite(value)) return false;
    return true;
}

inline bool inverse_matrix(const CameraMatrix& input, CameraMatrix& output) {
    if (!finite_matrix(input)) return false;
    double rows[4][8]{};
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c) {
            rows[r][c] = input[c * 4 + r];
            rows[r][c + 4] = r == c ? 1.0 : 0.0;
        }
    for (unsigned c = 0; c < 4; ++c) {
        unsigned pivot = c;
        for (unsigned r = c + 1; r < 4; ++r)
            if (std::abs(rows[r][c]) > std::abs(rows[pivot][c])) pivot = r;
        if (std::abs(rows[pivot][c]) < 1e-14) return false;
        for (unsigned k = 0; k < 8; ++k) std::swap(rows[c][k], rows[pivot][k]);
        const double scale = rows[c][c];
        for (unsigned k = 0; k < 8; ++k) rows[c][k] /= scale;
        for (unsigned r = 0; r < 4; ++r) {
            if (r == c) continue;
            const double factor = rows[r][c];
            for (unsigned k = 0; k < 8; ++k) rows[r][k] -= factor * rows[c][k];
        }
    }
    CameraMatrix result{};
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c)
            result[c * 4 + r] = static_cast<float>(rows[r][c + 4]);
    if (!finite_matrix(result)) return false;
    output = result;
    return true;
}

inline CameraMatrix native_view_matrix(const NativeCamera& camera) {
    const double cy = std::cos(camera.yaw), sy = std::sin(camera.yaw);
    const double cp = std::cos(camera.pitch), sp = std::sin(camera.pitch);
    // Native rendering subtracts the double-precision camera origin before
    // matrix multiplication, so the View matrix has no world translation.
    return {static_cast<float>(cy), static_cast<float>(-sy * sp), static_cast<float>(-sy * cp), 0,
            0, static_cast<float>(cp), static_cast<float>(-sp), 0,
            static_cast<float>(sy), static_cast<float>(cy * sp), static_cast<float>(cy * cp), 0,
            0, 0, 0, 1};
}

// Use the native projection result, including its aspect, FOV, clipping,
// off-axis terms and depth convention. Only the local camera rotation changes.
inline bool prepare_roll_matrices(const NativeCamera& camera, double roll_deg,
                                  const CameraMatrix& native_view_projection,
                                  RollMatrices& output) {
    if (!valid_native_camera(camera) || !std::isfinite(roll_deg) ||
        std::abs(roll_deg) > 360 || !finite_matrix(native_view_projection)) return false;
    RollMatrices result{};
    const auto native_view = native_view_matrix(camera);
    if (roll_deg == 0) {
        result.view_projection = native_view_projection;
        result.view = native_view;
    } else {
        CameraMatrix inverse_view{};
        // Invert the float basis instead of assuming perfect orthonormality;
        // this also avoids adding camera-basis rounding to the native optics.
        if (!inverse_matrix(native_view, inverse_view)) return false;
        const auto projection = matrix_product(native_view_projection, inverse_view);
        constexpr double radians = 3.1415926535897932384626433832795 / 180.0;
        const float c = static_cast<float>(std::cos(roll_deg * radians));
        const float s = static_cast<float>(std::sin(roll_deg * radians));
        // Camera orientation turns by +roll about local backward Z; its view
        // transform rotates by the opposite angle.
        const CameraMatrix roll_view{c, -s, 0, 0, s, c, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        result.view = matrix_product(roll_view, native_view);
        result.view_projection = matrix_product(projection, result.view);
    }
    if (!finite_matrix(result.view) || !finite_matrix(result.view_projection) ||
        !inverse_matrix(result.view_projection, result.inverse_view_projection)) return false;
    output = result;
    return true;
}

// Enlarging the CPU culling camera covers the rotated rectangular frustum.
// The projection hook still uses the original FOV: visible zoom does not change.
inline float roll_culling_fov(float native_fov, double roll_deg, double aspect) {
    if (!std::isfinite(native_fov) || native_fov <= 0 || native_fov >= 180 ||
        !std::isfinite(roll_deg) || std::abs(roll_deg) > 360 ||
        !std::isfinite(aspect) || aspect <= 0) return native_fov;
    if (roll_deg == 0) return native_fov;
    constexpr double radians = 3.1415926535897932384626433832795 / 180.0;
    const double angle = roll_deg * radians;
    const double growth = std::max(1.0, std::abs(std::cos(angle)) +
        std::abs(std::sin(angle)) * std::max(aspect, 1.0 / aspect));
    const double expanded = 2.0 * std::atan(std::tan(native_fov * radians * .5) * growth) / radians;
    // nextafter keeps the native finite-FOV precondition even for wide frusta.
    return std::max(native_fov, std::min(std::nextafter(180.0f, 0.0f),
                                      static_cast<float>(expanded)));
}

// A mirror can share this layout. Patch only buffers whose exact VP belongs
// to the active copied gameplay camera; keep all other uniforms byte-for-byte.
inline const void* patch_primary_roll_view(const RollMatrices& matrices, std::uint32_t slot,
                                           const void* data, std::uint32_t length,
                                           NativeViewBytes& copy) {
    if (slot != 0 || length != kNativeViewSize || !data ||
        std::memcmp(data, matrices.view_projection.data(), sizeof(CameraMatrix)) != 0) return data;
    std::memcpy(copy.data(), data, copy.size());
    std::memcpy(copy.data() + kNativeInverseVpOffset,
                matrices.inverse_view_projection.data(), sizeof(CameraMatrix));
    std::memcpy(copy.data() + kNativeViewOffset, matrices.view.data(), sizeof(CameraMatrix));
    return copy.data();
}
}
