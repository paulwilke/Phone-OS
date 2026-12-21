#pragma once

// A ring buffer between exactly one writer and one reader on different tasks (D-77): the sound task fills it
// from the codec while the loop empties it to the card, or the other way round for playback. No lock: each side
// moves only its own index, and the atomics order the data before the index. The storage is given from outside,
// because on the device it lives in PSRAM (several seconds of sound).

#include <algorithm>
#include <atomic>
#include <cstddef>

namespace board {

template <typename T>
class SpscRing {
public:
  // `storage` holds `capacity` elements; one of them stays free to tell full from empty.
  SpscRing(T* storage, size_t capacity) : data_(storage), capacity_(capacity) {}

  // Writer: copies up to `count` elements in; returns how many fitted.
  size_t push(const T* in, size_t count) {
    const size_t head = head_.load(std::memory_order_relaxed);
    const size_t tail = tail_.load(std::memory_order_acquire);
    const size_t room = (tail + capacity_ - head - 1) % capacity_;
    const size_t n = std::min(count, room);
    for (size_t i = 0; i < n; ++i) data_[(head + i) % capacity_] = in[i];
    head_.store((head + n) % capacity_, std::memory_order_release);
    return n;
  }

  // Reader: copies up to `max` elements out; returns how many there were.
  size_t pop(T* out, size_t max) {
    const size_t tail = tail_.load(std::memory_order_relaxed);
    const size_t head = head_.load(std::memory_order_acquire);
    const size_t have = (head + capacity_ - tail) % capacity_;
    const size_t n = std::min(max, have);
    for (size_t i = 0; i < n; ++i) out[i] = data_[(tail + i) % capacity_];
    tail_.store((tail + n) % capacity_, std::memory_order_release);
    return n;
  }

  size_t size() const { return (head_.load(std::memory_order_acquire) + capacity_ - tail_.load(std::memory_order_acquire)) % capacity_; }
  size_t capacity() const { return capacity_ - 1; }
  // Only while neither side runs (before a start).
  void clear() { head_.store(0); tail_.store(0); }

private:
  T* data_;
  size_t capacity_;
  std::atomic<size_t> head_{0};  // next place the writer fills
  std::atomic<size_t> tail_{0};  // next place the reader takes
};

}  // namespace board
