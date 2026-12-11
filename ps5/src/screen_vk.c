/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - a picture drawn on the
 * CPU, shown full screen through Vulkan (screen_vk.h): the install screen,
 * before the game and its presenter exist. Each picture is copied to an image
 * and blitted, scaled to fit, onto the swapchain's; one frame in flight.
 * Built for the PS5 (RADV, VK_KHR_display through SDL) and for the host test
 * (ps5/tests/install_screen_test.sh).
 *
 * SPDX-License-Identifier: MIT
 */
#include "screen_vk.h"

#include <SDL.h>
#include <SDL_vulkan.h>
#include <stdio.h>
#include <string.h>
#include <vulkan/vulkan.h>

#define MAX_IMAGES 8

static struct {
    SDL_Window *window;
    VkInstance instance;
    VkSurfaceKHR surface;
    VkPhysicalDevice gpu;
    VkDevice device;
    VkQueue queue;
    uint32_t family;
    VkSwapchainKHR swapchain;
    VkFormat format;
    VkExtent2D extent;
    uint32_t count;
    VkImage images[MAX_IMAGES];
    VkBuffer staging;
    VkDeviceMemory staging_memory;
    void *mapped;
    VkImage picture;
    VkDeviceMemory picture_memory;
    int width, height;
    VkCommandPool pool;
    VkCommandBuffer cmd;
    VkSemaphore acquired, drawn;
    VkFence done;
    int open;
} S;

static int fail(const char *what, VkResult r)
{
    fprintf(stderr, "[install screen] %s failed (%d)\n", what, (int)r);
    return -1;
}

static int memory_type(uint32_t bits, VkMemoryPropertyFlags want)
{
    VkPhysicalDeviceMemoryProperties p;
    vkGetPhysicalDeviceMemoryProperties(S.gpu, &p);
    for (uint32_t i = 0; i < p.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (p.memoryTypes[i].propertyFlags & want) == want)
            return (int)i;
    return -1;
}

static int make_swapchain(void)
{
    VkSurfaceCapabilitiesKHR caps;
    VkSurfaceFormatKHR formats[64];
    uint32_t n = 64;
    VkResult r;

    if ((r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(S.gpu, S.surface, &caps)) != VK_SUCCESS)
        return fail("surface capabilities", r);
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
        return fail("a swapchain that can be copied to", VK_ERROR_FEATURE_NOT_PRESENT);
    if ((r = vkGetPhysicalDeviceSurfaceFormatsKHR(S.gpu, S.surface, &n, formats)) < 0 || n == 0)
        return fail("surface formats", r);
    S.format = formats[0].format;
    for (uint32_t i = 0; i < n; i++)
        if (formats[i].format == VK_FORMAT_B8G8R8A8_UNORM || formats[i].format == VK_FORMAT_R8G8B8A8_UNORM) {
            S.format = formats[i].format;
            break;
        }
    S.extent = caps.currentExtent;
    if (S.extent.width == 0xFFFFFFFFu) {
        int w, h;
        SDL_Vulkan_GetDrawableSize(S.window, &w, &h);
        S.extent.width = (uint32_t)w;
        S.extent.height = (uint32_t)h;
    }
    VkSwapchainCreateInfoKHR ci = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = S.surface,
        .minImageCount = caps.minImageCount < 2 ? 2 : caps.minImageCount,
        .imageFormat = S.format,
        .imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
        .imageExtent = S.extent,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform,
        .compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                          ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                          : (VkCompositeAlphaFlagBitsKHR)(caps.supportedCompositeAlpha
                                                          & -caps.supportedCompositeAlpha),
        .presentMode = VK_PRESENT_MODE_FIFO_KHR,
        .clipped = VK_TRUE,
    };
    if (caps.maxImageCount && ci.minImageCount > caps.maxImageCount)
        ci.minImageCount = caps.maxImageCount;
    if ((r = vkCreateSwapchainKHR(S.device, &ci, NULL, &S.swapchain)) != VK_SUCCESS)
        return fail("swapchain", r);
    S.count = MAX_IMAGES;
    if ((r = vkGetSwapchainImagesKHR(S.device, S.swapchain, &S.count, S.images)) < 0)
        return fail("swapchain images", r);
    return 0;
}

