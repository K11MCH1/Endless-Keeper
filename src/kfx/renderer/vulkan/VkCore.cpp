/******************************************************************************/
// Endless Keeper - Vulkan renderer
/******************************************************************************/
/** @file VkCore.cpp
 *     Vulkan device, frames in flight, uploads, render passes, swapchain and readback.
 * @par Coordinates
 *     Images are stored the way OpenGL stores them: row 0 is the BOTTOM of the picture. Viewports and scissors
 *     take OpenGL's window coordinates unchanged (positive height), so NDC y=-1 lands in row 0 as in OpenGL,
 *     gl_FragCoord has the same values, and every pass that samples a captured image reads it as OpenGL does.
 *     Only the swapchain blit and the readbacks turn the picture over (as OpenGL's blit and glReadPixels do).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/vulkan/VkCore.h"
#include "kfx/renderer/RendererCosts.h"
#include "kfx/renderer/RendererManager.h"
#include "bflib_basics.h"
#include "globals.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include "kfx/renderer/vulkan/VkPrerotate_gen.h"
#include "kfx/renderer/vulkan/VkTerrain_gen.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include "post_inc.h"

static inline uint64_t vk_now_ns()
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// A missed frame on the game thread alone cannot identify the wait.
static void report_slow_vk(const char *step,uint64_t begin)
{
    const uint64_t ms=(vk_now_ns()-begin)/1000000;
    if (ms>=150) WARNLOG("Vulkan %s waited %lu ms",step,(unsigned long)ms);
}

static const VkDeviceSize kRingSize = 8u * 1024u * 1024u;

/******************************************************************************/
/* instance + device selection (shared by the probe and Init)                 */
/******************************************************************************/

static bool env_on(const char* name)
{
    const char* v = SDL_getenv(name);
    return v != nullptr && v[0] != '\0' && v[0] != '0';
}

static VKAPI_ATTR VkBool32 VKAPI_CALL vk_debug_callback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT /*types*/, const VkDebugUtilsMessengerCallbackDataEXT* data, void* /*user*/)
{
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
        ERRORLOG("[VK] %s", data->pMessage);
    else if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
        WARNLOG("[VK] %s", data->pMessage);
    return VK_FALSE;
}

static bool has_ext(const std::vector<VkExtensionProperties>& list, const char* name)
{
    for (const VkExtensionProperties& e : list)
        if (strcmp(e.extensionName, name) == 0)
            return true;
    return false;
}

static bool create_instance(bool validation, VkInstance& out, std::string& reason, bool* out_debug_utils)
{
    const char* why = nullptr;
    if (!VkLoader_LoadGlobal(&why))
    {
        reason = why ? why : "no Vulkan loader";
        return false;
    }
    uint32_t inst_version = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion != nullptr)
        vkEnumerateInstanceVersion(&inst_version);
    if (inst_version < VK_API_VERSION_1_1)
    {
        reason = "the Vulkan loader is only version 1.0";
        return false;
    }

    Uint32 sdl_count = 0;
    char const* const* sdl_exts = SDL_Vulkan_GetInstanceExtensions(&sdl_count);
    if (sdl_exts == nullptr)
    {
        reason = std::string("SDL has no Vulkan surface support: ") + SDL_GetError();
        return false;
    }
    uint32_t avail_count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &avail_count, nullptr);
    std::vector<VkExtensionProperties> avail(avail_count);
    vkEnumerateInstanceExtensionProperties(nullptr, &avail_count, avail.data());

    std::vector<const char*> exts;
    for (Uint32 i = 0; i < sdl_count; i++)
    {
        if (!has_ext(avail, sdl_exts[i]))
        {
            reason = std::string("instance extension missing: ") + sdl_exts[i];
            return false;
        }
        exts.push_back(sdl_exts[i]);
    }
    std::vector<const char*> layers;
    bool debug_utils = false;
    if (validation)
    {
        uint32_t lc = 0;
        vkEnumerateInstanceLayerProperties(&lc, nullptr);
        std::vector<VkLayerProperties> lp(lc);
        vkEnumerateInstanceLayerProperties(&lc, lp.data());
        for (const VkLayerProperties& l : lp)
            if (strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0)
                layers.push_back("VK_LAYER_KHRONOS_validation");
        if (layers.empty())
            WARNLOG("Vulkan: KFX_VK_VALIDATION set but the validation layer is not installed");
        if (has_ext(avail, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
        {
            exts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            debug_utils = true;
        }
    }

    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    app.pApplicationName = "Endless Keeper";
    app.applicationVersion = 1;
    app.pEngineName = "KeeperFX";
    app.engineVersion = 1;
    app.apiVersion = (inst_version >= VK_API_VERSION_1_3) ? VK_API_VERSION_1_3 : VK_API_VERSION_1_1;

    VkInstanceCreateInfo ci = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    ci.pApplicationInfo = &app;
    ci.enabledExtensionCount = (uint32_t)exts.size();
    ci.ppEnabledExtensionNames = exts.data();
    ci.enabledLayerCount = (uint32_t)layers.size();
    ci.ppEnabledLayerNames = layers.data();
    VkResult r = vkCreateInstance(&ci, nullptr, &out);
    if (r != VK_SUCCESS)
    {
        reason = "vkCreateInstance failed (" + std::to_string((int)r) + ")";
        return false;
    }
    if (!VkLoader_LoadInstance(out))
    {
        reason = "the Vulkan instance lacks functions";
        PFN_vkDestroyInstance destroy = (PFN_vkDestroyInstance)vkGetInstanceProcAddr(out, "vkDestroyInstance");
        if (destroy) destroy(out, nullptr);
        out = VK_NULL_HANDLE;
        return false;
    }
    if (out_debug_utils) *out_debug_utils = debug_utils;
    return true;
}

struct VkPick {
    VkPhysicalDevice pd = VK_NULL_HANDLE;
    uint32_t qfi = 0;
    uint32_t timestamp_bits = 0;
    uint32_t api = 0;
    bool core13 = false;
    std::vector<const char*> exts;
    VkFormat depth = VK_FORMAT_UNDEFINED;
    std::string name;
    bool memory_budget = false;
};

static bool format_has(VkPhysicalDevice pd, VkFormat f, VkFormatFeatureFlags want)
{
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(pd, f, &fp);
    return (fp.optimalTilingFeatures & want) == want;
}

static bool device_suitable(VkInstance inst, VkPhysicalDevice pd, VkPick& out, std::string& why)
{
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(pd, &p);
    out.name = p.deviceName;
    out.api = p.apiVersion;
    if (p.apiVersion < VK_API_VERSION_1_1) { why = "Vulkan 1.0 only"; return false; }
    if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU && !env_on("KFX_VK_ALLOW_CPU")) { why = "a CPU (software) device"; return false; }

    uint32_t qc = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &qc, nullptr);
    std::vector<VkQueueFamilyProperties> qp(qc);
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &qc, qp.data());
    bool found = false;
    for (uint32_t i = 0; i < qc; i++)
    {
        if ((qp[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && SDL_Vulkan_GetPresentationSupport(inst, pd, i))
        {
            out.qfi = i;
            out.timestamp_bits = qp[i].timestampValidBits;
            found = true;
            break;
        }
    }
    if (!found) { why = "no graphics queue that can present"; return false; }

    uint32_t ec = 0;
    vkEnumerateDeviceExtensionProperties(pd, nullptr, &ec, nullptr);
    std::vector<VkExtensionProperties> ep(ec);
    vkEnumerateDeviceExtensionProperties(pd, nullptr, &ec, ep.data());
    if (!has_ext(ep, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) { why = "no swapchain extension"; return false; }
    out.exts.clear();
    out.exts.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    out.memory_budget = has_ext(ep, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME); // (only read for the video memory report)
    if (out.memory_budget)
        out.exts.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);

    out.core13 = p.apiVersion >= VK_API_VERSION_1_3;
    if (!out.core13)
    {
        if (!has_ext(ep, VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME)) { why = "no dynamic rendering"; return false; }
        out.exts.push_back(VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME);
        if (p.apiVersion < VK_API_VERSION_1_2)
        {
            if (!has_ext(ep, VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME) || !has_ext(ep, VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME))
            { why = "no depth/stencil resolve"; return false; }
            out.exts.push_back(VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME);
            out.exts.push_back(VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME);
        }
    }
    PFN_vkGetPhysicalDeviceFeatures2 gpdf2 = vkGetPhysicalDeviceFeatures2 ? vkGetPhysicalDeviceFeatures2 : vkGetPhysicalDeviceFeatures2KHR;
    if (gpdf2 == nullptr) { why = "no vkGetPhysicalDeviceFeatures2"; return false; }
    VkPhysicalDeviceDynamicRenderingFeaturesKHR dr = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES_KHR };
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    f2.pNext = &dr;
    gpdf2(pd, &f2);
    if (!dr.dynamicRendering) { why = "dynamic rendering not supported"; return false; }

    const VkFormatFeatureFlags ds = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (format_has(pd, VK_FORMAT_D24_UNORM_S8_UINT, ds)) out.depth = VK_FORMAT_D24_UNORM_S8_UINT;
    else if (format_has(pd, VK_FORMAT_D32_SFLOAT_S8_UINT, ds)) out.depth = VK_FORMAT_D32_SFLOAT_S8_UINT;
    else { why = "no depth/stencil format"; return false; }
    const VkFormatFeatureFlags rt = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT
                                  | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT;
    if (!format_has(pd, VK_FORMAT_R8G8B8A8_UNORM, rt)) { why = "RGBA8 render targets not supported"; return false; }
    if (!format_has(pd, VK_FORMAT_R8_UNORM, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) { why = "R8 textures not supported"; return false; }
    return true;
}

static int device_score(VkPhysicalDevice pd)
{
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(pd, &p);
    switch (p.deviceType)
    {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:   return 1000;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 500;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:    return 100;
    default:                                     return 1;
    }
}

static bool pick_device(VkInstance inst, VkPick& out, std::string& reason)
{
    uint32_t n = 0;
    VkResult r = vkEnumeratePhysicalDevices(inst, &n, nullptr);
    if (r != VK_SUCCESS)
    {
        reason = "vkEnumeratePhysicalDevices (count) failed (" + std::to_string((int)r) + ")";
        return false;
    }
    if (n == 0) { reason = "no Vulkan device"; return false; }
    std::vector<VkPhysicalDevice> pds(n);
    // The count query can succeed even when the driver fails to return the handles.
    r = vkEnumeratePhysicalDevices(inst, &n, pds.data());
    if (r != VK_SUCCESS)
    {
        reason = "vkEnumeratePhysicalDevices (list) failed (" + std::to_string((int)r) + ")";
        return false;
    }
    const char* force = SDL_getenv("KFX_VK_DEVICE");
    int best = -1;
    VkPick best_pick;
    std::string whys;
    for (uint32_t i = 0; i < n; i++)
    {
        if (force != nullptr && force[0] != '\0' && atoi(force) != (int)i)
            continue;
        VkPick pick;
        std::string why;
        if (pds[i] == VK_NULL_HANDLE)
        {
            WARNLOG("Vulkan: skipping null device %u", i);
            continue;
        }
        if (!device_suitable(inst, pds[i], pick, why))
        {
            SYNCLOG("Vulkan: device %u (%s) not usable: %s", i, pick.name.c_str(), why.c_str());
            if (!whys.empty()) whys += "; ";
            whys += pick.name + ": " + why;
            continue;
        }
        const int score = device_score(pds[i]);
        if (score > best)
        {
            best = score;
            pick.pd = pds[i];
            best_pick = pick;
        }
    }
    if (best < 0)
    {
        reason = whys.empty() ? "no usable Vulkan device" : whys;
        return false;
    }
    out = best_pick;
    return true;
}

bool VkCore_Probe(std::string& reason, std::string& device)
{
    if (env_on("KFX_VK_DISABLE"))
    {
        reason = "turned off by KFX_VK_DISABLE";
        return false;
    }
    VkInstance inst = VK_NULL_HANDLE;
    const char* video = SDL_GetCurrentVideoDriver();
    SYNCLOG("Vulkan: probing loader and instance (SDL video: %s)", video ? video : "none");
    if (!create_instance(false, inst, reason, nullptr))
        return false;
    VkPick pick;
    SYNCLOG("Vulkan: probing physical devices and presentation support");
    const bool ok = pick_device(inst, pick, reason);
    if (ok)
        device = pick.name;
    vkDestroyInstance(inst, nullptr);
    VkLoader_Reset();
    return ok;
}

/******************************************************************************/
/* barriers                                                                   */
/******************************************************************************/

static void layout_stage_access(VkImageLayout layout, VkPipelineStageFlags& stage, VkAccessFlags& access)
{
    switch (layout)
    {
    case VK_IMAGE_LAYOUT_UNDEFINED:
        stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT; access = 0; break;
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        access = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT; break;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        stage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        access = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT; break;
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        stage = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        access = VK_ACCESS_SHADER_READ_BIT; break;
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
        stage = VK_PIPELINE_STAGE_TRANSFER_BIT; access = VK_ACCESS_TRANSFER_READ_BIT; break;
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        stage = VK_PIPELINE_STAGE_TRANSFER_BIT; access = VK_ACCESS_TRANSFER_WRITE_BIT; break;
    case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
        stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT; access = 0; break;
    default:
        stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT; access = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT; break;
    }
}

void VkCore_ImageBarrier(VkCommandBuffer cmd, VkImageObj& img, VkImageLayout from, VkImageLayout to,
                         VkPipelineStageFlags src_stage, VkAccessFlags src_access,
                         VkPipelineStageFlags dst_stage, VkAccessFlags dst_access)
{
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    b.oldLayout = from;
    b.newLayout = to;
    b.srcAccessMask = src_access;
    b.dstAccessMask = dst_access;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img.image;
    b.subresourceRange.aspectMask = img.aspect;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.layerCount = (uint32_t)img.layers;
    vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, nullptr, 0, nullptr, 1, &b);
}

