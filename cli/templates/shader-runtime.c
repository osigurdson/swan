/* Draws shaders with Vulkan. Each app or hot module owns one compute queue,
 * submitted from Swan's UI thread. Vulkan is loaded for the first shader that
 * is drawn. Without it the app runs all the same, and shaders draw nothing. */
#include "shader-runtime.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define VK_USE_PLATFORM_WAYLAND_KHR
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

/* The functions of libvulkan used here, each a pointer of the same name. */
// clang-format off
#define VULKAN(X) \
    X(vkAcquireNextImageKHR) \
    X(vkAllocateCommandBuffers) \
    X(vkAllocateDescriptorSets) \
    X(vkAllocateMemory) \
    X(vkBeginCommandBuffer) \
    X(vkBindBufferMemory) \
    X(vkCmdBindDescriptorSets) \
    X(vkCmdBindPipeline) \
    X(vkCmdCopyBufferToImage) \
    X(vkCmdDispatch) \
    X(vkCmdFillBuffer) \
    X(vkCmdPipelineBarrier) \
    X(vkCmdPushConstants) \
    X(vkCmdUpdateBuffer) \
    X(vkCreateBuffer) \
    X(vkCreateCommandPool) \
    X(vkCreateComputePipelines) \
    X(vkCreateDescriptorPool) \
    X(vkCreateDescriptorSetLayout) \
    X(vkCreateDevice) \
    X(vkCreateFence) \
    X(vkCreateImageView) \
    X(vkCreateInstance) \
    X(vkCreatePipelineLayout) \
    X(vkCreateSemaphore) \
    X(vkCreateShaderModule) \
    X(vkCreateSwapchainKHR) \
    X(vkCreateWaylandSurfaceKHR) \
    X(vkDestroyBuffer) \
    X(vkDestroyCommandPool) \
    X(vkDestroyDescriptorPool) \
    X(vkDestroyDescriptorSetLayout) \
    X(vkDestroyDevice) \
    X(vkDestroyFence) \
    X(vkDestroyImageView) \
    X(vkDestroyInstance) \
    X(vkDestroyPipeline) \
    X(vkDestroyPipelineLayout) \
    X(vkDestroySemaphore) \
    X(vkDestroyShaderModule) \
    X(vkDestroySurfaceKHR) \
    X(vkDestroySwapchainKHR) \
    X(vkDeviceWaitIdle) \
    X(vkEndCommandBuffer) \
    X(vkEnumeratePhysicalDevices) \
    X(vkFreeMemory) \
    X(vkGetBufferMemoryRequirements) \
    X(vkGetDeviceQueue) \
    X(vkGetPhysicalDeviceFormatProperties) \
    X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkGetPhysicalDeviceProperties) \
    X(vkGetPhysicalDeviceQueueFamilyProperties) \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR) \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) \
    X(vkGetPhysicalDeviceWaylandPresentationSupportKHR) \
    X(vkGetSwapchainImagesKHR) \
    X(vkMapMemory) \
    X(vkQueuePresentKHR) \
    X(vkQueueSubmit) \
    X(vkResetCommandPool) \
    X(vkResetFences) \
    X(vkUnmapMemory) \
    X(vkUpdateDescriptorSets) \
    X(vkWaitForFences)
// clang-format on
#define VULKAN_POINTER(name) static PFN_##name name;
VULKAN(VULKAN_POINTER)

static bool load_vulkan(void) {
#define VULKAN_SYMBOL(name) { #name, &name },
    static const struct {
        const char *name;
        void *to;
    } symbols[] = { VULKAN(VULKAN_SYMBOL) };
    static void *library; /* kept, since drivers don't like being unloaded */
    if (library)
        return true;
    void *found = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!found)
        return false;
    for (size_t i = 0; i < sizeof symbols / sizeof *symbols; i++) {
        void *symbol = dlsym(found, symbols[i].name);
        if (!symbol) {
            dlclose(found);
            return false;
        }
        /* C has no cast from an object to a function. */
        memcpy(symbols[i].to, &symbol, sizeof symbol);
    }
    library = found;
    return true;
}

