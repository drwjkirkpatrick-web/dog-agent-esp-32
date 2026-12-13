// kennel/ring_buffer.h — single-producer / single-consumer ring, no heap.
// Sizes must be powers of two. Indices are volatile so this is safe across
// a producer task and a consumer task on the ESP32 (and trivially safe in
// single-threaded host tests).
#ifndef KENNEL_RING_BUFFER_H
#define KENNEL_RING_BUFFER_H

#include <stdint.h>

namespace kennel {

template <typename T, size_t N>
class RingBuffer {
  static_assert((N & (N - 1)) == 0, "N must be a power of two");

 public:
  bool push(const T& v) {                     // producer side
    size_t next = (head_ + 1) & MASK;
    if (next == tail_) return false;          // full — drop, never block
    buf_[head_] = v;
    head_ = next;
    return true;
  }

  bool pop(T& out) {                           // consumer side
    if (tail_ == head_) return false;
    out = buf_[tail_];
    tail_ = (tail_ + 1) & MASK;
    return true;
  }

  bool peek(T& out) const {
    if (tail_ == head_) return false;
    out = buf_[tail_];
    return true;
  }

  size_t size() const {
    size_t h = head_, t = tail_;
    return (h - t) & MASK;
  }
  size_t capacity() const { return N - 1; }
  bool empty() const { return head_ == tail_; }
  void reset() { head_ = tail_ = 0; }

 private:
  static constexpr size_t MASK = N - 1;
  T buf_[N] = {};
  volatile size_t head_ = 0;
  volatile size_t tail_ = 0;
};

}  // namespace kennel

#endif  // KENNEL_RING_BUFFER_H