static void barrier_auto(VkCommandBuffer cmd, VkImageObj& img, VkImageLayout from, VkImageLayout to)
{
    VkPipelineStageFlags ss, ds;
    VkAccessFlags sa, da;
    layout_stage_access(from, ss, sa);
    layout_stage_access(to, ds, da);
    VkCore_ImageBarrier(cmd, img, from, to, ss, sa, ds, da);
}

/******************************************************************************/
/* init / shutdown                                                            */
/******************************************************************************/

bool VkCore::Init(SDL_Window* window, bool want_present, std::string& reason)
{
    bool debug_utils = false;
    if (!create_instance(env_on("KFX_VK_VALIDATION"), instance, reason, &debug_utils))
        return false;
    if (debug_utils && vkCreateDebugUtilsMessengerEXT != nullptr)
    {
        VkDebugUtilsMessengerCreateInfoEXT mci = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
        mci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        mci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT
                        | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        mci.pfnUserCallback = vk_debug_callback;
        vkCreateDebugUtilsMessengerEXT(instance, &mci, nullptr, &m_messenger);
    }
    VkPick pick;
    if (!pick_device(instance, pick, reason))
        return false;
    phys = pick.pd;
    queue_family = pick.qfi;
    m_timestamp_mask = pick.timestamp_bits ? UINT64_MAX >> (64 - pick.timestamp_bits) : 0;
    depth_format = pick.depth;
    depth_sampleable = format_has(pick.pd, depth_format, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
    device_name = pick.name;
    memory_budget_ext = pick.memory_budget;
    vkGetPhysicalDeviceProperties(phys, &props);
    vkGetPhysicalDeviceMemoryProperties(phys, &memprops);

    if (env_on("KFX_VK_FAIL_LATE"))
    {
        reason = "late failure asked for by KFX_VK_FAIL_LATE";
        return false;
    }

    m_window = window;
    if (want_present && window != nullptr)
    {
        if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &m_surface))
        {
            reason = std::string("SDL_Vulkan_CreateSurface failed: ") + SDL_GetError();
            m_surface = VK_NULL_HANDLE;
            return false;
        }
        VkBool32 supported = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(phys, queue_family, m_surface, &supported);
        if (!supported)
        {
            reason = "the GPU cannot present to this window";
            return false;
        }
#ifdef __ANDROID__
        m_native_window = SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr);
#endif
    }

    const float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    qci.queueFamilyIndex = queue_family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    VkPhysicalDeviceDynamicRenderingFeaturesKHR dr = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES_KHR };
    dr.dynamicRendering = VK_TRUE;
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    f2.pNext = &dr;
    m_gpu_depth = false;
    if (env_on("KFX_VK_GPU_DEPTH"))
    {
        VkPhysicalDeviceFeatures features = {};
        vkGetPhysicalDeviceFeatures(phys, &features);
        uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, families.data());
        if (features.multiDrawIndirect && queue_family < count &&
            (families[queue_family].queueFlags & VK_QUEUE_COMPUTE_BIT))
        {
            m_gpu_depth = true;
            f2.features.multiDrawIndirect = VK_TRUE;
        }
    }
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    dci.pNext = &f2;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = (uint32_t)pick.exts.size();
    dci.ppEnabledExtensionNames = pick.exts.data();
    VkResult r = vkCreateDevice(phys, &dci, nullptr, &device);
    if (r != VK_SUCCESS)
    {
        reason = "vkCreateDevice failed (" + std::to_string((int)r) + ")";
        device = VK_NULL_HANDLE;
        return false;
    }
    m_swapchain_ext = true;
    if (!VkLoader_LoadDevice(device, pick.core13, m_swapchain_ext))
    {
        reason = "the Vulkan device lacks functions";
        return false;
    }
    vkGetDeviceQueue(device, queue_family, 0, &queue);

    VkPipelineCacheCreateInfo pcci = { VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
    vkCreatePipelineCache(device, &pcci, nullptr, &pipeline_cache);

    for (Frame& f : m_frames)
    {
        if (m_timestamp_mask)
        {
            VkQueryPoolCreateInfo qi = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
            qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qi.queryCount = 4;
            if (vkCreateQueryPool(device, &qi, nullptr, &f.timestamps) != VK_SUCCESS)
                f.timestamps = VK_NULL_HANDLE; // optional diagnostics
        }
        VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
        cpci.queueFamilyIndex = queue_family;
        cpci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        if (vkCreateCommandPool(device, &cpci, nullptr, &f.pool) != VK_SUCCESS)
        { reason = "vkCreateCommandPool failed"; return false; }
        VkCommandBufferAllocateInfo cbai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
        cbai.commandPool = f.pool;
        cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbai.commandBufferCount = 2;
        VkCommandBuffer cbs[2];
        if (vkAllocateCommandBuffers(device, &cbai, cbs) != VK_SUCCESS)
        { reason = "vkAllocateCommandBuffers failed"; return false; }
        f.upload_cmd = cbs[0];
        f.main_cmd = cbs[1];
        VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        vkCreateFence(device, &fci, nullptr, &f.fence);
        VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        vkCreateSemaphore(device, &sci, nullptr, &f.acquired);
        if (!CreateBuffer(f.ring, kRingSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT
                          | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true))
        { reason = "ring buffer allocation failed"; return false; }
    }
    VkCommandPoolCreateInfo ipci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    ipci.queueFamilyIndex = queue_family;
    ipci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    vkCreateCommandPool(device, &ipci, nullptr, &m_init_pool);
    VkCommandBufferAllocateInfo icbai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    icbai.commandPool = m_init_pool;
    icbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    icbai.commandBufferCount = 1;
    vkAllocateCommandBuffers(device, &icbai, &m_init_cmd);

    RendererSetDeviceName(props.deviceName);
    SYNCLOG("Vulkan: device '%s', API %u.%u.%u, driver 0x%x, depth format %d", props.deviceName,
            VK_API_VERSION_MAJOR(props.apiVersion), VK_API_VERSION_MINOR(props.apiVersion),
            VK_API_VERSION_PATCH(props.apiVersion), props.driverVersion, (int)depth_format);
    return true;
}

void VkCore::Shutdown()
{
    if (device != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(device);
        if (m_init_open)
        {
            vkEndCommandBuffer(m_init_cmd);
            m_init_open = false;
        }
        for (VkBufferObj& b : m_init_temp) DestroyBuffer(b);
        m_init_temp.clear();
        for (auto& fn : m_pending_init_garbage) fn();
        m_pending_init_garbage.clear();
        DestroySwapchain();
        DestroyRotatePipeline();
        if (m_depth_pipeline) vkDestroyPipeline(device, m_depth_pipeline, nullptr);
        if (m_depth_layout) vkDestroyPipelineLayout(device, m_depth_layout, nullptr);
        if (m_depth_set) vkDestroyDescriptorSetLayout(device, m_depth_set, nullptr);
        m_depth_pipeline = VK_NULL_HANDLE;
        m_depth_layout = VK_NULL_HANDLE;
        m_depth_set = VK_NULL_HANDLE;
        for (Frame& f : m_frames)
        {
            RunGarbage(f);
            DestroyBuffer(f.rb_host);
            DestroyBuffer(f.rb_dev);
            for (VkDescriptorPool p : f.desc_pools) vkDestroyDescriptorPool(device, p, nullptr);
            f.desc_pools.clear();
            DestroyBuffer(f.indirect);
            DestroyBuffer(f.probe);
            DestroyBuffer(f.resident);
            DestroyBuffer(f.terrain);
            DestroyBuffer(f.ring);
            if (f.timestamps) vkDestroyQueryPool(device, f.timestamps, nullptr);
            if (f.fence) vkDestroyFence(device, f.fence, nullptr);
            if (f.acquired) vkDestroySemaphore(device, f.acquired, nullptr);
            if (f.pool) vkDestroyCommandPool(device, f.pool, nullptr);
            f = Frame();
        }
        if (m_init_pool) vkDestroyCommandPool(device, m_init_pool, nullptr);
        m_init_pool = VK_NULL_HANDLE;
        for (auto& kv : m_samplers) vkDestroySampler(device, kv.second, nullptr);
        m_samplers.clear();
        if (pipeline_cache) vkDestroyPipelineCache(device, pipeline_cache, nullptr);
        pipeline_cache = VK_NULL_HANDLE;
        vkDestroyDevice(device, nullptr);
        device = VK_NULL_HANDLE;
    }
    if (instance != VK_NULL_HANDLE)
    {
        if (m_surface != VK_NULL_HANDLE)
            vkDestroySurfaceKHR(instance, m_surface, nullptr);
        m_surface = VK_NULL_HANDLE;
        if (m_messenger != VK_NULL_HANDLE && vkDestroyDebugUtilsMessengerEXT != nullptr)
            vkDestroyDebugUtilsMessengerEXT(instance, m_messenger, nullptr);
        m_messenger = VK_NULL_HANDLE;
        vkDestroyInstance(instance, nullptr);
        instance = VK_NULL_HANDLE;
    }
    VkLoader_Reset();
}

/******************************************************************************/
/* objects                                                                    */
/******************************************************************************/

uint32_t VkCore::FindMemoryType(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid)
{
    for (uint32_t i = 0; i < memprops.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (memprops.memoryTypes[i].propertyFlags & want) == want
            && (memprops.memoryTypes[i].propertyFlags & avoid) == 0)
            return i;
    if (avoid != 0)
        return FindMemoryType(bits, want, 0);
    return UINT32_MAX;
}