/* On the GPU only: the CPU never reads these. */
struct shader_buffer {
    VkBuffer buffer;
    VkDeviceMemory memory;
    VkDeviceSize bytes;
};

struct shader_program {
    struct shader_code *code;
    VkPipeline pipeline[2];
    struct shader_program *next;
    bool copied; /* said so, for SWAN_DEBUG */
    /* For SW_SHADER_PARTICLES. The particles stay in their buffer
     * between frames, after done steps. */
    uint32_t done;
    bool started;
    VkPipeline simulate[3];
    struct shader_buffer store, light;
};
enum { SIM_START, SIM_STEP, SIM_SPLAT };
/* A frame that falls further behind than this skips ahead, so an app that
 * was hidden for a while doesn't stall the GPU. */
enum { MAX_STEPS = 1000 };

struct shader_inputs {
    uint32_t width, height;
    float time;
    /* 0 for the canvas, or the opaque colour to blend over. */
    uint32_t present;
    unsigned char data[112]; /* the app's struct, if it fits */
};
/* The least push constant space a Vulkan driver may have. */
_Static_assert(sizeof(struct shader_inputs) == 128, "push constant layout");

/* What swan keeps for each drawing. The app's struct follows it. */
struct shader_frame {
    struct shader_code *code;
    uint32_t colors[SW_COLOR_COUNT];
    float seconds;
    uint32_t steps;
    uint32_t live; /* seconds is the app's clock, so it goes on */
};
/* A larger struct than fits in shader_inputs is copied to a buffer. This is the
 * most that vkCmdUpdateBuffer takes. */
enum { DATA_LIMIT = 65536 };

/* One storage buffer holds the glow and band tables, packed theme roles and
 * output.
 * Keep the offsets in sync with the kernel in shaders.py. */
enum {
    RAMP_SIZE = 256,
    COLORS_AT = 2 * RAMP_SIZE,
    OUTPUT_AT = COLORS_AT + SW_COLOR_COUNT
};

static struct {
    VkInstance instance;
    VkPhysicalDevice physical;
    VkDevice device;
    VkQueue queue;
    uint32_t family;
    bool wsi, debug, transfer;
    VkFence fence;
    VkCommandPool pool;
    VkCommandBuffer cmd;
    VkDescriptorSetLayout layout;
    VkDescriptorPool descriptors;
    VkDescriptorSet set;
    VkPipelineLayout pipeline_layout;
    VkPipeline ramp;
    struct shader_program *programs;
    struct shader_buffer data; /* for structs that don't fit in inputs */
    VkBuffer buffer;
    VkDeviceMemory memory;
    uint32_t *pixels;
    bool palette_valid;
    size_t capacity;
    uint32_t limit;
} gpu;

/* Shaders draw nothing from now on. Not in gpu, which is cleared when the
 * window closes. */
static bool without_gpu;

static void give_up(const char *why) {
    if (!without_gpu)
        fprintf(stderr, "swan: shaders are left out: %s\n", why);
    without_gpu = true;
}

static void free_buffer(void) {
    if (gpu.pixels)
        vkUnmapMemory(gpu.device, gpu.memory);
    vkDestroyBuffer(gpu.device, gpu.buffer, NULL);
    vkFreeMemory(gpu.device, gpu.memory, NULL);
    gpu.buffer = VK_NULL_HANDLE;
    gpu.memory = VK_NULL_HANDLE;
    gpu.pixels = NULL;
    gpu.palette_valid = false;
    gpu.capacity = 0;
}

static void free_shader_buffer(struct shader_buffer *b) {
    vkDestroyBuffer(gpu.device, b->buffer, NULL);
    vkFreeMemory(gpu.device, b->memory, NULL);
    *b = (struct shader_buffer){ 0 };
}

