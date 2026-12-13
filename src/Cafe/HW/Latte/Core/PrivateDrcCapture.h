#pragma once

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
