#pragma once
#include <atomic>
#include <cstdint>

// Shared by the UI and the renderer. A stopped session cannot be revived
// by a subsequent setup while its I/O worker is draining.
namespace PrivateDrcCapture {
inline std::atomic<std::uint64_t> liveEpoch{0};
inline void StopLive() noexcept { liveEpoch.fetch_or(1); }
inline void EnableLive() noexcept {
    auto epoch=liveEpoch.load();
    if (epoch & 1) liveEpoch.compare_exchange_strong(epoch,epoch+1);
}
struct LiveTicket {
    const std::uint64_t epoch=liveEpoch.load();
    bool Cancelled() const noexcept { return (epoch & 1) || liveEpoch.load()!=epoch; }
};
}


#ifdef CEMUX_PRIVATE_DRC_CAPTURE
class LatteTextureView;
class VulkanRenderer;

namespace PrivateDrcCapture
{
void Observe(LatteTextureView* view, bool osScreen);
void ObserveTv();
void Poll();
void Finish(VulkanRenderer& renderer);
}
#endif