static void shutdown_gpu(void) {
    VkDevice d = gpu.device;
    if (d) {
        vkDeviceWaitIdle(d);
        vkDestroyFence(d, gpu.fence, NULL);
        free_buffer();
        free_shader_buffer(&gpu.data);
        for (struct shader_program *p = gpu.programs, *next; p; p = next) {
            next = p->next;
            for (int i = 0; i < 2; i++)
                vkDestroyPipeline(d, p->pipeline[i], NULL);
            for (int i = 0; i < 3; i++)
                vkDestroyPipeline(d, p->simulate[i], NULL);
            free_shader_buffer(&p->store);
            free_shader_buffer(&p->light);
            p->code->program = NULL;
            free(p);
        }
        vkDestroyPipeline(d, gpu.ramp, NULL);
        vkDestroyPipelineLayout(d, gpu.pipeline_layout, NULL);
        vkDestroyDescriptorPool(d, gpu.descriptors, NULL);
        vkDestroyDescriptorSetLayout(d, gpu.layout, NULL);
        vkDestroyCommandPool(d, gpu.pool, NULL);
        vkDestroyDevice(d, NULL);
    }
    if (gpu.instance)
        vkDestroyInstance(gpu.instance, NULL);
    memset(&gpu, 0, sizeof gpu);
}

#define VK_CHECK(call)                                                         \
    do {                                                                       \
        VkResult swan_vk_status = (call);                                      \
        if (swan_vk_status != VK_SUCCESS) {                                    \
            fprintf(stderr, "swan: %s failed (%d)\n", #call, swan_vk_status);  \
            return false;                                                      \
        }                                                                      \
    } while (0)

#include "shader-present.h"

static bool find_queue(uint32_t *family, struct wl_display *display) {
    uint32_t count = 0;
    VK_CHECK(vkEnumeratePhysicalDevices(gpu.instance, &count, NULL));
    if (!count)
        return false;
    VkPhysicalDevice *devices = calloc(count, sizeof(*devices));
    if (!devices)
        return false;
    VkResult result = vkEnumeratePhysicalDevices(gpu.instance, &count, devices);
    for (uint32_t i = 0; result == VK_SUCCESS && i < count && !gpu.physical;
         i++) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(devices[i], &props);
        if (props.apiVersion < VK_API_VERSION_1_1)
            continue;
        uint32_t n;
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &n, NULL);
        VkQueueFamilyProperties *queues = calloc(n, sizeof(*queues));
        if (!queues)
            break;
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &n, queues);
        for (uint32_t j = 0; j < n; j++) {
            if ((queues[j].queueFlags & VK_QUEUE_COMPUTE_BIT) &&
                (!display || vkGetPhysicalDeviceWaylandPresentationSupportKHR(
                                 devices[i], j, display))) {
                gpu.physical = devices[i];
                gpu.limit = props.limits.maxStorageBufferRange;
                *family = j;
                break;
            }
        }
        free(queues);
    }
    free(devices);
    return gpu.physical != VK_NULL_HANDLE;
}