static VkImageAspectFlags format_aspect(VkFormat f)
{
    switch (f)
    {
    case VK_FORMAT_D24_UNORM_S8_UINT:
    case VK_FORMAT_D32_SFLOAT_S8_UINT:
    case VK_FORMAT_D16_UNORM_S8_UINT:
        return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    case VK_FORMAT_D32_SFLOAT:
    case VK_FORMAT_D16_UNORM:
        return VK_IMAGE_ASPECT_DEPTH_BIT;
    default:
        return VK_IMAGE_ASPECT_COLOR_BIT;
    }
}

bool VkCore::CreateImage(VkImageObj& out, int32_t w, int32_t h, int32_t layers, VkFormat format,
                         VkImageUsageFlags usage, const char* name, bool force_array)
{
    out = VkImageObj();
    if (w <= 0 || h <= 0 || layers <= 0)
        return false;
    VkImageCreateInfo ici = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = format;
    ici.extent = { (uint32_t)w, (uint32_t)h, 1 };
    ici.mipLevels = 1;
    ici.arrayLayers = (uint32_t)layers;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = usage;
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult r = vkCreateImage(device, &ici, nullptr, &out.image);
    if (r != VK_SUCCESS)
    {
        ERRORLOG("Vulkan: vkCreateImage '%s' %dx%dx%d format %d failed (%d)", name, w, h, layers, (int)format, (int)r);
        out.image = VK_NULL_HANDLE;
        return false;
    }
    VkMemoryRequirements mr;
    vkGetImageMemoryRequirements(device, out.image, &mr);
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    mai.allocationSize = mr.size;
    mai.memoryTypeIndex = FindMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(device, &mai, nullptr, &out.memory) != VK_SUCCESS)
    {
        ERRORLOG("Vulkan: no memory for image '%s' (%u bytes)", name, (unsigned)mr.size);
        vkDestroyImage(device, out.image, nullptr);
        out = VkImageObj();
        return false;
    }
    vkBindImageMemory(device, out.image, out.memory, 0);
    out.alloc = mr.size;
    out.format = format;
    out.aspect = format_aspect(format);
    out.width = w;
    out.height = h;
    out.layers = layers;
    out.is_array = force_array || layers > 1;
    VkImageViewCreateInfo vci = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    vci.image = out.image;
    vci.viewType = out.is_array ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    vci.format = format;
    vci.subresourceRange.aspectMask = (out.aspect & VK_IMAGE_ASPECT_DEPTH_BIT) ? (VkImageAspectFlags)VK_IMAGE_ASPECT_DEPTH_BIT : out.aspect;
    vci.subresourceRange.levelCount = 1;
    vci.subresourceRange.layerCount = (uint32_t)layers;
    if (vkCreateImageView(device, &vci, nullptr, &out.view) != VK_SUCCESS)
    {
        ERRORLOG("Vulkan: vkCreateImageView '%s' failed", name);
        vkDestroyImage(device, out.image, nullptr);
        vkFreeMemory(device, out.memory, nullptr);
        out = VkImageObj();
        return false;
    }
    mem_images += out.alloc;
    return true;
}

void VkCore::DestroyImage(VkImageObj& img)
{
    if (img.image == VK_NULL_HANDLE)
        return;
    VkImage image = img.image;
    VkImageView view = img.view;
    VkDeviceMemory mem = img.memory;
    VkDevice dev = device;
    const VkDeviceSize alloc = img.alloc;
    Defer([this, dev, image, view, mem, alloc]() {
        if (view) vkDestroyImageView(dev, view, nullptr);
        vkDestroyImage(dev, image, nullptr);
        if (mem) vkFreeMemory(dev, mem, nullptr);
        mem_images -= alloc;
    });
    img = VkImageObj();
}

bool VkCore::CreateBuffer(VkBufferObj& out, VkDeviceSize size, VkBufferUsageFlags usage, bool host_visible)
{
    out = VkBufferObj();
    VkBufferCreateInfo bci = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    bci.size = size;
    bci.usage = usage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device, &bci, nullptr, &out.buffer) != VK_SUCCESS)
        return false;
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(device, out.buffer, &mr);
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    mai.allocationSize = mr.size;
    if (host_visible)
    {
        // readbacks want cached memory; uploads want coherent
        const bool readback = (usage & VK_BUFFER_USAGE_TRANSFER_DST_BIT) != 0;
        mai.memoryTypeIndex = readback
            ? FindMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT)
            : UINT32_MAX;
        if (mai.memoryTypeIndex == UINT32_MAX)
            mai.memoryTypeIndex = FindMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    }
    else
        mai.memoryTypeIndex = FindMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(device, &mai, nullptr, &out.memory) != VK_SUCCESS)
    {
        vkDestroyBuffer(device, out.buffer, nullptr);
        out = VkBufferObj();
        return false;
    }
    if (vkBindBufferMemory(device, out.buffer, out.memory, 0) != VK_SUCCESS)
    {
        vkDestroyBuffer(device, out.buffer, nullptr);
        vkFreeMemory(device, out.memory, nullptr);
        out = VkBufferObj();
        return false;
    }
    out.size = size;
    out.alloc = mr.size;
    out.host = host_visible;
    out.local = (memprops.memoryTypes[mai.memoryTypeIndex].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0;
    if (out.local) mem_buffers_local += out.alloc;
    out.cached = (memprops.memoryTypes[mai.memoryTypeIndex].propertyFlags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) != 0;
    (host_visible ? mem_buffers_host : mem_buffers_device) += out.alloc;
    if (host_visible && vkMapMemory(device, out.memory, 0, VK_WHOLE_SIZE, 0, &out.mapped) != VK_SUCCESS)
    {
        DestroyBuffer(out);
        return false;
    }
    return true;
}

void VkCore::DestroyBuffer(VkBufferObj& buf)
{
    if (buf.buffer == VK_NULL_HANDLE)
        return;
    if (buf.mapped) vkUnmapMemory(device, buf.memory);
    vkDestroyBuffer(device, buf.buffer, nullptr);
    vkFreeMemory(device, buf.memory, nullptr);
    (buf.host ? mem_buffers_host : mem_buffers_device) -= buf.alloc;
    if (buf.local) mem_buffers_local -= buf.alloc;
    buf = VkBufferObj();
}

VkSampler VkCore::GetSampler(bool linear, bool repeat)
{
    const uint32_t key = (linear ? 1u : 0u) | (repeat ? 2u : 0u);
    auto it = m_samplers.find(key);
    if (it != m_samplers.end())
        return it->second;
    VkSamplerCreateInfo sci = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    sci.magFilter = linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sci.minFilter = sci.magFilter;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    const VkSamplerAddressMode mode = repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeU = sci.addressModeV = sci.addressModeW = mode;
    sci.maxLod = 0.0f;
    VkSampler s = VK_NULL_HANDLE;
    vkCreateSampler(device, &sci, nullptr, &s);
    m_samplers[key] = s;
    return s;
}

VkShaderModule VkCore::CreateShaderModule(const uint32_t* code, size_t size)
{
    VkShaderModuleCreateInfo smci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    smci.codeSize = size;
    smci.pCode = code;
    VkShaderModule m = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &smci, nullptr, &m) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    return m;
}

VkDescriptorSetLayout VkCore::CreateSetLayout(const std::vector<VkDescriptorSetLayoutBinding>& bindings)
{
    VkDescriptorSetLayoutCreateInfo ci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    ci.bindingCount = (uint32_t)bindings.size();
    ci.pBindings = bindings.data();
    VkDescriptorSetLayout l = VK_NULL_HANDLE;
    vkCreateDescriptorSetLayout(device, &ci, nullptr, &l);
    return l;
}

VkPipeline VkCore::CreatePipeline(const VkPipelineDesc& d)
{
    VkShaderModule vs = CreateShaderModule(d.vs_code, d.vs_size);
    VkShaderModule fs = CreateShaderModule(d.fs_code, d.fs_size);
    if (vs == VK_NULL_HANDLE || fs == VK_NULL_HANDLE)
    {
        ERRORLOG("Vulkan: shader module failed for pipeline '%s'", d.debug_name);
        if (vs) vkDestroyShaderModule(device, vs, nullptr);
        if (fs) vkDestroyShaderModule(device, fs, nullptr);
        return VK_NULL_HANDLE;
    }
    VkPipelineShaderStageCreateInfo stages[2] = {};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vs;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs;
    stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    vi.vertexBindingDescriptionCount = (uint32_t)d.bindings.size();
    vi.pVertexBindingDescriptions = d.bindings.data();
    vi.vertexAttributeDescriptionCount = (uint32_t)d.attributes.size();
    vi.pVertexAttributeDescriptions = d.attributes.data();
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    ia.topology = d.topology;
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    ds.depthTestEnable = d.depth_test ? VK_TRUE : VK_FALSE;
    ds.depthWriteEnable = d.depth_write ? VK_TRUE : VK_FALSE;
    ds.depthCompareOp = d.depth_test ? d.depth_op : VK_COMPARE_OP_ALWAYS;
    ds.stencilTestEnable = d.stencil_test ? VK_TRUE : VK_FALSE;
    ds.front = d.stencil_front;
    ds.back = d.stencil_back;
    ds.maxDepthBounds = 1.0f;
    VkPipelineColorBlendAttachmentState cba = {};
    cba.blendEnable = d.blend ? VK_TRUE : VK_FALSE;
    cba.srcColorBlendFactor = d.src_color;
    cba.dstColorBlendFactor = d.dst_color;
    cba.colorBlendOp = d.color_op;
    cba.srcAlphaBlendFactor = d.src_alpha;
    cba.dstAlphaBlendFactor = d.dst_alpha;
    cba.alphaBlendOp = d.alpha_op;
    cba.colorWriteMask = d.write_mask;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;
    const VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_STENCIL_REFERENCE };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    dy.dynamicStateCount = 3;
    dy.pDynamicStates = dyn;

    VkPipelineRenderingCreateInfoKHR rci = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR };
    rci.colorAttachmentCount = 1;
    rci.pColorAttachmentFormats = &d.color_format;
    rci.depthAttachmentFormat = d.has_depth ? depth_format : VK_FORMAT_UNDEFINED;
    rci.stencilAttachmentFormat = d.has_depth ? depth_format : VK_FORMAT_UNDEFINED;

    VkGraphicsPipelineCreateInfo gci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    gci.pNext = &rci;
    gci.stageCount = 2;
    gci.pStages = stages;
    gci.pVertexInputState = &vi;
    gci.pInputAssemblyState = &ia;
    gci.pViewportState = &vp;
    gci.pRasterizationState = &rs;
    gci.pMultisampleState = &ms;
    gci.pDepthStencilState = &ds;
    gci.pColorBlendState = &cb;
    gci.pDynamicState = &dy;
    gci.layout = d.layout;
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = vkCreateGraphicsPipelines(device, pipeline_cache, 1, &gci, nullptr, &p);
    vkDestroyShaderModule(device, vs, nullptr);
    vkDestroyShaderModule(device, fs, nullptr);
    if (r != VK_SUCCESS)
    {
        ERRORLOG("Vulkan: pipeline '%s' failed (%d)", d.debug_name, (int)r);
        return VK_NULL_HANDLE;
    }
    return p;
}

void VkCore::Defer(std::function<void()> fn)
{
    if (m_in_frame)
        m_frames[m_frame].garbage.push_back(std::move(fn));
    else
    {
        // between frames: the last submitted frame may still use it, so it waits for that slot's next turn
        const int last = (m_frame + kFramesInFlight - 1) % kFramesInFlight;
        if (m_frames[last].submitted)
            m_frames[last].garbage.push_back(std::move(fn));
        else
            m_pending_init_garbage.push_back(std::move(fn));
    }
}

void VkCore::RunGarbage(Frame& f)
{
    for (auto& fn : f.garbage) fn();
    f.garbage.clear();
    for (VkBufferObj& b : f.temp_buffers) DestroyBuffer(b);
    f.temp_buffers.clear();
}