static int make_picture(int width, int height)
{
    VkMemoryRequirements req;
    VkResult r;
    int type;

    S.width = width;
    S.height = height;
    VkBufferCreateInfo bi = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = (VkDeviceSize)width * height * 4,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
    };
    if ((r = vkCreateBuffer(S.device, &bi, NULL, &S.staging)) != VK_SUCCESS)
        return fail("staging buffer", r);
    vkGetBufferMemoryRequirements(S.device, S.staging, &req);
    if ((type = memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                                                | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) < 0)
        return fail("host memory", VK_ERROR_OUT_OF_HOST_MEMORY);
    VkMemoryAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                .allocationSize = req.size, .memoryTypeIndex = (uint32_t)type };
    if ((r = vkAllocateMemory(S.device, &ai, NULL, &S.staging_memory)) != VK_SUCCESS
            || (r = vkBindBufferMemory(S.device, S.staging, S.staging_memory, 0)) != VK_SUCCESS
            || (r = vkMapMemory(S.device, S.staging_memory, 0, VK_WHOLE_SIZE, 0, &S.mapped)) != VK_SUCCESS)
        return fail("staging memory", r);

    VkImageCreateInfo ii = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = { (uint32_t)width, (uint32_t)height, 1 },
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    if ((r = vkCreateImage(S.device, &ii, NULL, &S.picture)) != VK_SUCCESS)
        return fail("picture image", r);
    vkGetImageMemoryRequirements(S.device, S.picture, &req);
    if ((type = memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) < 0)
        type = memory_type(req.memoryTypeBits, 0);
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = (uint32_t)type;
    if (type < 0 || (r = vkAllocateMemory(S.device, &ai, NULL, &S.picture_memory)) != VK_SUCCESS
            || (r = vkBindImageMemory(S.device, S.picture, S.picture_memory, 0)) != VK_SUCCESS)
        return fail("picture memory", r);
    return 0;
}

int screen_open(int width, int height)
{
    unsigned n = 0;
    const char *extensions[16];
    VkResult r;

    memset(&S, 0, sizeof S);
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "[install screen] SDL video: %s\n", SDL_GetError());
        return -1;
    }
    S.window = SDL_CreateWindow("San Andreas", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                1920, 1080, SDL_WINDOW_VULKAN | SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!S.window) {
        fprintf(stderr, "[install screen] window: %s\n", SDL_GetError());
        screen_close();
        return -1;
    }
    if (!SDL_Vulkan_GetInstanceExtensions(S.window, &n, NULL) || n > 16
            || !SDL_Vulkan_GetInstanceExtensions(S.window, &n, extensions)) {
        fprintf(stderr, "[install screen] instance extensions: %s\n", SDL_GetError());
        screen_close();
        return -1;
    }
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                              .pApplicationName = "San Andreas install", .apiVersion = VK_API_VERSION_1_0 };
    VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app,
                                 .enabledExtensionCount = n, .ppEnabledExtensionNames = extensions };
    if ((r = vkCreateInstance(&ici, NULL, &S.instance)) != VK_SUCCESS) {
        screen_close();
        return fail("instance", r);
    }
    if (!SDL_Vulkan_CreateSurface(S.window, S.instance, &S.surface)) {
        fprintf(stderr, "[install screen] surface: %s\n", SDL_GetError());
        screen_close();
        return -1;
    }
    VkPhysicalDevice gpus[8];
    uint32_t ngpu = 8;
    if ((r = vkEnumeratePhysicalDevices(S.instance, &ngpu, gpus)) < 0 || ngpu == 0) {
        screen_close();
        return fail("a GPU", r);
    }
    S.family = UINT32_MAX;
    for (uint32_t g = 0; g < ngpu && S.family == UINT32_MAX; g++) {
        VkQueueFamilyProperties q[16];
        uint32_t nq = 16;
        vkGetPhysicalDeviceQueueFamilyProperties(gpus[g], &nq, q);
        for (uint32_t i = 0; i < nq; i++) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(gpus[g], i, S.surface, &present);
            if ((q[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
                S.gpu = gpus[g];
                S.family = i;
                break;
            }
        }
    }
    if (S.family == UINT32_MAX) {
        screen_close();
        return fail("a queue that can present", VK_ERROR_FEATURE_NOT_PRESENT);
    }
    const float priority = 1.0f;
    const char *device_extensions[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                    .queueFamilyIndex = S.family, .queueCount = 1,
                                    .pQueuePriorities = &priority };
    VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1,
                               .pQueueCreateInfos = &qci, .enabledExtensionCount = 1,
                               .ppEnabledExtensionNames = device_extensions };
    if ((r = vkCreateDevice(S.gpu, &dci, NULL, &S.device)) != VK_SUCCESS) {
        screen_close();
        return fail("device", r);
    }
    vkGetDeviceQueue(S.device, S.family, 0, &S.queue);
    if (make_swapchain() != 0 || make_picture(width, height) != 0) {
        screen_close();
        return -1;
    }
    VkCommandPoolCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                    .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                                    .queueFamilyIndex = S.family };
    VkCommandBufferAllocateInfo cai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkSemaphoreCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT };
    if ((r = vkCreateCommandPool(S.device, &pci, NULL, &S.pool)) != VK_SUCCESS
            || (cai.commandPool = S.pool, (r = vkAllocateCommandBuffers(S.device, &cai, &S.cmd)) != VK_SUCCESS)
            || (r = vkCreateSemaphore(S.device, &sci, NULL, &S.acquired)) != VK_SUCCESS
            || (r = vkCreateSemaphore(S.device, &sci, NULL, &S.drawn)) != VK_SUCCESS
            || (r = vkCreateFence(S.device, &fci, NULL, &S.done)) != VK_SUCCESS) {
        screen_close();
        return fail("command buffer and sync", r);
    }
    S.open = 1;
    fprintf(stderr, "[install screen] %ux%u, %u images\n", S.extent.width, S.extent.height, S.count);
    return 0;
}