static bool init_device(struct wl_display *display) {
    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .apiVersion = VK_API_VERSION_1_1,
    };
    VkInstanceCreateInfo instance = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
    };
    const char *mode = getenv("SWAN_SHADER_PRESENT");
    if (mode && !strcmp(mode, "canvas"))
        display = NULL;
    gpu.transfer = mode && !strcmp(mode, "transfer");
    const char *debug = getenv("SWAN_DEBUG");
    gpu.debug = debug && *debug && strcmp(debug, "0");
    const char *extensions[] = { VK_KHR_SURFACE_EXTENSION_NAME,
                                 VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME };
    if (display) {
        instance.enabledExtensionCount = 2;
        instance.ppEnabledExtensionNames = extensions;
    }
    VkResult result = vkCreateInstance(&instance, NULL, &gpu.instance);
    if (display && result == VK_ERROR_EXTENSION_NOT_PRESENT) {
        display = NULL;
        instance.enabledExtensionCount = 0;
        result = vkCreateInstance(&instance, NULL, &gpu.instance);
    }
    if (result != VK_SUCCESS) /* there may be no driver at all */
        return false;
    uint32_t family = 0;
    if (!find_queue(&family, display)) {
        if (!display || !find_queue(&family, NULL))
            return false;
        display = NULL;
    }
    gpu.family = family;
    float priority = 1;
    VkDeviceQueueCreateInfo q = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = family,
        .queueCount = 1,
        .pQueuePriorities = &priority,
    };
    VkDeviceCreateInfo device = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &q,
    };
    const char *swapchain = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    if (display) {
        device.enabledExtensionCount = 1;
        device.ppEnabledExtensionNames = &swapchain;
    }
    result = vkCreateDevice(gpu.physical, &device, NULL, &gpu.device);
    if (display && result == VK_ERROR_EXTENSION_NOT_PRESENT) {
        display = NULL;
        device.enabledExtensionCount = 0;
        result = vkCreateDevice(gpu.physical, &device, NULL, &gpu.device);
    }
    VK_CHECK(result);
    gpu.wsi = display != NULL;
    VkDevice d = gpu.device;
    vkGetDeviceQueue(d, family, 0, &gpu.queue);
    VkFenceCreateInfo fence = {
        .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
        .flags = VK_FENCE_CREATE_SIGNALED_BIT,
    };
    VK_CHECK(vkCreateFence(d, &fence, NULL, &gpu.fence));
    VkCommandPoolCreateInfo pool = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex = family,
    };
    VK_CHECK(vkCreateCommandPool(d, &pool, NULL, &gpu.pool));
    VkCommandBufferAllocateInfo cmd = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = gpu.pool,
        .commandBufferCount = 1,
    };
    VK_CHECK(vkAllocateCommandBuffers(d, &cmd, &gpu.cmd));
    VkDescriptorSetLayoutBinding bindings[] = {
        { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT,
          NULL },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT,
          NULL },
        { 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT,
          NULL },
        { 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT,
          NULL },
        { 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT,
          NULL }
    };
    VkDescriptorSetLayoutCreateInfo layout = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 5,
        .pBindings = bindings,
    };
    VK_CHECK(vkCreateDescriptorSetLayout(d, &layout, NULL, &gpu.layout));
    VkDescriptorPoolSize sizes[] = { { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 },
                                     { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1 } };
    VkDescriptorPoolCreateInfo descriptors = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 1,
        .poolSizeCount = 2,
        .pPoolSizes = sizes,
    };
    VK_CHECK(vkCreateDescriptorPool(d, &descriptors, NULL, &gpu.descriptors));
    VkDescriptorSetAllocateInfo alloc = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = gpu.descriptors,
        .descriptorSetCount = 1,
        .pSetLayouts = &gpu.layout,
    };
    VK_CHECK(vkAllocateDescriptorSets(d, &alloc, &gpu.set));
    VkPushConstantRange range = { VK_SHADER_STAGE_COMPUTE_BIT, 0,
                                  sizeof(struct shader_inputs) };
    VkPipelineLayoutCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1,
        .pSetLayouts = &gpu.layout,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &range,
    };
    VK_CHECK(vkCreatePipelineLayout(d, &info, NULL, &gpu.pipeline_layout));
    return true;
}

static bool init_gpu(struct wl_display *display) {
    if (without_gpu)
        return false;
    if (!load_vulkan()) {
        give_up("there is no libvulkan.so.1");
        return false;
    }
    if (!init_device(display)) {
        shutdown_gpu();
        give_up("they need a driver with Vulkan 1.1 compute");
        return false;
    }
    return true;
}

static bool prepare_buffer(size_t bytes) {
    if (bytes <= gpu.capacity)
        return true;
    if (bytes > gpu.limit)
        return false;
    free_buffer();
    VkBufferCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = bytes,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                 VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
    };
    VK_CHECK(vkCreateBuffer(gpu.device, &info, NULL, &gpu.buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(gpu.device, gpu.buffer, &req);
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(gpu.physical, &props);
    VkMemoryPropertyFlags flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                  VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t i = 0;
    for (; i < props.memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i)) &&
            (props.memoryTypes[i].propertyFlags & flags) == flags)
            break;
    if (i == props.memoryTypeCount)
        return false;
    VkMemoryAllocateInfo alloc = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = req.size,
        .memoryTypeIndex = i,
    };
    VK_CHECK(vkAllocateMemory(gpu.device, &alloc, NULL, &gpu.memory));
    VK_CHECK(vkBindBufferMemory(gpu.device, gpu.buffer, gpu.memory, 0));
    void *mapped;
    VK_CHECK(vkMapMemory(gpu.device, gpu.memory, 0, bytes, 0, &mapped));
    gpu.pixels = mapped;
    gpu.capacity = bytes;
    return true;
}

