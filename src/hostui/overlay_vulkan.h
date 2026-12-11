/* The settings overlay's Vulkan pass (overlay_vk.c), called by the toolkit's
 * presenter with `view` (a w x h image of `fmt`) in COLOR_ATTACHMENT_OPTIMAL,
 * outside any rendering; `images` is the swapchain's image count. */
#ifndef HOSTUI_OVERLAY_VULKAN_H
#define HOSTUI_OVERLAY_VULKAN_H

#include <stdint.h>
#include <vulkan/vulkan.h>

struct nvk_core;

void xbox_OverlayVulkanDraw(const struct nvk_core *C, VkCommandBuffer cb, VkImageView view,
                            uint32_t w, uint32_t h, VkFormat fmt, uint32_t images);

#endif
