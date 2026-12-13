#include "model_toolchain/delta_pose.h"
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
using namespace model_toolchain;
void check(bool ok) {
  if (!ok)
    throw std::runtime_error("Delta composition contract failed");
}
using Matrix = std::array<std::array<double, 3>, 3>;
Matrix matrix(const SmdDocument::Pose &p) {
  const auto x = p.rx, y = p.ry, z = p.rz, cx = std::cos(x), sx = std::sin(x),
             cy = std::cos(y), sy = std::sin(y), cz = std::cos(z),
             sz = std::sin(z);
  return {{{cy * cz, sx * sy * cz - cx * sz, cx * sy * cz + sx * sz},
           {cy * sz, sx * sy * sz + cx * cz, cx * sy * sz - sx * cz},
           {-sy, sx * cy, cx * cy}}};
}
int main() {
  const double pi = std::acos(-1.0);
  SmdDocument::Pose base{2, 1, 2, 3, pi / 2, 0, 0},
      delta{2, 4, 5, 6, 0, 0, pi / 2};
  const auto pre = compose_delta_pose(base, delta, false),
             post = compose_delta_pose(base, delta, true);
  check(pre.x == 5 && pre.y == 7 && pre.z == 9);
  // Rz90 * Rx90 has Euler (90,0,90); Rx90 * Rz90 is singular (0,-90,90).
  check(std::abs(pre.rx - pi / 2) < 1e-7 && std::abs(pre.ry) < 1e-7 &&
        std::abs(pre.rz - pi / 2) < 1e-7);
  check(std::abs(post.ry + pi / 2) < 1e-7 && std::abs(post.rz - pi / 2) < 1e-7);
  // Independent Rz*Ry*Rx matrix products, including both singular signs.
  for (int i = 0; i < 100; ++i) {
    auto a = base, d = delta;
    a.rx = i * .13;
    a.ry = i * .21;
    a.rz = -i * .17;
    d.rx = -i * .19;
    d.ry = i * .23;
    d.rz = i * .31;
    if (i < 2) {
      a.rx = 0;
      a.ry = (i ? 1 : -1) * pi / 2;
      a.rz = .4;
      d.rx = d.ry = d.rz = 0;
    }
    for (bool postOrder : {false, true}) {
      const auto actual = matrix(compose_delta_pose(a, d, postOrder));
      const auto left = matrix(postOrder ? a : d),
                 right = matrix(postOrder ? d : a);
      for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col) {
          double value = 0;
          for (int k = 0; k < 3; ++k)
            value += left[row][k] * right[k][col];
          check(std::abs(actual[row][col] - value) < 1e-7);
        }
    }
  }
  delta.bone = 3;
  bool rejected = false;
  try {
    compose_delta_pose(base, delta, false);
  } catch (const std::runtime_error &) {
    rejected = true;
  }
  check(rejected);
  delta.bone = 2;
  delta.rx = std::numeric_limits<double>::infinity();
  rejected = false;
  try {
    compose_delta_pose(base, delta, false);
  } catch (const std::runtime_error &) {
    rejected = true;
  }
  check(rejected);
}