/* Make b at least bytes long. Its contents are lost if it grows. */
static bool prepare_shader_buffer(struct shader_buffer *b, VkDeviceSize bytes) {
    if (bytes <= b->bytes)
        return true;
    if (bytes > gpu.limit)
        return false;
    free_shader_buffer(b);
    VkBufferCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = bytes,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                 VK_BUFFER_USAGE_TRANSFER_DST_BIT,
    };
    VK_CHECK(vkCreateBuffer(gpu.device, &info, NULL, &b->buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(gpu.device, b->buffer, &req);
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(gpu.physical, &props);
    uint32_t i = 0;
    for (; i < props.memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i)) &&
            (props.memoryTypes[i].propertyFlags &
             VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
            break;
    if (i == props.memoryTypeCount)
        return false;
    VkMemoryAllocateInfo alloc = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = req.size,
        .memoryTypeIndex = i,
    };
    VK_CHECK(vkAllocateMemory(gpu.device, &alloc, NULL, &b->memory));
    VK_CHECK(vkBindBufferMemory(gpu.device, b->buffer, b->memory, 0));
    b->bytes = bytes;
    return true;
}

static bool prepare_pipeline(struct shader_program *program, bool direct) {
    VkShaderModule module;
    VkShaderModuleCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = program->code->bytes,
        .pCode = program->code->words,
    };
    VK_CHECK(vkCreateShaderModule(gpu.device, &info, NULL, &module));
    VkComputePipelineCreateInfo pipeline = {
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .layout = gpu.pipeline_layout,
        .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                   .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                   .module = module,
                   .pName = direct ? "swanImage" : "swanKernel" },
    };
    VkResult result =
        vkCreateComputePipelines(gpu.device, VK_NULL_HANDLE, 1, &pipeline, NULL,
                                 &program->pipeline[direct]);
    if (result == VK_SUCCESS && !gpu.ramp) {
        pipeline.stage.pName = "swanRamp";
        result = vkCreateComputePipelines(gpu.device, VK_NULL_HANDLE, 1,
                                          &pipeline, NULL, &gpu.ramp);
    }
    static const char *const entries[] = { "swanStart", "swanStep",
                                           "swanSplat" };
    for (int i = 0; i < 3 && program->code->particles && result == VK_SUCCESS &&
                    !program->simulate[i];
         i++) {
        pipeline.stage.pName = entries[i];
        result =
            vkCreateComputePipelines(gpu.device, VK_NULL_HANDLE, 1, &pipeline,
                                     NULL, &program->simulate[i]);
    }
    vkDestroyShaderModule(gpu.device, module, NULL);
    if (result != VK_SUCCESS) {
        vkDestroyPipeline(gpu.device, program->pipeline[direct], NULL);
        program->pipeline[direct] = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

static void sync_shader_writes(VkPipelineStageFlags stage,
                               VkAccessFlags access) {
    VkMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = access,
        .dstAccessMask = VK_ACCESS_SHADER_READ_BIT |
                         VK_ACCESS_SHADER_WRITE_BIT |
                         VK_ACCESS_TRANSFER_WRITE_BIT,
    };
    vkCmdPipelineBarrier(gpu.cmd, stage,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                             VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 1, &barrier, 0, NULL, 0, NULL);
}

static bool data_fits(const struct shader_code *code) {
    return code->data_bytes <= sizeof((struct shader_inputs *)0)->data;
}

static void push_inputs(const struct shader_code *code,
                        const struct shader_inputs *inputs) {
    vkCmdPushConstants(gpu.cmd, gpu.pipeline_layout,
                       VK_SHADER_STAGE_COMPUTE_BIT, 0,
                       offsetof(struct shader_inputs, data) +
                           (data_fits(code) ? code->data_bytes : 0),
                       inputs);
}