/******************************************************************************/
/* frames                                                                     */
/******************************************************************************/

VkCommandBuffer VkCore::UploadCmd()
{
    if (m_in_frame)
    {
        m_frames[m_frame].upload_used = true;
        return m_frames[m_frame].upload_cmd;
    }
    if (!m_init_open)
    {
        VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(m_init_cmd, &bi);
        m_init_open = true;
    }
    return m_init_cmd;
}

void VkCore::FlushInit()
{
    if (!m_init_open)
        return;
    vkEndCommandBuffer(m_init_cmd);
    m_init_open = false;
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.commandBufferCount = 1;
    si.pCommandBuffers = &m_init_cmd;
    vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(queue);
    for (VkBufferObj& b : m_init_temp) DestroyBuffer(b);
    m_init_temp.clear();
}

void VkCore::MarkGpuPhase(uint32_t index)
{
    Frame& f = m_frames[m_frame];
    if (f.timestamps)
        vkCmdWriteTimestamp(f.main_cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, f.timestamps, index);
}

bool VkCore::BeginFrame()
{
    if (device_lost)
        return false;
    FlushInit();
    fence_ns = acquire_ns = submit_ns = 0;
    Frame& f = m_frames[m_frame];
    if (f.submitted)
    {
#ifdef __ANDROID__
        const uint64_t t0 = vk_now_ns();
#endif
        const uint64_t frameFence_start=vk_now_ns();
        VkResult r = vkWaitForFences(device, 1, &f.fence, VK_TRUE, UINT64_MAX);
        fence_ns = vk_now_ns() - frameFence_start;
        render_cost_add(RcFence, fence_ns);
        report_slow_vk("frameFence",frameFence_start);
#ifdef __ANDROID__
        {
            const uint64_t d = vk_now_ns() - t0;
            wait_fence_ns += d;
            wait_total_ns += d;
        }
#endif
        if (r != VK_SUCCESS)
        {
            ERRORLOG("Vulkan: frame fence failed (%d, last pass '%s')", (int)r, last_pass);
            device_lost = true;
            return false;
        }
        for (auto& fn : f.after_done) fn();
        f.after_done.clear();
        f.after_done_wait = false;
        f.submitted = false;
        // Reuse the slot's existing fence. Never stall to get telemetry.
        if (f.timestamps)
        {
            uint64_t tick[4];
            if (vkGetQueryPoolResults(device, f.timestamps, 0, 4, sizeof(tick), tick,
                                      sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
            {
                auto span = [&](int i) {
                    return (uint64_t)(((tick[i+1] - tick[i]) & m_timestamp_mask) * (double)props.limits.timestampPeriod);
                };
                render_cost_gpu(span(0), span(1), span(2));
            }
        }
    }
    vkResetFences(device, 1, &f.fence);
    f.rb_used = false;
    RunGarbage(f);
    if (!m_pending_init_garbage.empty())
    {
        // made before any frame: nothing in flight can use it once this slot's fence was waited
        for (auto& fn : m_pending_init_garbage) fn();
        m_pending_init_garbage.clear();
    }
    vkResetCommandPool(device, f.pool, 0);
    for (VkDescriptorPool p : f.desc_pools)
        vkResetDescriptorPool(device, p, 0);
    f.desc_pool_cur = 0;
    // Only touch this slot after its previous submission has retired.
    f.terrain_used = false;
    f.indirect_used = false;
    if (f.terrain.buffer && ++f.terrain_small >= 60)
    {
        if (env_on("KFX_RENDER_POOLLOG"))
            SYNCLOG("Vulkan terrain slot %d released after low demand", (int)m_frame);
        DestroyBuffer(f.probe);
        DestroyBuffer(f.resident);
        DestroyBuffer(f.terrain);
        f.terrain_valid = 0;
    }
    f.ring_used = 0;
    f.upload_used = false;

    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(f.upload_cmd, &bi);
    vkBeginCommandBuffer(f.main_cmd, &bi);
    if (f.timestamps)
    {
        vkCmdResetQueryPool(f.upload_cmd, f.timestamps, 0, 4);
        vkCmdWriteTimestamp(f.upload_cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, f.timestamps, 0);
    }
    m_in_frame = true;
    m_swap_index = UINT32_MAX;
    m_bound_color = m_bound_depth = nullptr;
    m_scissor_on = false;
    bind_serial++;
    last_pass = "frame start";
    return true;
}

void VkCore::SubmitFrame()
{
    if (!m_in_frame)
        return;
    EndPass();
    m_suspended = false;
    Frame& f = m_frames[m_frame];
    vkEndCommandBuffer(f.upload_cmd);
    MarkGpuPhase(3);
    vkEndCommandBuffer(f.main_cmd);
    VkCommandBuffer cmds[2] = { f.upload_cmd, f.main_cmd };
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.commandBufferCount = 2;
    si.pCommandBuffers = cmds;
#ifdef __ANDROID__
    // (pre-rotated, the image is first written as a colour attachment, not by a copy)
    const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
#else
    const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
#endif
    if (m_swap_index != UINT32_MAX)
    {
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &f.acquired;
        si.pWaitDstStageMask = &wait_stage;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &m_swap_done[m_swap_index];
    }
    const uint64_t submit_start=vk_now_ns();
    VkResult r = vkQueueSubmit(queue, 1, &si, f.fence);
    submit_ns = vk_now_ns() - submit_start;
    render_cost_add(RcSubmit, submit_ns);
    report_slow_vk("submit",submit_start);
    m_in_frame = false;
    if (r != VK_SUCCESS)
    {
        // No transfer was submitted. Force a full refresh on any reuse.
        f.terrain_valid = 0;
        ERRORLOG("Vulkan: vkQueueSubmit failed (%d, last pass '%s')", (int)r, last_pass);
        if (r == VK_ERROR_DEVICE_LOST)
            device_lost = true;
        m_swap_index = UINT32_MAX;
        return;
    }
    f.submitted = true;
    if (!f.after_done.empty() && f.after_done_wait)
    {
        // readbacks: the picture is wanted now (a screenshot), as glReadPixels gave it; the launcher's / main menu's
        // background takes its pictures when this slot's fence is next waited for (BeginFrame)
        WaitFrameDone();
    }
}

void VkCore::WaitFrameDone()
{
    Frame& f = m_frames[m_frame];
    if (!f.submitted)
        return;
    const uint64_t readback_start=vk_now_ns();
    VkResult r = vkWaitForFences(device, 1, &f.fence, VK_TRUE, UINT64_MAX);
    report_slow_vk("readback",readback_start);
    if (r == VK_ERROR_DEVICE_LOST)
    {
        ERRORLOG("Vulkan: device lost (last pass '%s')", last_pass);
        device_lost = true;
        return;
    }
    for (auto& fn : f.after_done) fn();
    f.after_done.clear();
    f.after_done_wait = false;
}

void VkCore::Present()
{
    if (m_swap_index != UINT32_MAX && !device_lost)
    {
        VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &m_swap_done[m_swap_index];
        pi.swapchainCount = 1;
        pi.pSwapchains = &m_swapchain;
        pi.pImageIndices = &m_swap_index;
#ifdef __ANDROID__
        const uint64_t t0 = vk_now_ns();
#endif
        const uint64_t present_start=vk_now_ns();
        VkResult r = vkQueuePresentKHR(queue, &pi);
        const auto elapsed = vk_now_ns() - present_start;
        render_cost_add(RcPresent, elapsed);
        static const bool stages = env_on("KFX_VK_STAGES");
        if (stages)
            SYNCLOG("VkStages %u %llu %llu %llu %llu %d", (unsigned)m_frame,
                (unsigned long long)fence_ns, (unsigned long long)acquire_ns,
                (unsigned long long)submit_ns, (unsigned long long)elapsed, (int)r);
        report_slow_vk("present",present_start);
#ifdef __ANDROID__
        wait_present_ns += vk_now_ns() - t0;
#endif
        if (r == VK_ERROR_OUT_OF_DATE_KHR)
            m_swap_dirty = true;
#ifndef __ANDROID__
        else if (r == VK_SUBOPTIMAL_KHR)
            m_swap_dirty = true;
#else
        else if (r == VK_SUBOPTIMAL_KHR)
            CheckTransformChanged();
#endif
        else if (r == VK_ERROR_DEVICE_LOST)
        {
            ERRORLOG("Vulkan: device lost at present");
            device_lost = true;
        }
        else if (r != VK_SUCCESS && r != VK_ERROR_SURFACE_LOST_KHR && r != VK_SUBOPTIMAL_KHR)
            WARNLOG("Vulkan: vkQueuePresentKHR returned %d", (int)r);
        if (r == VK_ERROR_SURFACE_LOST_KHR)
            m_surface_lost = true;
    }
    m_swap_index = UINT32_MAX;
    m_frame = (m_frame + 1) % kFramesInFlight;
}

// The depth pass reuses an already uploaded, immutable vertex buffer. Dispatch
// between rendering scopes, once at most per slot. Keep the CPU path on failure.
uint32_t VkCore::PrepareDepthDraws(const VkRingSlice& slice, uint32_t vertices, VkBuffer& indirect)
{
    Frame& f = m_frames[m_frame];
    const uint32_t blocks = (vertices + 191u) / 192u;
    const VkDeviceSize bytes = (VkDeviceSize)vertices * 56;
    const VkDeviceSize required = (VkDeviceSize)blocks * sizeof(VkDrawIndirectCommand);
    if (!m_in_frame || !m_gpu_depth || f.indirect_used || !f.terrain_used || !slice.ptr ||
        slice.buffer != f.terrain.buffer || slice.offset || bytes != f.terrain_valid ||
        !vertices || vertices % 3 || blocks > props.limits.maxDrawIndirectCount ||
        blocks > props.limits.maxComputeWorkGroupCount[0] || bytes > props.limits.maxStorageBufferRange ||
        required > props.limits.maxStorageBufferRange)
        return 0;
    if (!m_depth_pipeline)
    {
        m_gpu_depth = false; // A failed setup falls back until device recreation.
        m_depth_set = CreateSetLayout({
            {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}});
        if (!m_depth_set) return 0;
        VkPushConstantRange push = { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(vertices) };
        VkPipelineLayoutCreateInfo lc = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
        lc.setLayoutCount = 1;
        lc.pSetLayouts = &m_depth_set;
        lc.pushConstantRangeCount = 1;
        lc.pPushConstantRanges = &push;
        if (vkCreatePipelineLayout(device, &lc, nullptr, &m_depth_layout) != VK_SUCCESS)
            return 0;
        VkShaderModule module = CreateShaderModule(ek_terrain_spv, sizeof(ek_terrain_spv));
        if (!module) return 0;
        VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
        ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module = module;
        ci.stage.pName = "main";
        ci.layout = m_depth_layout;
        const VkResult result = vkCreateComputePipelines(device, pipeline_cache, 1, &ci, nullptr, &m_depth_pipeline);
        vkDestroyShaderModule(device, module, nullptr);
        if (result != VK_SUCCESS) return 0;
        m_gpu_depth = true;
    }
    if (required > f.indirect.size)
    {
        DestroyBuffer(f.indirect);
        if (!CreateBuffer(f.indirect, (required + 65535) & ~VkDeviceSize(65535),
                          VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, false))
            return 0;
    }
    VkDescriptorSet set = AllocSet(m_depth_set);
    if (!set) return 0;
    VkDescriptorBufferInfo buffers[2] = {{slice.buffer, 0, bytes}, {f.indirect.buffer, 0, required}};
    VkWriteDescriptorSet writes[2] = {};
    for (unsigned i = 0; i < 2; ++i)
    {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set;
        writes[i].dstBinding = i;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[i].descriptorCount = 1;
        writes[i].pBufferInfo = &buffers[i];
    }
    vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);
    vkCmdBindPipeline(Cmd(), VK_PIPELINE_BIND_POINT_COMPUTE, m_depth_pipeline);
    vkCmdBindDescriptorSets(Cmd(), VK_PIPELINE_BIND_POINT_COMPUTE, m_depth_layout, 0, 1, &set, 0, nullptr);
    vkCmdPushConstants(Cmd(), m_depth_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(vertices), &vertices);
    vkCmdDispatch(Cmd(), blocks, 1, 1);
    VkMemoryBarrier ready = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    ready.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    ready.dstAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
    vkCmdPipelineBarrier(Cmd(), VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
                         0, 1, &ready, 0, nullptr, 0, nullptr);
    f.indirect_used = true;
    indirect = f.indirect.buffer;
    return blocks;
}

// First large view only. The slot fence protects both copies. Compare
// final bytes so animation, light changes and reordered draws all invalidate
// the correct ranges. A fresh or grown tail is always uploaded.
VkRingSlice VkCore::UploadResident(Frame& f, const void *src, size_t size)
{
    const auto *input = static_cast<const uint8_t *>(src);
    auto *dst = static_cast<uint8_t *>(f.terrain.mapped);
    const uint64_t start = vk_now_ns();
    VkCommandBuffer cmd = UploadCmd();
    VkBufferCopy ranges[128];
    unsigned count = 0, calls = 0;
    size_t written = 0;
    auto flush = [&]() {
        if (count)
        {
            vkCmdCopyBuffer(cmd, f.terrain.buffer, f.resident.buffer, count, ranges);
            ++calls;
            count = 0;
        }
    };
    constexpr size_t block = 4096;
    for (size_t off = 0; off < size; off += block)
    {
        const size_t n = std::min(block, size - off);
        if (off + n <= f.terrain_valid && !memcmp(input + off, dst + off, n)) continue;
        memcpy(dst + off, input + off, n);
        written += n;
        if (count && ranges[count-1].srcOffset + ranges[count-1].size == off)
            ranges[count-1].size += n;
        else
        {
            if (count == 128) flush();
            ranges[count++] = {off, off, n};
        }
    }
    flush();
    f.terrain_valid = size;
    VkBufferMemoryBarrier b = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER };
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.buffer = f.resident.buffer;
    b.size = size;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, nullptr, 1, &b, 0, nullptr);
    if (f.probe.buffer)
    {
        if (memcmp(input, dst, size)) ERRORLOG("Resident staging DIFFERENT");
        VkBufferCopy copy = {0, 0, size};
        vkCmdCopyBuffer(cmd, f.resident.buffer, f.probe.buffer, 1, &copy);
        b.buffer = f.probe.buffer;
        b.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
            0, 0, nullptr, 1, &b, 0, nullptr);
        const auto *readback = f.probe.mapped;
        f.after_done.push_back([readback, dst, size]() {
            if (memcmp(readback, dst, size)) ERRORLOG("Resident vertices DIFFERENT");
            else SYNCLOG("ResidentCheck %u", (unsigned)size);
        });
    }
    static const bool stages = env_on("KFX_VK_STAGES");
    if (stages)
        SYNCLOG("VkResident %u %u %u %llu", (unsigned)size, (unsigned)written, calls,
            (unsigned long long)(vk_now_ns() - start));
    return {dst, f.resident.buffer, 0};
}