static void barrier(VkImage image, VkImageLayout from, VkImageLayout to,
                    VkAccessFlags src, VkAccessFlags dst)
{
    VkImageMemoryBarrier b = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = src,
        .dstAccessMask = dst,
        .oldLayout = from,
        .newLayout = to,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    vkCmdPipelineBarrier(S.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         0, 0, NULL, 0, NULL, 1, &b);
}

int screen_show(const uint32_t *rgba)
{
    uint32_t index;
    VkResult r;

    if (!S.open)
        return -1;
    vkWaitForFences(S.device, 1, &S.done, VK_TRUE, UINT64_MAX);
    r = vkAcquireNextImageKHR(S.device, S.swapchain, UINT64_MAX, S.acquired, VK_NULL_HANDLE, &index);
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR)
        return fail("acquire", r);
    vkResetFences(S.device, 1, &S.done);
    memcpy(S.mapped, rgba, (size_t)S.width * S.height * 4);

    /* the picture, fitted to the screen and centred, black around it */
    uint32_t sw = S.extent.width, sh = S.extent.height;
    uint32_t dw = sw, dh = (uint32_t)((uint64_t)sw * S.height / S.width);
    if (dh > sh) {
        dh = sh;
        dw = (uint32_t)((uint64_t)sh * S.width / S.height);
    }
    int32_t x0 = (int32_t)(sw - dw) / 2, y0 = (int32_t)(sh - dh) / 2;

    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                    .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    vkResetCommandBuffer(S.cmd, 0);
    vkBeginCommandBuffer(S.cmd, &bi);
    barrier(S.picture, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            0, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkBufferImageCopy copy = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                               .imageExtent = { (uint32_t)S.width, (uint32_t)S.height, 1 } };
    vkCmdCopyBufferToImage(S.cmd, S.staging, S.picture, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    barrier(S.picture, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    barrier(S.images[index], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            0, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkClearColorValue black = { .float32 = { 0, 0, 0, 1 } };
    VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    vkCmdClearColorImage(S.cmd, S.images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
    barrier(S.images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageBlit blit = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .srcOffsets = { { 0, 0, 0 }, { S.width, S.height, 1 } },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstOffsets = { { x0, y0, 0 }, { x0 + (int32_t)dw, y0 + (int32_t)dh, 1 } },
    };
    vkCmdBlitImage(S.cmd, S.picture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, S.images[index],
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    barrier(S.images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            VK_ACCESS_TRANSFER_WRITE_BIT, 0);
    vkEndCommandBuffer(S.cmd);

    VkPipelineStageFlags wait = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1,
                        .pWaitSemaphores = &S.acquired, .pWaitDstStageMask = &wait,
                        .commandBufferCount = 1, .pCommandBuffers = &S.cmd,
                        .signalSemaphoreCount = 1, .pSignalSemaphores = &S.drawn };
    if ((r = vkQueueSubmit(S.queue, 1, &si, S.done)) != VK_SUCCESS)
        return fail("submit", r);
    VkPresentInfoKHR pi = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1,
                            .pWaitSemaphores = &S.drawn, .swapchainCount = 1, .pSwapchains = &S.swapchain,
                            .pImageIndices = &index };
    r = vkQueuePresentKHR(S.queue, &pi);
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR)
        return fail("present", r);
    return 0;
}

void screen_close(void)
{
    if (S.device) {
        vkDeviceWaitIdle(S.device);
        if (S.done) vkDestroyFence(S.device, S.done, NULL);
        if (S.drawn) vkDestroySemaphore(S.device, S.drawn, NULL);
        if (S.acquired) vkDestroySemaphore(S.device, S.acquired, NULL);
        if (S.pool) vkDestroyCommandPool(S.device, S.pool, NULL);
        if (S.picture) vkDestroyImage(S.device, S.picture, NULL);
        if (S.picture_memory) vkFreeMemory(S.device, S.picture_memory, NULL);
        if (S.staging) vkDestroyBuffer(S.device, S.staging, NULL);
        if (S.staging_memory) vkFreeMemory(S.device, S.staging_memory, NULL);
        if (S.swapchain) vkDestroySwapchainKHR(S.device, S.swapchain, NULL);
        vkDestroyDevice(S.device, NULL);
    }
    if (S.surface) vkDestroySurfaceKHR(S.instance, S.surface, NULL);
    if (S.instance) vkDestroyInstance(S.instance, NULL);
    if (S.window) SDL_DestroyWindow(S.window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    memset(&S, 0, sizeof S);
}
