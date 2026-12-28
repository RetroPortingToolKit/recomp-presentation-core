/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Matthew Stanley */
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>

namespace retro::presentation {

// When the pictures of a source are shown, and which others are made between them, for a host that shows
// more pictures a second than its source finishes. The rule is that of the GameCube engine
// (gc-wii-core, native/gx/scanout_interpolation.inc); interpolation_glsl.hpp has its three passes.
//
// Everything here is presentation: the source is never held up and never hears of it. There is no thread and no clock: the host says
// what time it is, in nanoseconds of one clock of its own, takes one frame after the other and shows each when it is due.
struct InterpolatedFrame {
    std::uint64_t due = 0;
    std::uint64_t expires = 0;        // after this it is left out; 0: a finished picture, which is late rather than missing
    std::uint64_t from = 0, to = 0;   // the numbers of the two finished pictures around it
    float time = 1;                   // how far from the one to the other; 1: `to` itself
    bool made() const { return time < 1; }
};

class InterpolationSchedule {
public:
    static constexpr std::uint32_t kMostBetween = 11; // 30 finished pictures a second to 360 shown ones
    explicit InterpolationSchedule(std::uint32_t rate) : spacing_(kSecond / std::clamp<std::uint32_t>(rate, 1, 1000)), above_(rate > 60) {}