static void simulate(const struct shader_program *program, int stage,
                     struct shader_inputs *inputs) {
    vkCmdBindPipeline(gpu.cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
                      program->simulate[stage]);
    push_inputs(program->code, inputs);
    vkCmdDispatch(gpu.cmd, (program->code->particles + 63) / 64, 1, 1);
    sync_shader_writes(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                       VK_ACCESS_SHADER_WRITE_BIT);
}

/* Bring the particles to the frame's step count, then add up their light.
 * A lower count than last time starts again. Painting the same count twice
 * moves nothing. */
static void run_particles(struct shader_program *program, uint32_t steps,
                          struct shader_inputs inputs) {
    /* The last frame may still be reading. */
    sync_shader_writes(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                       VK_ACCESS_SHADER_WRITE_BIT);
    /* The step number travels in present, which only drawing uses. */
    if (!program->started || steps < program->done) {
        inputs.present = 0;
        simulate(program, SIM_START, &inputs);
        program->started = true;
        program->done = 0;
    }
    if (steps - program->done > MAX_STEPS)
        program->done = steps - MAX_STEPS;
    while (program->done < steps) {
        inputs.present = program->done++;
        simulate(program, SIM_STEP, &inputs);
    }
    vkCmdFillBuffer(gpu.cmd, program->light.buffer, 0, VK_WHOLE_SIZE, 0);
    sync_shader_writes(VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_ACCESS_TRANSFER_WRITE_BIT);
    simulate(program, SIM_SPLAT, &inputs);
}

/* Made when first drawn, and freed with the device. */
static struct shader_program *program_of(struct shader_code *code) {
    if (!code->program) {
        code->program = calloc(1, sizeof *code->program);
        if (!code->program)
            return NULL;
        code->program->code = code;
        code->program->next = gpu.programs;
        gpu.programs = code->program;
    }
    return code->program;
}

