#include "platform_audio_input.hpp"

#include <algorithm>

AudioRingBuffer::AudioRingBuffer(size_t sample_capacity)
    : buf_(sample_capacity + 1, 0) {}

size_t AudioRingBuffer::push(const int16_t* samples, size_t count) {
    size_t cap = buf_.size();
    size_t w = head_.load(std::memory_order_relaxed);
    size_t r = tail_.load(std::memory_order_acquire);
    size_t free_slots = (r + cap - w - 1) % cap;
    size_t n = std::min(count, free_slots);
    for (size_t i = 0; i < n; ++i) {
        buf_[(w + i) % cap] = samples[i];
    }
    head_.store((w + n) % cap, std::memory_order_release);
    return n;
}

size_t AudioRingBuffer::pop(int16_t* out, size_t count) {
    size_t cap = buf_.size();
    size_t r = tail_.load(std::memory_order_relaxed);
    size_t w = head_.load(std::memory_order_acquire);
    size_t avail = (w + cap - r) % cap;
    size_t n = std::min(count, avail);
    for (size_t i = 0; i < n; ++i) {
        out[i] = buf_[(r + i) % cap];
    }
    tail_.store((r + n) % cap, std::memory_order_release);
    return n;
}

size_t AudioRingBuffer::available() const {
    size_t cap = buf_.size();
    size_t r = tail_.load(std::memory_order_acquire);
    size_t w = head_.load(std::memory_order_acquire);
    return (w + cap - r) % cap;
}

void InputHub::set_state(const ControllerState& s) {
    std::lock_guard<std::mutex> lk(mu_);
    state_ = s;
}

ControllerState InputHub::get_state() const {
    std::lock_guard<std::mutex> lk(mu_);
    return state_;
}