    struct Arrival {
        std::uint64_t now = 0;    // the host's clock
        std::uint64_t source = 0; // the source's own clock for the same picture, in nanoseconds, if it has one: it does not have the host's jitter. 0: none
        std::uint64_t period = 0; // what the source says that it needs for one picture. 0: it does not say
        bool blends = true;       // whether it can be mixed with the picture before it: they have one size and one place
        bool at_once = false;     // nothing is ever made of pictures like this one, so it need not wait for the next: shown now
    };
    // A picture is finished. Returns its number; the first one is 1.
    std::uint64_t arrive(const Arrival& a) {
        const std::uint64_t interval = a.now > last_ ? a.now - last_ : 0;
        const bool running = newest_ && interval < kPause;
        const std::uint64_t own = a.source > last_source_ && last_source_ ? a.source - last_source_ : 0;
        const bool steady = own && own < kPause;
        const std::uint64_t taken = steady ? own : interval;
        const bool blends = running && a.blends;
        if (!running) only_newest(a.now);
        last_ = a.now;
        last_source_ = a.source;
        const std::uint64_t number = ++newest_;

        // A source that finishes as many pictures as are to be shown gains nothing by a grid ahead of it, and would only be shown later.
        // Several have to say so, one way or the other: a single late picture changes nothing.
        const std::uint64_t enough = spacing_ * 9 / 8;
        if (number == 1) at_rate_ = a.period && a.period <= enough ? kAtRateMost : 0;
        else if (running) at_rate_ = taken <= enough ? std::min(at_rate_ + 1, kAtRateMost) : std::max(at_rate_ - 4, 0);
        if (a.at_once || at_rate_ >= kAtRate) {
            left_out_ += queue_.size();
            queue_.clear();
            credit_ = 0;
            finished(number, slot_ = a.now);
            return number;
        }

        const std::uint64_t period = std::min(a.period ? a.period : running ? taken : 0, kLongestPeriod);
        std::uint64_t first = a.now, real = a.now;
        std::uint32_t phases = 0, begin = 0;
        if (above_) {
            // The time that the source has taken is counted in phases, and what is left over is carried on.
            credit_ = running ? std::clamp(credit_ + double(taken) / double(spacing_) - 1.0, -2.0, kMostBetween + 1.0) : 0.0;
            const double whole = std::clamp(credit_ + (steady ? 0.5 : 0.0), 0.0, double(kMostBetween));
            if (blends && period >= kShortestPeriod && std::uint32_t(whole)) {
                phases = std::uint32_t(whole);
                credit_ -= phases;
            }
            if (!phases) {
                slot_ = 0;
                finished(number, a.now);
                return number;
            }
            first = slot_ ? std::clamp(slot_ + spacing_, a.now, a.now + spacing_) : a.now;
            real = first + spacing_ * phases;
        } else {
            // A grid that keeps its phase whatever the source does, far enough ahead for a slower source to bring the next picture.
            const std::uint64_t part = spacing_ * 3 / 4;
            first = real = a.now + std::max(spacing_ * 5 / 4, period > part ? period - part : 0);
            if (running && slot_) {
                const std::int64_t slots = (std::int64_t(real) - std::int64_t(slot_) + std::int64_t(spacing_ / 2)) / std::int64_t(spacing_);
                if (slots <= 0 && !queue_.empty() && !queue_.back().made() && queue_.back().due == slot_) {
                    queue_.pop_back(); // two finished ones for one slot
                    ++left_out_;
                    real = slot_;
                } else {
                    const std::uint64_t advance = slots > 1 ? std::uint64_t(slots) : 1;
                    real = slot_ + advance * spacing_;
                    if (blends) phases = std::uint32_t(std::min<std::uint64_t>(kMostBetween, advance - 1));
                    first = real - phases * spacing_;
                    // Those that are over by a whole slot are not begun. The others keep their places between the two pictures.
                    if (a.now > first) begin = std::uint32_t(std::min<std::uint64_t>((a.now - first) / spacing_, phases));
                    left_out_ += begin;
                }
            }
        }
        for (std::uint32_t i = begin; i < phases; ++i) {
            const std::uint64_t due = first + i * spacing_;
            queue_.push_back({due, due + spacing_, number - 1, number, float(i + 1) / float(phases + 1)});
        }
        finished(number, slot_ = real);
        return number;
    }
    // The next frame, out of the queue, however far away it is: to be made at once and shown when it is due. false: there is none.
    bool next(std::uint64_t now, InterpolatedFrame& out) {
        // What has come due behind it has taken its place: a host that stood still does not show everything it has missed.
        for (std::size_t i = queue_.size(); i-- > 1;)
            if (!queue_[i].made() && queue_[i].due <= now) {
                queue_.erase(queue_.begin(), queue_.begin() + std::ptrdiff_t(i));
                left_out_ += i;
                break;
            }
        while (!queue_.empty() && queue_.front().made() && now > queue_.front().expires) {
            queue_.pop_front();
            ++left_out_;
        }
        if (queue_.empty()) return false;
        out = queue_.front();
        queue_.pop_front();
        return true;
    }
    // Of all that waits, the newest finished picture alone, and at once: the source has paused or ends.
    void only_newest(std::uint64_t now) {
        if (queue_.empty()) return;
        InterpolatedFrame last = queue_.back(); // always a finished one
        left_out_ += queue_.size() - 1;
        queue_.clear();
        last.due = now;
        queue_.push_back(last);
    }
    bool waiting() const { return !queue_.empty(); }
    // Pictures before this one are needed no more: neither by a frame that waits nor by the next picture. 0: there was none yet.
    std::uint64_t oldest() const { return queue_.empty() ? newest_ : std::min(queue_.front().from, newest_); }
    std::uint64_t left_out() const { return left_out_; } // frames that were planned and never taken
    std::uint64_t spacing() const { return spacing_; }

private:
    static constexpr std::uint64_t kSecond = 1000000000, kPause = 70000000, kShortestPeriod = 11000000, kLongestPeriod = 39500000;
    static constexpr int kAtRate = 8, kAtRateMost = 16;
    void finished(std::uint64_t number, std::uint64_t due) { queue_.push_back({due, 0, number, number, 1.0f}); }
    std::uint64_t spacing_;
    bool above_;
    std::deque<InterpolatedFrame> queue_;
    std::uint64_t last_ = 0, last_source_ = 0, slot_ = 0, newest_ = 0, left_out_ = 0;
    double credit_ = 0;
    int at_rate_ = 0;
};

// Motion is looked for in pictures of at most so many rows, each texel of which is the average of a square of the finished
// picture: the search reaches 20 texels, which would be next to nothing in a picture of 3840. Returns the side of that square.
constexpr int interpolation_reduction(int height) { return height > 720 ? (height + 719) / 720 : 1; }
constexpr int kInterpolationTile = 8; // one motion for so many texels of the reduced picture, along each side

}  // namespace retro::presentation
