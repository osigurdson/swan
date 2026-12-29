/* Window-system integration for the generated Slang runtime. One swapchain
 * per child. The app module can unload while Swan's window stays alive. */
struct shader_window {
    sw_surface *target;
    struct shader_frame last;
    void *last_data; /* the app's struct */
    uint32_t background;
    VkSurfaceKHR surface;
    VkSwapchainKHR chain;
    VkExtent2D extent;
    uint32_t count, index;
    VkImage *images;
    VkImageView *views;
    bool rgba, bgra;
    VkSemaphore acquire, *finished;
};

static void drop_chain(struct shader_window *w) {
    vkDeviceWaitIdle(gpu.device);
    if (w->finished)
        for (uint32_t i = 0; i < w->count; i++)
            vkDestroySemaphore(gpu.device, w->finished[i], NULL);
    if (w->views)
        for (uint32_t i = 0; i < w->count; i++)
            vkDestroyImageView(gpu.device, w->views[i], NULL);
    free(w->views);
    w->views = NULL;
    free(w->finished);
    free(w->images);
    w->finished = NULL;
    w->images = NULL;
    vkDestroySwapchainKHR(gpu.device, w->chain, NULL);
    w->chain = VK_NULL_HANDLE;
}

static void release_window(sw_surface *target) {
    struct shader_window *w = target->state;
    drop_chain(w);
    vkDestroySemaphore(gpu.device, w->acquire, NULL);
    vkDestroySurfaceKHR(gpu.instance, w->surface, NULL);
    free(w->last_data);
    free(w);
    target->state = NULL;
    target->release = NULL;
}

static bool open_surface(sw_surface *target) {
    struct shader_window *w = calloc(1, sizeof *w);
    if (!w)
        return false;
    w->target = target;
    target->state = w;
    target->release = release_window;
    VkWaylandSurfaceCreateInfoKHR info = {
        .sType = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR,
        .display = target->display,
        .surface = target->surface,
    };
    VK_CHECK(vkCreateWaylandSurfaceKHR(gpu.instance, &info, NULL, &w->surface));
    VkBool32 supported;
    VK_CHECK(vkGetPhysicalDeviceSurfaceSupportKHR(gpu.physical, gpu.family,
                                                  w->surface, &supported));
    if (!supported)
        return false;
    uint32_t n;
    VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu.physical, w->surface, &n,
                                                  NULL));
    VkSurfaceFormatKHR *formats = calloc(n, sizeof *formats);
    if (!formats)
        return false;
    VkResult result = vkGetPhysicalDeviceSurfaceFormatsKHR(
        gpu.physical, w->surface, &n, formats);
    for (uint32_t i = 0; result == VK_SUCCESS && i < n; ++i) {
        if (formats[i].colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            continue;
        w->rgba |= formats[i].format == VK_FORMAT_R8G8B8A8_UNORM;
        w->bgra |= formats[i].format == VK_FORMAT_B8G8R8A8_UNORM;
    }
    free(formats);
    VkFormatProperties props;
    vkGetPhysicalDeviceFormatProperties(gpu.physical, VK_FORMAT_R8G8B8A8_UNORM,
                                        &props);
    w->rgba = w->rgba && (props.optimalTilingFeatures &
                          VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT);
    if (!w->rgba && !w->bgra)
        return false;
    VkSemaphoreCreateInfo semaphore = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
    };
    VK_CHECK(vkCreateSemaphore(gpu.device, &semaphore, NULL, &w->acquire));
    return true;
}