VkRingSlice VkCore::UploadTerrain(const void *src, size_t size)
{
    Frame& f = m_frames[m_frame];
    static const bool reuse = env_on("KFX_VK_DIRTY_TERRAIN");
    static const bool resident = env_on("KFX_VK_RESIDENT");
    const auto temporary = [&]() {
        VkRingSlice slice = RingAlloc(size, 16);
        if (slice.ptr && size)
            memcpy(slice.ptr, src, size);
        return slice;
    };
    // Keep ordinary views in the ring. A second view in the same submission
    // must not overwrite vertices still referenced by the first view.
    if (!m_in_frame || size <= kRingSize || f.terrain_used)
        return temporary();

    // Bound retained address space, particularly on 32-bit builds. Oversized
    // views still use the exact-size temporary path, without keeping a spare.
    constexpr VkDeviceSize step = 2u * 1024u * 1024u;
    constexpr VkDeviceSize limit = 24 * step;
    if (size > f.terrain.size)
    {
        DestroyBuffer(f.probe);
        DestroyBuffer(f.resident);
        DestroyBuffer(f.terrain);
        const VkDeviceSize capacity = (size + step - 1) & ~(step - 1);
        f.terrain_valid = 0;
        // Transfer destination also requests cached coherent host memory in CreateBuffer.
        VkBufferUsageFlags usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        if (m_gpu_depth)
            usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        if (reuse || resident)
            usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (resident)
            usage |= VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if (size > limit || !CreateBuffer(f.terrain, capacity, usage, true))
            return temporary();
        f.terrain_small = 0;
        if (resident && !m_gpu_depth && f.terrain.cached)
        {
            const bool check = env_on("KFX_VK_TERRAIN_CHECK");
            const VkBufferUsageFlags flags = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                VK_BUFFER_USAGE_TRANSFER_DST_BIT | (check ? VK_BUFFER_USAGE_TRANSFER_SRC_BIT : 0);
            if (CreateBuffer(f.resident, capacity, flags, false) && check &&
                !CreateBuffer(f.probe, capacity, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true))
                DestroyBuffer(f.resident);
        }
        if (env_on("KFX_RENDER_POOLLOG"))
            SYNCLOG("Vulkan terrain slot %d reserved %lu bytes", (int)m_frame, (unsigned long)capacity);
    }
    if (size >= f.terrain.size / 2)
        f.terrain_small = 0;
    f.terrain_used = true;
    if (f.resident.buffer)
        return UploadResident(f, src, size);
    // This slot has retired and is exclusive to this view. Never read an uncached
    // mapping or a tail that wasn't written on its last use. No hash collisions.
    auto *dst = static_cast<uint8_t *>(f.terrain.mapped);
    const auto *input = static_cast<const uint8_t *>(src);
    if (reuse && f.terrain.cached && f.terrain_valid)
    {
        constexpr size_t block = 4096;
        size_t written = 0;
        for (size_t off = 0; off < size; off += block)
        {
            const size_t n = std::min(block, size - off);
            if (off + n > f.terrain_valid || memcmp(dst + off, input + off, n) != 0)
            {
                memcpy(dst + off, input + off, n);
                written += n;
            }
        }
        static const bool check = env_on("KFX_VK_TERRAIN_CHECK");
        static const bool log = env_on("KFX_RENDER_POOLLOG");
        if (check && memcmp(dst, src, size) != 0)
        {
            ERRORLOG("Vulkan terrain differs, restoring full slice");
            memcpy(dst, src, size);
        }
        if (log)
            SYNCLOG("Vulkan terrain refreshed %lu of %lu bytes", (unsigned long)written, (unsigned long)size);
    }
    else
        memcpy(dst, src, size);
    f.terrain_valid = size;
    return {dst, f.terrain.buffer, 0};
}

VkRingSlice VkCore::RingAlloc(VkDeviceSize size, VkDeviceSize align)
{
    VkRingSlice s;
    Frame& f = m_frames[m_frame];
    if (align < 4) align = 4;
    const VkDeviceSize ubo_align = props.limits.minUniformBufferOffsetAlignment;
    if (ubo_align > align) align = ubo_align;
    VkDeviceSize off = (f.ring_used + align - 1) & ~(align - 1);
    if (m_in_frame && off + size <= f.ring.size)
    {
        f.ring_used = off + size;
        s.ptr = (uint8_t*)f.ring.mapped + off;
        s.buffer = f.ring.buffer;
        s.offset = off;
        return s;
    }
    // too big for the ring (or outside a frame): a buffer of its own, freed with this frame slot
    VkBufferObj tmp;
    if (!CreateBuffer(tmp, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT
                      | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true))
    {
        ERRORLOG("Vulkan: no memory for a %u byte staging buffer", (unsigned)size);
        return s;
    }
    s.ptr = tmp.mapped;
    s.buffer = tmp.buffer;
    s.offset = 0;
    if (m_in_frame)
        f.temp_buffers.push_back(tmp);
    else
        m_init_temp.push_back(tmp);
    return s;
}

VkDescriptorSet VkCore::AllocSet(VkDescriptorSetLayout layout)
{
    Frame& f = m_frames[m_frame];
    for (;;)
    {
        if (f.desc_pool_cur >= f.desc_pools.size())
        {
            VkDescriptorPoolSize sizes[] = {
                { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8192 },
                { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2048 },
                { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 16 },
            };
            VkDescriptorPoolCreateInfo ci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
            ci.maxSets = 2048;
            ci.poolSizeCount = m_gpu_depth ? 3 : 2;
            ci.pPoolSizes = sizes;
            VkDescriptorPool p = VK_NULL_HANDLE;
            if (vkCreateDescriptorPool(device, &ci, nullptr, &p) != VK_SUCCESS)
                return VK_NULL_HANDLE;
            f.desc_pools.push_back(p);
        }
        VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        ai.descriptorPool = f.desc_pools[f.desc_pool_cur];
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &layout;
        VkDescriptorSet set = VK_NULL_HANDLE;
        VkResult r = vkAllocateDescriptorSets(device, &ai, &set);
        if (r == VK_SUCCESS)
            return set;
        if (r != VK_ERROR_OUT_OF_POOL_MEMORY && r != VK_ERROR_FRAGMENTED_POOL)
            return VK_NULL_HANDLE;
        f.desc_pool_cur++;
    }
}

/******************************************************************************/
/* uploads                                                                    */
/******************************************************************************/