static bool dispatch(const struct shader_frame *frame, const void *data,
                     struct shader_inputs inputs,
                     struct shader_window *window) {
    if (without_gpu)
        return false;
    bool pushed = data_fits(frame->code);
    if (pushed && frame->code->data_bytes)
        memcpy(inputs.data, data, frame->code->data_bytes);
    if (!gpu.device && !init_gpu(NULL))
        return false;
    struct shader_program *program = program_of(frame->code);
    if (!program)
        return false;

    /* A single command buffer and output allocation serve every region.
     * Wait only when reusing them, never for presentation to finish. */
    VK_CHECK(vkWaitForFences(gpu.device, 1, &gpu.fence, VK_TRUE, UINT64_MAX));
    if (window && !acquire_image(window))
        return false;
    bool direct = window && window->views;
    if (!program->pipeline[direct] && !prepare_pipeline(program, direct))
        return false;
    uint64_t bytes = OUTPUT_AT * 4;
    if (!direct)
        bytes += (uint64_t)inputs.width * inputs.height * 4;
    if (bytes > gpu.limit || !prepare_buffer(bytes))
        return false;
    if (program->code->particles &&
        (!prepare_shader_buffer(&program->store,
                                (VkDeviceSize)program->code->particles *
                                    program->code->stride) ||
         !prepare_shader_buffer(&program->light, (VkDeviceSize)inputs.width *
                                                     inputs.height * 8)))
        return false;
    if (!pushed && !prepare_shader_buffer(&gpu.data, program->code->data_bytes))
        return false;
    VK_CHECK(vkResetCommandPool(gpu.device, gpu.pool, 0));
    VkDescriptorBufferInfo buffer = { gpu.buffer, 0, bytes };
    VkWriteDescriptorSet write = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = gpu.set,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .pBufferInfo = &buffer,
    };
    vkUpdateDescriptorSets(gpu.device, 1, &write, 0, NULL);
    if (direct) {
        VkDescriptorImageInfo image = {
            .imageView = window->views[window->index],
            .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
        };
        write.dstBinding = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        write.pBufferInfo = NULL;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(gpu.device, 1, &write, 0, NULL);
    }
    if (program->code->particles) {
        VkDescriptorBufferInfo buffers[] = {
            { program->store.buffer, 0, VK_WHOLE_SIZE },
            { program->light.buffer, 0, VK_WHOLE_SIZE }
        };
        write.dstBinding = 2; /* and 3, which follows it */
        write.descriptorCount = 2;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.pImageInfo = NULL;
        write.pBufferInfo = buffers;
        vkUpdateDescriptorSets(gpu.device, 1, &write, 0, NULL);
    }
    if (!pushed) {
        VkDescriptorBufferInfo app = { gpu.data.buffer, 0,
                                       program->code->data_bytes };
        write.dstBinding = 4;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.pImageInfo = NULL;
        write.pBufferInfo = &app;
        vkUpdateDescriptorSets(gpu.device, 1, &write, 0, NULL);
    }
    VkCommandBuffer cmd = gpu.cmd;
    VkCommandBufferBeginInfo begin = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    VK_CHECK(vkBeginCommandBuffer(cmd, &begin));
    if (window)
        transition_image(window, true);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
                            gpu.pipeline_layout, 0, 1, &gpu.set, 0, NULL);
    /* The last frame, which read the buffer, has finished: see the fence. */
    if (!pushed) {
        vkCmdUpdateBuffer(cmd, gpu.data.buffer, 0, program->code->data_bytes,
                          data);
        sync_shader_writes(VK_PIPELINE_STAGE_TRANSFER_BIT,
                           VK_ACCESS_TRANSFER_WRITE_BIT);
    }
    /* The submission fence protects the coherent palette mapping. */
    uint32_t *colors = gpu.pixels + COLORS_AT;
    if (!gpu.palette_valid ||
        memcmp(colors, frame->colors, sizeof frame->colors)) {
        memcpy(colors, frame->colors, sizeof frame->colors);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, gpu.ramp);
        vkCmdDispatch(cmd, 2, 2, 1);
        VkMemoryBarrier ready = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
        };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &ready,
                             0, NULL, 0, NULL);
        gpu.palette_valid = true;
    }
    if (program->code->particles)
        run_particles(program, frame->steps, inputs);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
                      program->pipeline[direct]);
    push_inputs(program->code, &inputs);
    vkCmdDispatch(cmd, (inputs.width + 7) / 8, (inputs.height + 7) / 8, 1);
    if (window) {
        if (!direct)
            copy_image(window);
        transition_image(window, false);
    } else {
        VkMemoryBarrier barrier = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
        };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0,
                             NULL, 0, NULL);
    }
    VK_CHECK(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers = &cmd,
    };
    VkPipelineStageFlags stage = direct ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
                                        : VK_PIPELINE_STAGE_TRANSFER_BIT;
    if (window) {
        submit.waitSemaphoreCount = submit.signalSemaphoreCount = 1;
        submit.pWaitSemaphores = &window->acquire;
        submit.pWaitDstStageMask = &stage;
        submit.pSignalSemaphores = &window->finished[window->index];
    }
    VK_CHECK(vkResetFences(gpu.device, 1, &gpu.fence));
    if (vkQueueSubmit(gpu.queue, 1, &submit, gpu.fence) != VK_SUCCESS) {
        /* Its fence is never signalled, so don't wait for it again. */
        give_up("the driver refused one");
        return false;
    }
    if (window)
        return present_image(window);
    VK_CHECK(vkWaitForFences(gpu.device, 1, &gpu.fence, VK_TRUE, UINT64_MAX));
    return true;
}

static bool presentation_available(struct wl_display *display) {
    if (without_gpu)
        return false;
    if (gpu.device)
        return gpu.wsi;
    if (!init_gpu(display))
        return false;
    if (!gpu.wsi && gpu.debug)
        fprintf(stderr, "swan: using shader canvas fallback\n");
    return gpu.wsi;
}