static bool create_chain(struct shader_window *w) {
    VkSurfaceCapabilitiesKHR caps;
    VK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu.physical, w->surface,
                                                       &caps));
    bool direct = !gpu.transfer && w->rgba &&
                  (caps.supportedUsageFlags & VK_IMAGE_USAGE_STORAGE_BIT);
    bool transfer =
        w->bgra && (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    if ((!direct && !transfer) ||
        !(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)) {
        gpu.wsi = false;
        if (gpu.debug)
            fprintf(stderr, "swan: using shader canvas fallback (swapchain "
                            "capabilities)\n");
        return false;
    }
    VkExtent2D size = { w->target->width, w->target->height };
    if (size.width < caps.minImageExtent.width ||
        size.width > caps.maxImageExtent.width ||
        size.height < caps.minImageExtent.height ||
        size.height > caps.maxImageExtent.height)
        return false;
    uint32_t count = caps.minImageCount + 1;
    if (caps.maxImageCount && count > caps.maxImageCount)
        count = caps.maxImageCount;
    VkSwapchainCreateInfoKHR info = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = w->surface,
        .minImageCount = count,
        .imageFormat =
            direct ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_B8G8R8A8_UNORM,
        .imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
        .imageExtent = size,
        .imageArrayLayers = 1,
        .imageUsage = direct ? VK_IMAGE_USAGE_STORAGE_BIT
                             : VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_KHR,
        .clipped = VK_TRUE,
    };
    VK_CHECK(vkCreateSwapchainKHR(gpu.device, &info, NULL, &w->chain));
    w->extent = size;
    VK_CHECK(vkGetSwapchainImagesKHR(gpu.device, w->chain, &w->count, NULL));
    w->images = calloc(w->count, sizeof *w->images);
    w->finished = calloc(w->count, sizeof *w->finished);
    if (!w->images || !w->finished)
        return false;
    VK_CHECK(
        vkGetSwapchainImagesKHR(gpu.device, w->chain, &w->count, w->images));
    if (direct) {
        w->views = calloc(w->count, sizeof *w->views);
        if (!w->views)
            return false;
        for (uint32_t i = 0; i < w->count; i++) {
            VkImageViewCreateInfo view = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                .image = w->images[i],
                .viewType = VK_IMAGE_VIEW_TYPE_2D,
                .format = info.imageFormat,
                .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            };
            VK_CHECK(vkCreateImageView(gpu.device, &view, NULL, &w->views[i]));
        }
    }
    /* Reacquiring an image also retires its previous presentation wait. */
    VkSemaphoreCreateInfo semaphore = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
    };
    for (uint32_t i = 0; i < w->count; i++)
        VK_CHECK(
            vkCreateSemaphore(gpu.device, &semaphore, NULL, &w->finished[i]));
    if (gpu.debug)
        fprintf(
            stderr, "swan: Vulkan Wayland swapchain %ux%u (%u images, %s)\n",
            size.width, size.height, w->count, direct ? "storage" : "transfer");
    return true;
}

static bool acquire_image(struct shader_window *w) {
    if (w->chain && (w->extent.width != (uint32_t)w->target->width ||
                     w->extent.height != (uint32_t)w->target->height))
        drop_chain(w);
    if (!w->chain && !create_chain(w))
        return false;
    /* Don't block the UI indefinitely if the compositor stops releasing
     * buffers. On failure this frame is painted on the parent instead. */
    VkResult result = vkAcquireNextImageKHR(
        gpu.device, w->chain, 100000000, w->acquire, VK_NULL_HANDLE, &w->index);
    return result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR;
}

/* Discard the previous frame, then hand the fully written image to WSI.
 * RGBA8 is writable directly. BGRA8 receives the packed buffer by transfer. */
static void transition_image(struct shader_window *w, bool begin) {
    VkPipelineStageFlags stage = w->views ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
                                          : VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkAccessFlags write =
        w->views ? VK_ACCESS_SHADER_WRITE_BIT : VK_ACCESS_TRANSFER_WRITE_BIT;
    VkImageLayout layout = w->views ? VK_IMAGE_LAYOUT_GENERAL
                                    : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    VkImageMemoryBarrier image = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .srcAccessMask = begin ? 0 : write,
        .dstAccessMask = begin ? write : 0,
        .oldLayout = begin ? VK_IMAGE_LAYOUT_UNDEFINED : layout,
        .newLayout = begin ? layout : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        .image = w->images[w->index],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    vkCmdPipelineBarrier(gpu.cmd, stage,
                         begin ? stage : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                         0, 0, NULL, 0, NULL, 1, &image);
}

static void copy_image(struct shader_window *w) {
    VkMemoryBarrier ready = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
    };
    vkCmdPipelineBarrier(gpu.cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &ready, 0, NULL,
                         0, NULL);
    VkBufferImageCopy copy = {
        .bufferOffset = OUTPUT_AT * sizeof(uint32_t),
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageExtent = { w->extent.width, w->extent.height, 1 },
    };
    vkCmdCopyBufferToImage(gpu.cmd, gpu.buffer, w->images[w->index],
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
}

static bool present_image(struct shader_window *w) {
    VkPresentInfoKHR present = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &w->finished[w->index],
        .swapchainCount = 1,
        .pSwapchains = &w->chain,
        .pImageIndices = &w->index,
    };
    VkResult result = vkQueuePresentKHR(gpu.queue, &present);
    return result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR;
}