void VkCore::StagingCopy(VkCommandBuffer cmd, std::vector<VkBufferObj>* temps, VkImageObj& img, int32_t x, int32_t y,
                         int32_t layer, int32_t w, int32_t h, const void* data, uint32_t row_pitch_bytes,
                         uint32_t bpp)
{
    (void)temps;
    const VkDeviceSize row = (VkDeviceSize)w * bpp;
    const VkDeviceSize size = row * (VkDeviceSize)h;
    VkRingSlice s = RingAlloc(size, bpp < 4 ? 4 : bpp);
    if (s.ptr == nullptr)
        return;
    const uint8_t* src = (const uint8_t*)data;
    if (row_pitch_bytes == row)
        memcpy(s.ptr, src, (size_t)size);
    else
        for (int32_t r = 0; r < h; r++)
            memcpy((uint8_t*)s.ptr + r * row, src + (size_t)r * row_pitch_bytes, (size_t)row);
    VkBufferImageCopy c = {};
    c.bufferOffset = s.offset;
    c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.imageSubresource.baseArrayLayer = (uint32_t)layer;
    c.imageSubresource.layerCount = 1;
    c.imageOffset = { x, y, 0 };
    c.imageExtent = { (uint32_t)w, (uint32_t)h, 1 };
    vkCmdCopyBufferToImage(cmd, s.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
}

// Both images rest in shader-read layout. Record this on the upload
// command buffer after the new array's clear and before any frame patches.
// A copy recorded on the draw buffer would overwrite those patches.
bool VkCore::CopySampledLayers(VkImageObj& src, VkImageObj& dst, int side, int layers)
{
    if (!m_in_frame || !src.image || !dst.image || src.image == dst.image ||
        src.format != VK_FORMAT_R8G8_UNORM || dst.format != src.format ||
        side <= 0 || side > src.width || side > src.height || side > dst.width || side > dst.height ||
        layers <= 0 || layers != src.layers || layers >= dst.layers)
        return false;
    const VkImageLayout rest = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkCommandBuffer cmd = UploadCmd();
    VkCore_ImageBarrier(cmd, src, rest, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    VkCore_ImageBarrier(cmd, dst, rest, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_WRITE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageCopy region = {};
    region.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, (uint32_t)layers };
    region.dstSubresource = region.srcSubresource;
    region.extent = { (uint32_t)side, (uint32_t)side, 1 };
    vkCmdCopyImage(cmd, src.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   dst.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    barrier_auto(cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rest);
    VkCore_ImageBarrier(cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, rest,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT);
    return true;
}

void VkCore::InitSampledImage(VkImageObj& img)
{
    VkCommandBuffer cmd = UploadCmd();
    barrier_auto(cmd, img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkClearColorValue zero = {};
    VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, (uint32_t)img.layers };
    vkCmdClearColorImage(cmd, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
    barrier_auto(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    img.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

void VkCore::UploadImage(VkImageObj& img, int32_t x, int32_t y, int32_t layer, int32_t w, int32_t h,
                         const void* data, uint32_t row_pitch_bytes, uint32_t bpp)
{
    if (img.image == VK_NULL_HANDLE || w <= 0 || h <= 0 || data == nullptr)
        return;
    VkCommandBuffer cmd = UploadCmd();
    // a texture rests in SHADER_READ_ONLY_OPTIMAL between command buffers (InitSampledImage made sure)
    barrier_auto(cmd, img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    StagingCopy(cmd, nullptr, img, x, y, layer, w, h, data, row_pitch_bytes, bpp);
    barrier_auto(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

void VkCore::UploadImageInline(VkImageObj& img, int32_t x, int32_t y, int32_t layer, int32_t w, int32_t h,
                               const void* data, uint32_t row_pitch_bytes, uint32_t bpp)
{
    if (!m_in_frame)
    {
        UploadImage(img, x, y, layer, w, h, data, row_pitch_bytes, bpp);
        return;
    }
    if (img.image == VK_NULL_HANDLE || w <= 0 || h <= 0 || data == nullptr)
        return;
    SuspendPass();
    VkCommandBuffer cmd = Cmd();
    barrier_auto(cmd, img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    StagingCopy(cmd, nullptr, img, x, y, layer, w, h, data, row_pitch_bytes, bpp);
    barrier_auto(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    ResumePass();
}

void VkCore::CopyImage(VkImageObj& src, VkImageObj& dst, int32_t w, int32_t h)
{
    if (!m_in_frame || src.image == VK_NULL_HANDLE || dst.image == VK_NULL_HANDLE || w <= 0 || h <= 0)
        return;
    EndPass();
    const VkImageLayout dst_rest = (dst.layout == VK_IMAGE_LAYOUT_UNDEFINED) ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : dst.layout;
    Transition(src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    Transition(dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy c = {};
    c.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    c.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    c.extent = { (uint32_t)std::min(w, std::min(src.width, dst.width)), (uint32_t)std::min(h, std::min(src.height, dst.height)), 1 };
    vkCmdCopyImage(Cmd(), src.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    // a texture goes back to resting in SHADER_READ_ONLY_OPTIMAL; a render target to what it was
    Transition(dst, dst_rest == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : dst_rest);
}

void VkCore::Transition(VkImageObj& img, VkImageLayout to)
{
    if (img.image == VK_NULL_HANDLE || img.layout == to)
        return;
    if (InPass() && (&img == m_pass_color || &img == m_pass_depth))
        EndPass();
    else if (InPass())
        SuspendPass();
    barrier_auto(Cmd(), img, img.layout, to);
    img.layout = to;
    if (m_suspended)
        ResumePass();
}

/******************************************************************************/
/* passes                                                                     */
/******************************************************************************/

void VkCore::BeginPass(VkImageObj* color, VkImageObj* depth, const float* clear_rgba, bool clear_depth)
{
    EndPass();
    m_suspended = false;
    if (color == nullptr || color->image == VK_NULL_HANDLE)
        return;
    VkCommandBuffer cmd = Cmd();
    if (color->layout != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
    {
        barrier_auto(cmd, *color, color->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        color->layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    if (depth != nullptr && depth->image != VK_NULL_HANDLE && depth->layout != VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL)
    {
        barrier_auto(cmd, *depth, depth->layout, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        depth->layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    }
    VkRenderingAttachmentInfoKHR ca = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR };
    ca.imageView = color->view;
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = clear_rgba ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    if (clear_rgba)
        memcpy(ca.clearValue.color.float32, clear_rgba, sizeof(float) * 4);
    VkRenderingAttachmentInfoKHR da = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR };
    const bool has_depth = depth != nullptr && depth->image != VK_NULL_HANDLE;
    if (has_depth)
    {
        da.imageView = depth->view;
        da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        da.loadOp = clear_depth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        da.clearValue.depthStencil.depth = 1.0f;
        da.clearValue.depthStencil.stencil = 0;
    }
    VkRenderingInfoKHR ri = { VK_STRUCTURE_TYPE_RENDERING_INFO_KHR };
    ri.renderArea.extent = { (uint32_t)color->width, (uint32_t)color->height };
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &ca;
    if (has_depth)
    {
        ri.pDepthAttachment = &da;
        if (depth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT)
            ri.pStencilAttachment = &da;
    }
    kfx_vkCmdBeginRendering(cmd, &ri);
    m_pass_color = color;
    m_pass_depth = has_depth ? depth : nullptr;
    m_bound_color = m_pass_color;
    m_bound_depth = m_pass_depth;
    bind_serial++;
    ApplyDynamic();
}

bool VkCore::EnsurePass()
{
    if (m_pass_color != nullptr)
        return true;
    if (!m_in_frame || m_bound_color == nullptr || m_bound_color->image == VK_NULL_HANDLE)
        return false;
    BeginPass(m_bound_color, m_bound_depth, nullptr, false);
    return m_pass_color != nullptr;
}

void VkCore::ApplyDynamic()
{
    if (m_pass_color == nullptr)
        return;
    VkCommandBuffer cmd = Cmd();
    vkCmdSetViewport(cmd, 0, 1, &m_viewport);
    VkRect2D r;
    if (m_scissor_on)
    {
        int32_t x = m_scissor.offset.x, y = m_scissor.offset.y;
        int32_t w = (int32_t)m_scissor.extent.width, h = (int32_t)m_scissor.extent.height;
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > m_pass_color->width) w = m_pass_color->width - x;
        if (y + h > m_pass_color->height) h = m_pass_color->height - y;
        if (w < 0) w = 0;
        if (h < 0) h = 0;
        r = { { x, y }, { (uint32_t)w, (uint32_t)h } };
    }
    else
        r = { { 0, 0 }, { (uint32_t)m_pass_color->width, (uint32_t)m_pass_color->height } };
    vkCmdSetScissor(cmd, 0, 1, &r);
}

static VkClearRect clear_rect(const VkImageObj* color, bool scissor_on, const VkRect2D& sc)
{
    VkClearRect cr = {};
    cr.layerCount = 1;
    cr.rect = { { 0, 0 }, { (uint32_t)color->width, (uint32_t)color->height } };
    if (scissor_on)
    {
        int32_t x = sc.offset.x, y = sc.offset.y, w = (int32_t)sc.extent.width, hh = (int32_t)sc.extent.height;
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { hh += y; y = 0; }
        if (x + w > color->width) w = color->width - x;
        if (y + hh > color->height) hh = color->height - y;
        cr.rect = { { x, y }, { (uint32_t)(w > 0 ? w : 0), (uint32_t)(hh > 0 ? hh : 0) } };
    }
    return cr;
}

void VkCore::ClearColor(const float* rgba)
{
    if (!EnsurePass())
        return;
    VkClearAttachment a = {};
    a.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    a.colorAttachment = 0;
    memcpy(a.clearValue.color.float32, rgba, sizeof(float) * 4);
    VkClearRect cr = clear_rect(m_pass_color, m_scissor_on, m_scissor);
    if (cr.rect.extent.width == 0 || cr.rect.extent.height == 0)
        return;
    vkCmdClearAttachments(Cmd(), 1, &a, 1, &cr);
}

void VkCore::ClearDepthStencil(float depth, uint32_t stencil)
{
    if (!EnsurePass() || m_pass_depth == nullptr)
        return;
    VkClearAttachment a = {};
    a.aspectMask = m_pass_depth->aspect;
    a.clearValue.depthStencil.depth = depth;
    a.clearValue.depthStencil.stencil = stencil;
    VkClearRect cr = clear_rect(m_pass_color, m_scissor_on, m_scissor);
    if (cr.rect.extent.width == 0 || cr.rect.extent.height == 0)
        return;
    vkCmdClearAttachments(Cmd(), 1, &a, 1, &cr);
}

bool VkCore::BindVertices(const void* data, size_t bytes, uint32_t binding)
{
    if (bytes == 0 || data == nullptr)
        return false;
    VkRingSlice s = RingAlloc(bytes, 16);
    if (s.ptr == nullptr)
        return false;
    memcpy(s.ptr, data, bytes);
    vkCmdBindVertexBuffers(Cmd(), binding, 1, &s.buffer, &s.offset);
    return true;
}

void VkCore::EndPass()
{
    if (m_pass_color == nullptr)
        return;
    kfx_vkCmdEndRendering(Cmd());
    m_pass_color = nullptr;
    m_pass_depth = nullptr;
}

void VkCore::SuspendPass()
{
    if (m_pass_color == nullptr)
        return;
    m_suspended_color = m_pass_color;
    m_suspended_depth = m_pass_depth;
    m_suspended = true;
    EndPass();
}

void VkCore::ResumePass()
{
    if (!m_suspended)
        return;
    m_suspended = false;
    BeginPass(m_suspended_color, m_suspended_depth, nullptr, false);
}

void VkCore::SetViewport(float x, float y, float w, float h)
{
    // OpenGL window coordinates, unchanged (see the file header)
    m_viewport = { x, y, w, h, 0.0f, 1.0f };
    ApplyDynamic();
}

void VkCore::SetScissorEnabled(bool on)
{
    m_scissor_on = on;
    ApplyDynamic();
}

void VkCore::SetScissor(int32_t x, int32_t y, int32_t w, int32_t h)
{
    m_scissor = { { x, y }, { (uint32_t)(w > 0 ? w : 0), (uint32_t)(h > 0 ? h : 0) } };
    ApplyDynamic();
}

/******************************************************************************/
/* swapchain                                                                  */
/******************************************************************************/

void VkCore::DestroySwapViews()
{
    for (VkImageView v : m_swap_views)
        if (v != VK_NULL_HANDLE)
            vkDestroyImageView(device, v, nullptr);
    m_swap_views.clear();
}

void VkCore::DestroyRotatePipeline()
{
    if (device == VK_NULL_HANDLE)
        return;
    if (m_rot_pipe != VK_NULL_HANDLE) vkDestroyPipeline(device, m_rot_pipe, nullptr);
    if (m_rot_layout != VK_NULL_HANDLE) vkDestroyPipelineLayout(device, m_rot_layout, nullptr);
    if (m_rot_set_layout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(device, m_rot_set_layout, nullptr);
    m_rot_pipe = VK_NULL_HANDLE;
    m_rot_layout = VK_NULL_HANDLE;
    m_rot_set_layout = VK_NULL_HANDLE;
    m_rot_format = VK_FORMAT_UNDEFINED;
}

void VkCore::DestroySwapchain()
{
    if (device == VK_NULL_HANDLE)
        return;
    DestroySwapViews();
    for (VkSemaphore s : m_swap_done)
        vkDestroySemaphore(device, s, nullptr);
    m_swap_done.clear();
    m_swap_images.clear();
    if (m_swapchain != VK_NULL_HANDLE)
        vkDestroySwapchainKHR(device, m_swapchain, nullptr);
    m_swapchain = VK_NULL_HANDLE;
}

bool VkCore::RecreateSurface(void* native_window)
{
    vkDeviceWaitIdle(device);
    DestroySwapchain();
    if (m_surface != VK_NULL_HANDLE)
        vkDestroySurfaceKHR(instance, m_surface, nullptr);
    m_surface = VK_NULL_HANDLE;
    if (m_window == nullptr || !SDL_Vulkan_CreateSurface(m_window, instance, nullptr, &m_surface))
    {
        WARNLOG("Vulkan: the window's surface could not be made again: %s", SDL_GetError());
        m_surface = VK_NULL_HANDLE;
        return false;
    }
    VkBool32 supported = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(phys, queue_family, m_surface, &supported);
    m_native_window = native_window;
    m_surface_lost = false;
    m_swap_dirty = true;
    SYNCLOG("Vulkan: the window's surface was made again (presentation %s)", supported ? "supported" : "NOT supported");
    return supported == VK_TRUE;
}

bool VkCore::CreateSwapchain(int32_t w, int32_t h, bool vsync)
{
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys, m_surface, &caps) != VK_SUCCESS)
        return false;
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFFu)
    {
        extent.width = (uint32_t)std::max<int32_t>(1, w);
        extent.height = (uint32_t)std::max<int32_t>(1, h);
        extent.width = std::min(std::max(extent.width, caps.minImageExtent.width), caps.maxImageExtent.width);
        extent.height = std::min(std::max(extent.height, caps.minImageExtent.height), caps.maxImageExtent.height);
    }
#ifdef __ANDROID__
    // the extent in the window's orientation (Android may give it in the panel's)
    if (extent.width != 0xFFFFFFFFu && ((extent.width > extent.height) != (w > h)))
        std::swap(extent.width, extent.height);
#endif
    VkSurfaceTransformFlagBitsKHR transform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
                                            ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
    VkExtent2D image_extent = extent;
    bool draw_rotated = false;
#ifdef __ANDROID__
    // Pre-rotation (2026-11-24: a phone showed Vulkan at 36 FPS where OpenGL ES ran at 120): the images get the
    // panel's own orientation and the frame is drawn into them turned (DrawRotated), so the compositor shows them as
    // they are instead of turning every frame itself, which some phones do with the GPU, at a cost.
    if (allow_prerotate
        && (caps.currentTransform == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR || caps.currentTransform == VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR
         || caps.currentTransform == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR)
        && (caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT))
    {
        transform = caps.currentTransform;
        draw_rotated = true;
        if (transform != VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR)
            std::swap(image_extent.width, image_extent.height);
    }
#endif
    if (extent.width == 0 || extent.height == 0)
        return false; // minimised
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
    {
        ERRORLOG("Vulkan: the swapchain cannot be a copy destination");
        return false;
    }

    uint32_t fc = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(phys, m_surface, &fc, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(fc);
    vkGetPhysicalDeviceSurfaceFormatsKHR(phys, m_surface, &fc, formats.data());
    // the same 8-bit SDR picture OpenGL shows: UNORM, sRGB colour space, no conversion
    VkSurfaceFormatKHR chosen = formats.empty() ? VkSurfaceFormatKHR{ VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR } : formats[0];
    for (const VkSurfaceFormatKHR& f : formats)
        if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM)
            && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        { chosen = f; break; }

    uint32_t pc = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(phys, m_surface, &pc, nullptr);
    std::vector<VkPresentModeKHR> modes(pc);
    vkGetPhysicalDeviceSurfacePresentModesKHR(phys, m_surface, &pc, modes.data());
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (!vsync)
    {
        if (env_on("KFX_VK_PRESENT_NOW") &&
            std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_IMMEDIATE_KHR) != modes.end())
            mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
        else if (std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_MAILBOX_KHR) != modes.end())
            mode = VK_PRESENT_MODE_MAILBOX_KHR;
        else if (std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_IMMEDIATE_KHR) != modes.end())
            mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    }
    uint32_t count = std::max(caps.minImageCount + 1, 3u);
#ifdef __ANDROID__
    // paced by vsync: no spare image beyond what the screen needs, so a frame made early waits for the screen
    if (vsync_pacing && mode == VK_PRESENT_MODE_FIFO_KHR)
        count = std::max(caps.minImageCount, 2u);
#endif
    if (caps.maxImageCount > 0 && count > caps.maxImageCount)
        count = caps.maxImageCount;

    VkSwapchainCreateInfoKHR sci = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    sci.surface = m_surface;
    sci.minImageCount = count;
    sci.imageFormat = chosen.format;
    sci.imageColorSpace = chosen.colorSpace;
    sci.imageExtent = image_extent;
    sci.imageArrayLayers = 1;
    sci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | (draw_rotated ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0);
    sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    sci.preTransform = transform;
    sci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                       ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : (VkCompositeAlphaFlagBitsKHR)(caps.supportedCompositeAlpha & -(int)caps.supportedCompositeAlpha);
    sci.presentMode = mode;
    sci.clipped = VK_TRUE;
    sci.oldSwapchain = m_swapchain;
    VkSwapchainKHR sc = VK_NULL_HANDLE;
    VkResult r = vkCreateSwapchainKHR(device, &sci, nullptr, &sc);
    if (m_swapchain != VK_NULL_HANDLE)
    {
        DestroySwapViews();
        for (VkSemaphore s : m_swap_done) vkDestroySemaphore(device, s, nullptr);
        m_swap_done.clear();
        vkDestroySwapchainKHR(device, m_swapchain, nullptr);
        m_swapchain = VK_NULL_HANDLE;
    }
    if (r != VK_SUCCESS)
    {
        ERRORLOG("Vulkan: vkCreateSwapchainKHR %ux%u failed (%d)", extent.width, extent.height, (int)r);
        return false;
    }
    m_swapchain = sc;
    uint32_t ic = 0;
    vkGetSwapchainImagesKHR(device, m_swapchain, &ic, nullptr);
    if (env_on("KFX_VK_STAGES"))
        SYNCLOG("VkChain %d %u %u %u", (int)mode, ic, extent.width, extent.height);
    m_swap_images.resize(ic);
    vkGetSwapchainImagesKHR(device, m_swapchain, &ic, m_swap_images.data());
    m_swap_done.resize(ic);
    for (uint32_t i = 0; i < ic; i++)
    {
        VkSemaphoreCreateInfo sei = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        vkCreateSemaphore(device, &sei, nullptr, &m_swap_done[i]);
    }
    if (draw_rotated)
    {
        m_swap_views.resize(ic, VK_NULL_HANDLE);
        for (uint32_t i = 0; i < ic; i++)
        {
            VkImageViewCreateInfo vci = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
            vci.image = m_swap_images[i];
            vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vci.format = chosen.format;
            vci.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
            if (vkCreateImageView(device, &vci, nullptr, &m_swap_views[i]) != VK_SUCCESS)
                m_swap_views[i] = VK_NULL_HANDLE; // (that image is shown unturned: BlitToSwapchain's copy)
        }
    }
    m_swap_format = chosen.format;
    m_swap_extent = extent;
    m_swap_image_extent = image_extent;
    m_swap_transform = draw_rotated ? transform : VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    m_swap_seen_transform = caps.currentTransform;
    m_swap_vsync = vsync;
    m_swap_dirty = false;
    const int turns = !draw_rotated ? 0 : transform == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR ? 1
                    : transform == VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR ? 2 : 3;
    swap_rotation = turns;
    swapchain_serial++;
    SYNCLOG("Vulkan: swapchain %ux%u, %u images (least %u), format %d, present mode %d, surface transform %d, %s (images %ux%u)",
            extent.width, extent.height, ic, caps.minImageCount, (int)chosen.format, (int)mode, (int)caps.currentTransform,
            draw_rotated ? (turns == 1 ? "pre-rotated 90" : turns == 2 ? "pre-rotated 180" : "pre-rotated 270") : "not pre-rotated",
            image_extent.width, image_extent.height);
    return true;
}

bool VkCore::BlitToSwapchain(VkImageObj& src, int32_t px, int32_t py, int32_t pw, int32_t ph,
                             int32_t drawable_w, int32_t drawable_h, bool vsync)
{
#ifdef __ANDROID__
    if (m_window != nullptr && m_in_frame)
    {
        void* nw = SDL_GetPointerProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr);
        if (nw == nullptr)
            return false; // in the background: nothing to show the frame on
        if (nw != m_native_window || m_surface_lost || m_surface == VK_NULL_HANDLE)
        {
            if (!RecreateSurface(nw))
                return false;
        }
    }
#endif
    if (m_surface == VK_NULL_HANDLE || m_surface_lost || !m_in_frame || drawable_w <= 0 || drawable_h <= 0 || pw <= 0 || ph <= 0)
        return false;
    if (m_swapchain == VK_NULL_HANDLE || m_swap_dirty || vsync != m_swap_vsync
        || m_swap_extent.width != (uint32_t)drawable_w || m_swap_extent.height != (uint32_t)drawable_h)
    {
        vkDeviceWaitIdle(device);
        if (!CreateSwapchain(drawable_w, drawable_h, vsync))
            return false;
    }
    Frame& f = m_frames[m_frame];
    uint32_t index = 0;
#ifdef __ANDROID__
    const uint64_t t0 = vk_now_ns();
#endif
    const uint64_t acquire_start=vk_now_ns();
    VkResult r = vkAcquireNextImageKHR(device, m_swapchain, 1000000000ull, f.acquired, VK_NULL_HANDLE, &index);
    acquire_ns = vk_now_ns() - acquire_start;
    render_cost_add(RcAcquire, acquire_ns);
    report_slow_vk("acquire",acquire_start);
#ifdef __ANDROID__
    {
        const uint64_t d = vk_now_ns() - t0;
        wait_acquire_ns += d;
        wait_total_ns += d;
    }
#endif
    if (r == VK_ERROR_OUT_OF_DATE_KHR)
    {
        vkDeviceWaitIdle(device);
        if (!CreateSwapchain(drawable_w, drawable_h, vsync))
            return false;
        const uint64_t retry_start=vk_now_ns();
        r = vkAcquireNextImageKHR(device, m_swapchain, 1000000000ull, f.acquired, VK_NULL_HANDLE, &index);
        const auto retry_ns = vk_now_ns() - retry_start;
        acquire_ns += retry_ns;
        render_cost_add(RcAcquire, retry_ns);
        report_slow_vk("retry",retry_start);
    }
    if (r == VK_SUBOPTIMAL_KHR)
    {
#ifndef __ANDROID__
        m_swap_dirty = true;
#else
        // (Android also says suboptimal for every frame not pre-rotated: only a turned phone makes a new swapchain)
        CheckTransformChanged();
#endif
    }
    else if (r != VK_SUCCESS)
    {
        if (r == VK_ERROR_SURFACE_LOST_KHR) m_surface_lost = true;
        if (r == VK_ERROR_DEVICE_LOST) device_lost = true;
        if (r != VK_TIMEOUT && r != VK_NOT_READY)
            WARNLOG("Vulkan: vkAcquireNextImageKHR returned %d", (int)r);
        return false;
    }
    m_swap_index = index;

    EndPass();
    VkCommandBuffer cmd = Cmd();
#ifdef __ANDROID__
    if (m_swap_transform != VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
        && DrawRotated(cmd, src, index, px, py, pw, ph, drawable_w, drawable_h))
        return true;
#endif
    last_pass = "present blit";
    VkImageObj dst;
    dst.image = m_swap_images[index];
    dst.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    dst.layers = 1;
    barrier_auto(cmd, dst, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    if (src.layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
    {
        barrier_auto(cmd, src, src.layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        src.layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    }
    VkClearColorValue black = {};
    black.float32[3] = 1.0f;
    VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    vkCmdClearColorImage(cmd, dst.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
    // the present rect is in drawable pixels, top-left origin; the swapchain may differ in size (scale it)
    const float sx = (float)m_swap_extent.width / (float)drawable_w;
    const float sy = (float)m_swap_extent.height / (float)drawable_h;
    VkImageBlit b = {};
    b.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    b.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    // the screen image holds the picture bottom row first (OpenGL's order): read it upside down
    b.srcOffsets[0] = { 0, src.height, 0 };
    b.srcOffsets[1] = { src.width, 0, 1 };
    int32_t x0 = (int32_t)(px * sx), y0 = (int32_t)(py * sy);
    int32_t x1 = (int32_t)((px + pw) * sx), y1 = (int32_t)((py + ph) * sy);
    x0 = std::max<int32_t>(0, x0); y0 = std::max<int32_t>(0, y0);
    x1 = std::min<int32_t>((int32_t)m_swap_image_extent.width, x1); y1 = std::min<int32_t>((int32_t)m_swap_image_extent.height, y1);
    if (x1 > x0 && y1 > y0)
    {
        b.dstOffsets[0] = { x0, y0, 0 };
        b.dstOffsets[1] = { x1, y1, 1 };
        vkCmdBlitImage(cmd, src.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst.image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_NEAREST);
    }
    barrier_auto(cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    return true;
}

/** Android pre-rotation: draws src (bottom row first) into the acquired image turned to the panel, black round the
 *  present rect. False (nothing recorded) if it cannot: the caller then copies it unturned. */
bool VkCore::DrawRotated(VkCommandBuffer cmd, VkImageObj& src, uint32_t index, int32_t px, int32_t py, int32_t pw, int32_t ph,
                         int32_t drawable_w, int32_t drawable_h)
{
    if (index >= m_swap_views.size() || m_swap_views[index] == VK_NULL_HANDLE || src.view == VK_NULL_HANDLE)
        return false;
    if (m_rot_format != m_swap_format)
    {
        m_rot_format = m_swap_format; // tried once per format
        if (m_rot_set_layout == VK_NULL_HANDLE)
        {
            VkDescriptorSetLayoutBinding b = {};
            b.binding = 0;
            b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            b.descriptorCount = 1;
            b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
            m_rot_set_layout = CreateSetLayout({ b });
        }
        if (m_rot_layout == VK_NULL_HANDLE && m_rot_set_layout != VK_NULL_HANDLE)
        {
            VkPushConstantRange pr = { VK_SHADER_STAGE_VERTEX_BIT, 0, 5 * sizeof(float) };
            VkPipelineLayoutCreateInfo lci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
            lci.setLayoutCount = 1;
            lci.pSetLayouts = &m_rot_set_layout;
            lci.pushConstantRangeCount = 1;
            lci.pPushConstantRanges = &pr;
            if (vkCreatePipelineLayout(device, &lci, nullptr, &m_rot_layout) != VK_SUCCESS)
                m_rot_layout = VK_NULL_HANDLE;
        }
        if (m_rot_pipe != VK_NULL_HANDLE)
        {
            VkDevice dev = device;
            VkPipeline old = m_rot_pipe;
            Defer([dev, old]() { vkDestroyPipeline(dev, old, nullptr); });
            m_rot_pipe = VK_NULL_HANDLE;
        }
        if (m_rot_layout != VK_NULL_HANDLE)
        {
            VkPipelineDesc d;
            d.vs_code = kfx_vk_prerotate_vs; d.vs_size = sizeof(kfx_vk_prerotate_vs);
            d.fs_code = kfx_vk_prerotate_fs; d.fs_size = sizeof(kfx_vk_prerotate_fs);
            d.layout = m_rot_layout;
            d.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
            d.color_format = m_swap_format;
            d.has_depth = false;
            d.debug_name = "present pre-rotated";
            m_rot_pipe = CreatePipeline(d);
        }
        if (m_rot_pipe == VK_NULL_HANDLE)
            ERRORLOG("Vulkan: no pre-rotation pipeline for format %d: frames are shown unturned", (int)m_swap_format);
    }
    if (m_rot_pipe == VK_NULL_HANDLE || drawable_w <= 0 || drawable_h <= 0)
        return false;
    VkDescriptorSet set = AllocSet(m_rot_set_layout);
    if (set == VK_NULL_HANDLE)
        return false;
    VkDescriptorImageInfo ii = { GetSampler(false, false), src.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet wr = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    wr.dstSet = set;
    wr.dstBinding = 0;
    wr.descriptorCount = 1;
    wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    wr.pImageInfo = &ii;
    vkUpdateDescriptorSets(device, 1, &wr, 0, nullptr);

    last_pass = "present pre-rotated";
    if (src.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
    {
        barrier_auto(cmd, src, src.layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        src.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    VkImageObj dst;
    dst.image = m_swap_images[index];
    dst.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    dst.layers = 1;
    // (the acquire semaphore is waited at the colour output stage: the layout change waits for it there)
    VkCore_ImageBarrier(cmd, dst, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
                        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    VkRenderingAttachmentInfoKHR ca = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR };
    ca.imageView = m_swap_views[index];
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    ca.clearValue.color.float32[3] = 1.0f;
    VkRenderingInfoKHR ri = { VK_STRUCTURE_TYPE_RENDERING_INFO_KHR };
    ri.renderArea.extent = m_swap_image_extent;
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &ca;
    kfx_vkCmdBeginRendering(cmd, &ri);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_rot_pipe);
    const VkViewport vp = { 0.0f, 0.0f, (float)m_swap_image_extent.width, (float)m_swap_image_extent.height, 0.0f, 1.0f };
    vkCmdSetViewport(cmd, 0, 1, &vp);
    const VkRect2D sc = { { 0, 0 }, m_swap_image_extent };
    vkCmdSetScissor(cmd, 0, 1, &sc);
    vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, 0);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_rot_layout, 0, 1, &set, 0, nullptr);
    struct { float rect[4]; int32_t rot; } pc;
    // the present rect (drawable pixels, top-left origin) in the window's clip space
    pc.rect[0] = 2.0f * (float)px / (float)drawable_w - 1.0f;
    pc.rect[1] = 2.0f * (float)py / (float)drawable_h - 1.0f;
    pc.rect[2] = 2.0f * (float)(px + pw) / (float)drawable_w - 1.0f;
    pc.rect[3] = 2.0f * (float)(py + ph) / (float)drawable_h - 1.0f;
    pc.rot = m_swap_transform == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR ? 1
           : m_swap_transform == VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR ? 2 : 3;
    static_assert(sizeof(pc) == 5 * sizeof(float), "push constants as the shader has them");
    vkCmdPushConstants(cmd, m_rot_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);
    vkCmdDraw(cmd, 4, 1, 0, 0);
    kfx_vkCmdEndRendering(cmd);
    barrier_auto(cmd, dst, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    bind_serial++;
    return true;
}

/** Android: a suboptimal answer means a new swapchain only when the phone was turned since the last one was made. */
void VkCore::CheckTransformChanged()
{
    VkSurfaceCapabilitiesKHR c;
    if (m_surface != VK_NULL_HANDLE && vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys, m_surface, &c) == VK_SUCCESS
        && c.currentTransform != m_swap_seen_transform)
        m_swap_dirty = true;
}

/******************************************************************************/
/* readback                                                                   */
/******************************************************************************/

void VkCore::Readback(VkImageObj& img, std::function<void(const uint8_t* rgba, int w, int h)> fn, bool wait)
{
    if (!m_in_frame || img.image == VK_NULL_HANDLE)
        return;
    EndPass();
    VkCommandBuffer cmd = Cmd();
    if (img.layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
    {
        barrier_auto(cmd, img, img.layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        img.layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    }
    const VkDeviceSize size = (VkDeviceSize)img.width * img.height * 4;
    Frame& f = m_frames[m_frame];
    // Endless (2026-12-08): the picture goes to a buffer in video memory first, then to the host buffer in one block.
    // Copied straight from the image to host memory it took ~17 ms for 1706x960 on an Arc B580 (~0.4 GB/s); this way
    // ~1 ms. (The main menu's live background is such a read-back every frame: it was held to ~40 pictures a second
    // and its GPU time slowed the menu.)
    VkBufferObj buf, mid;
    bool kept = false;
    if (!wait && !f.rb_used)
    {
        // the slot's own pair (its last use ended with the fence BeginFrame waited for); made again for a new size
        if ((f.rb_host.buffer == VK_NULL_HANDLE) || (f.rb_host.size != size) || (f.rb_dev.buffer == VK_NULL_HANDLE))
        {
            DestroyBuffer(f.rb_host);
            DestroyBuffer(f.rb_dev);
            if (!CreateBuffer(f.rb_host, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true)
                || !CreateBuffer(f.rb_dev, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, false))
            {
                DestroyBuffer(f.rb_host);
                DestroyBuffer(f.rb_dev);
            }
        }
        if ((f.rb_host.buffer != VK_NULL_HANDLE) && (f.rb_dev.buffer != VK_NULL_HANDLE))
        {
            buf = f.rb_host;
            mid = f.rb_dev;
            kept = true;
            f.rb_used = true;
        }
    }
    if (!kept)
    {
        if (!CreateBuffer(buf, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true))
        {
            ERRORLOG("Vulkan: no memory for a %dx%d readback", img.width, img.height);
            return;
        }
        f.temp_buffers.push_back(buf);
        // (no video memory to spare: the straight copy, slow but right)
        if (CreateBuffer(mid, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, false))
            f.temp_buffers.push_back(mid);
    }
    VkBufferImageCopy c = {};
    c.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    c.imageExtent = { (uint32_t)img.width, (uint32_t)img.height, 1 };
    if (mid.buffer != VK_NULL_HANDLE)
    {
        vkCmdCopyImageToBuffer(cmd, img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, mid.buffer, 1, &c);
        VkBufferMemoryBarrier mb = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER };
        mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        mb.srcQueueFamilyIndex = mb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        mb.buffer = mid.buffer;
        mb.size = VK_WHOLE_SIZE;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 1, &mb, 0, nullptr);
        VkBufferCopy bc = {};
        bc.size = size;
        vkCmdCopyBuffer(cmd, mid.buffer, buf.buffer, 1, &bc);
    }
    else
        vkCmdCopyImageToBuffer(cmd, img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf.buffer, 1, &c);
    VkBufferMemoryBarrier bb = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER };
    bb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    bb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    bb.srcQueueFamilyIndex = bb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    bb.buffer = buf.buffer;
    bb.size = VK_WHOLE_SIZE;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &bb, 0, nullptr);
    const int w = img.width, h = img.height;
    VkDevice dev = device;
    VkDeviceMemory mem = buf.memory;
    void* mapped = buf.mapped;
    if (wait)
        f.after_done_wait = true;
    f.after_done.push_back([dev, mem, mapped, w, h, fn]() {
        VkMappedMemoryRange mr = { VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE };
        mr.memory = mem;
        mr.size = VK_WHOLE_SIZE;
        vkInvalidateMappedMemoryRanges(dev, 1, &mr);
        fn((const uint8_t*)mapped, w, h);
    });
}

/******************************************************************************/
// Endless Keeper (2026-12-03): the video memory report

bool VkCore::QueryDeviceLocalBudget(uint64_t& usage, uint64_t& budget) const
{
    usage = budget = 0;
    PFN_vkGetPhysicalDeviceMemoryProperties2 gpmp2 = vkGetPhysicalDeviceMemoryProperties2
        ? vkGetPhysicalDeviceMemoryProperties2 : vkGetPhysicalDeviceMemoryProperties2KHR;
    if (!memory_budget_ext || (gpmp2 == nullptr) || (phys == VK_NULL_HANDLE))
        return false;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT mb = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
    VkPhysicalDeviceMemoryProperties2 mp2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2 };
    mp2.pNext = &mb;
    gpmp2(phys, &mp2);
    for (uint32_t i = 0; i < mp2.memoryProperties.memoryHeapCount; i++)
        if (mp2.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
        {
            usage += mb.heapUsage[i];
            budget += mb.heapBudget[i];
        }
    return budget > 0;
}
