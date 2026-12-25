#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

// Lock-free SPSC ring buffer for 48 kHz stereo PCM16 frames (fed by audout/audren,
// consumed by Android AAudio/Oboe callback).
class AudioRingBuffer {
public:
    explicit AudioRingBuffer(size_t sample_capacity = 48000 * 2);

    size_t push(const int16_t* samples, size_t count);
    size_t pop(int16_t* out, size_t count);
    size_t available() const;

private:
    std::vector<int16_t> buf_;
    std::atomic<size_t> head_{0};
    std::atomic<size_t> tail_{0};
};

// Switch Npad button flags matching Horizon OS hid conventions.
enum NpadButton : uint64_t {
    kBtnA      = 1ull << 0,
    kBtnB      = 1ull << 1,
    kBtnX      = 1ull << 2,
    kBtnY      = 1ull << 3,
    kBtnPlus   = 1ull << 10,
    kBtnMinus  = 1ull << 11,
    kBtnLeft   = 1ull << 12,
    kBtnUp     = 1ull << 13,
    kBtnRight  = 1ull << 14,
    kBtnDown   = 1ull << 15,
};

struct ControllerState {
    uint64_t buttons = 0;
    int32_t left_stick_x = 0;  // -32768..32767
    int32_t left_stick_y = 0;
    int32_t right_stick_x = 0;
    int32_t right_stick_y = 0;
};

class InputHub {
public:
    void set_state(const ControllerState& s);
    ControllerState get_state() const;

private:
    mutable std::mutex mu_;
    ControllerState state_;
};
