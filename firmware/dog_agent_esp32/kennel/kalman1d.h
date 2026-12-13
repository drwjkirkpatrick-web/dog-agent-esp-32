// kennel/kalman1d.h — scalar Kalman filter (position / heart-rate smoothing).
// Classic 1D KF: state = value, uncertainty = variance. Small, allocation-free.
#ifndef KENNEL_KALMAN1D_H
#define KENNEL_KALMAN1D_H

#include "kennel_types.h"

namespace kennel {

class Kalman1D {
 public:
  void init(float x0, float var) { x_ = x0; p_ = var; }

  // prediction: process noise q grows uncertainty with elapsed time
  void predict(float dt, float q) { p_ += q * dt; }

  float update(float z, float r) {   // measurement + measurement variance
    float k = p_ / (p_ + r);
    x_ += k * (z - x_);
    p_ *= (1.0f - k);
    return x_;
  }

  float value() const { return x_; }
  float variance() const { return p_; }
  bool  fresh() const { return initialized_; }

 private:
  float x_ = 0.0f;
  float p_ = 1.0f;
  bool  initialized_ = false;
};

}  // namespace kennel

#endif  // KENNEL_KALMAN1D_H
