// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

namespace doubleshot::capture {
// One conversion buffer plus one replaceable pending frame. A producer never
// waits for conversion and an old pending frame cannot create a growing queue.
template<class Metadata> class LatestRgba {
public:
    explicit LatestRgba(std::size_t capacity):limit_(capacity){pending_.reserve(capacity);working_.reserve(capacity);}
    bool Push(const Metadata& metadata,std::span<const std::uint8_t> pixels){
        if(pixels.empty()||pixels.size()>limit_)return false;
        std::unique_lock guard(lock_,std::try_to_lock);if(!guard)return false;
        pending_.assign(pixels.begin(),pixels.end());frame_=metadata;ready_.store(true,std::memory_order_release);return true;
    }
    bool Pending()const{return ready_.load(std::memory_order_acquire);}
    bool Take(Metadata& metadata){
        std::lock_guard guard(lock_);if(!frame_)return false;
        metadata=*frame_;frame_.reset();working_.swap(pending_);ready_.store(false,std::memory_order_release);return true;
    }
    std::span<const std::uint8_t> Working()const{return working_;} // Consumer thread only.
    void Clear(){std::lock_guard guard(lock_);frame_.reset();ready_=false;}
private:
    const std::size_t limit_;std::mutex lock_;std::vector<std::uint8_t> pending_,working_;
    std::optional<Metadata> frame_;std::atomic_bool ready_{};
};
}