static bool present_shader(sw_surface *target, const void *data, size_t bytes) {
    (void)bytes; /* sizeof(struct shader_frame) and the app's struct */
    if (!target->state && !open_surface(target)) {
        gpu.wsi = false;
        if (gpu.debug)
            fprintf(stderr, "swan: using shader canvas fallback\n");
        return false;
    }
    struct shader_frame frame;
    memcpy(&frame, data, sizeof frame);
    struct shader_inputs inputs = {
        target->width,
        target->height,
        frame.live ? target->seconds : frame.seconds,
        target->background,
        { 0 },
    };
    const unsigned char *app = (const unsigned char *)data + sizeof frame;
    size_t app_bytes = frame.code->data_bytes;
    struct shader_window *w = target->state;
    if (w->chain && w->extent.width == inputs.width &&
        w->extent.height == inputs.height && w->last.code == frame.code &&
        w->last.steps == frame.steps && w->last.seconds == inputs.time &&
        w->background == target->background &&
        (!app_bytes || !memcmp(w->last_data, app, app_bytes)) &&
        !memcmp(w->last.colors, frame.colors, sizeof frame.colors))
        return true;
    if (app_bytes && w->last.code != frame.code) {
        void *space = realloc(w->last_data, app_bytes);
        if (!space)
            return false;
        w->last_data = space;
    }
    /* Not the last frame's until it is drawn. */
    w->last.code = NULL;
    if (!dispatch(&frame, app, inputs, w))
        return false;
    if (app_bytes)
        memcpy(w->last_data, app, app_bytes);
    w->last = frame;
    w->last.seconds = inputs.time;
    w->background = target->background;
    return true;
}

static void paint_shader(const sw_canvas *canvas, const void *data,
                         size_t bytes) {
    (void)bytes;
    int w = canvas->width, h = canvas->height;
    if (w <= 0 || h <= 0)
        return;
    struct shader_frame frame;
    memcpy(&frame, data, sizeof frame);
    struct shader_program *program = gpu.device ? program_of(frame.code) : NULL;
    if (program && gpu.wsi && gpu.debug && !program->copied) {
        program->copied = true;
        fprintf(stderr, "swan: copying shader %s to the window\n",
                frame.code->name);
    }
    struct shader_inputs inputs = { w, h, frame.seconds, 0, { 0 } };
    if (!dispatch(&frame, (const unsigned char *)data + sizeof frame, inputs,
                  NULL)) {
        /* What is behind the shader shows instead. */
        give_up("one couldn't be drawn");
        return;
    }
    sw_canvas_blit(canvas, gpu.pixels + OUTPUT_AT);
}

static bool shader_moves(const void *data) {
    struct shader_frame frame;
    memcpy(&frame, data, sizeof frame);
    return frame.live;
}

static const sw_surface_backend shader_backend = { presentation_available,
                                                   present_shader, shutdown_gpu,
                                                   shader_moves };

void sw__draw_shader(sw_ui *ui, struct shader_code *code, float seconds,
                     uint32_t steps, const void *data, size_t bytes,
                     const sw_style *styles, int count) {
    if (bytes && !code->data_bytes) {
        fprintf(stderr,
                "swan: shader %s was given a struct, but its main takes none. "
                "Add it "
                "there: float4 main(SwanFragment f, your_struct s)\n",
                code->name);
        exit(EXIT_FAILURE);
    }
    if (bytes != code->data_bytes || (bytes && !data)) {
        fprintf(stderr,
                "swan: shader %s takes a struct of %zu bytes, but was given "
                "%zu. Pass a "
                "pointer to it: sw_shader(ui, %s, &s)\n",
                code->name, code->data_bytes, data ? bytes : 0, code->name);
        exit(EXIT_FAILURE);
    }
    /* Without f.time every frame is the same, so leave the time out. */
    bool live = seconds < 0 && code->moves && !without_gpu;
    if (seconds < 0)
        seconds = live ? sw_time(ui) : 0;
    struct shader_frame frame = {
        .code = code,
        .seconds = seconds,
        .steps = steps,
        .live = live,
    };
    for (int i = 0; i < SW_COLOR_COUNT; i++)
        frame.colors[i] = sw_argb(ui, i);
    /* swan copies this at once. */
    static unsigned char packed[sizeof frame + DATA_LIMIT];
    memcpy(packed, &frame, sizeof frame);
    if (bytes)
        memcpy(packed + sizeof frame, data, bytes);
    sw_drawing drawing = { 0, 0, paint_shader, packed, sizeof frame + bytes };
    sw_surface_with(ui, &drawing, &shader_backend, styles, count);
}
