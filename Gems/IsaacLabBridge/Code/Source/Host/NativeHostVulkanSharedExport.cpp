/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <Host/NativeHostSharedExportState.h>
#include <Host/NativeHostOffscreenViewState.h>

#if defined(AZ_PLATFORM_WINDOWS)
#define VK_USE_PLATFORM_WIN32_KHR 1
#include <glad/vulkan.h>
#endif

#include <Atom/RHI.Reflect/Format.h>
#include <Atom/RHI.Reflect/Vulkan/VulkanBus.h>
#include <Atom/RHI/Factory.h>
#include <Atom/RHI/FrameGraphCompileContext.h>
#include <Atom/RHI/FrameGraphExecuteContext.h>
#include <Atom/RHI/FrameGraphInterface.h>
#include <Atom/RHI/Scope.h>
#include <Atom/RHI/FrameAttachment.h>
#include <Atom/RHI/RHISystemInterface.h>
#include <Atom/RPI.Public/Image/AttachmentImage.h>
#include <Atom/RPI.Public/Pass/Pass.h>
#include <Atom/RPI.Public/Pass/PassAttachment.h>
#include <Atom/RPI.Public/Pass/PassFilter.h>
#include <Atom/RPI.Public/Pass/PassSystemInterface.h>

#if defined(AZ_PLATFORM_WINDOWS)

#include <RHI/CommandList.h>
#include <RHI/Device.h>
#include <RHI/Image.h>
#include <RHI/PhysicalDevice.h>

#include <AzCore/std/string/conversions.h>
#include <cstdlib>
#include <cstring>

#endif

namespace IsaacLabBridge
{
    namespace Host
    {
        bool IsVulkanRHIFactory()
        {
#if defined(AZ_PLATFORM_WINDOWS)
            return AZ::RHI::Factory::Get().GetName() == AZ::Name("vulkan");
#else
            return false;
#endif
        }

#if defined(AZ_PLATFORM_WINDOWS)
        namespace
        {
            struct VulkanExportFns
            {
                PFN_vkGetDeviceProcAddr GetDeviceProcAddr = nullptr;
                PFN_vkGetDeviceQueue GetDeviceQueue = nullptr;
                PFN_vkCreateBuffer CreateBuffer = nullptr;
                PFN_vkDestroyBuffer DestroyBuffer = nullptr;
                PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements = nullptr;
                PFN_vkAllocateMemory AllocateMemory = nullptr;
                PFN_vkFreeMemory FreeMemory = nullptr;
                PFN_vkBindBufferMemory BindBufferMemory = nullptr;
                PFN_vkCreateSemaphore CreateSemaphore = nullptr;
                PFN_vkDestroySemaphore DestroySemaphore = nullptr;
                PFN_vkSignalSemaphore SignalSemaphore = nullptr;
                PFN_vkGetMemoryWin32HandleKHR GetMemoryWin32HandleKHR = nullptr;
                PFN_vkGetSemaphoreWin32HandleKHR GetSemaphoreWin32HandleKHR = nullptr;
                PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties = nullptr;
                PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties = nullptr;
                PFN_vkCreateCommandPool CreateCommandPool = nullptr;
                PFN_vkDestroyCommandPool DestroyCommandPool = nullptr;
                PFN_vkAllocateCommandBuffers AllocateCommandBuffers = nullptr;
                PFN_vkBeginCommandBuffer BeginCommandBuffer = nullptr;
                PFN_vkEndCommandBuffer EndCommandBuffer = nullptr;
                PFN_vkCmdPipelineBarrier CmdPipelineBarrier = nullptr;
                PFN_vkCmdCopyImageToBuffer CmdCopyImageToBuffer = nullptr;
                PFN_vkQueueSubmit QueueSubmit = nullptr;
                PFN_vkQueueWaitIdle QueueWaitIdle = nullptr;
                PFN_vkMapMemory MapMemory = nullptr;
                PFN_vkUnmapMemory UnmapMemory = nullptr;
                bool ready = false;
            };

            HMODULE VulkanLoaderHandle()
            {
                static HMODULE s_mod = ::LoadLibraryW(L"vulkan-1.dll");
                return s_mod;
            }

            template<typename T>
            T LoadExported(HMODULE mod, const char* name)
            {
                return reinterpret_cast<T>(reinterpret_cast<void*>(::GetProcAddress(mod, name)));
            }

            bool LoadVulkanExportFns(VkDevice device, VulkanExportFns& fns, AZStd::string& error)
            {
                HMODULE mod = VulkanLoaderHandle();
                if (!mod)
                {
                    error = "failed to load vulkan-1.dll";
                    return false;
                }
                fns.GetDeviceProcAddr = LoadExported<PFN_vkGetDeviceProcAddr>(mod, "vkGetDeviceProcAddr");
                fns.GetDeviceQueue = LoadExported<PFN_vkGetDeviceQueue>(mod, "vkGetDeviceQueue");
                fns.CreateBuffer = LoadExported<PFN_vkCreateBuffer>(mod, "vkCreateBuffer");
                fns.DestroyBuffer = LoadExported<PFN_vkDestroyBuffer>(mod, "vkDestroyBuffer");
                fns.GetBufferMemoryRequirements = LoadExported<PFN_vkGetBufferMemoryRequirements>(mod, "vkGetBufferMemoryRequirements");
                fns.AllocateMemory = LoadExported<PFN_vkAllocateMemory>(mod, "vkAllocateMemory");
                fns.FreeMemory = LoadExported<PFN_vkFreeMemory>(mod, "vkFreeMemory");
                fns.BindBufferMemory = LoadExported<PFN_vkBindBufferMemory>(mod, "vkBindBufferMemory");
                fns.CreateSemaphore = LoadExported<PFN_vkCreateSemaphore>(mod, "vkCreateSemaphore");
                fns.DestroySemaphore = LoadExported<PFN_vkDestroySemaphore>(mod, "vkDestroySemaphore");
                fns.SignalSemaphore = LoadExported<PFN_vkSignalSemaphore>(mod, "vkSignalSemaphore");
                fns.GetPhysicalDeviceMemoryProperties = LoadExported<PFN_vkGetPhysicalDeviceMemoryProperties>(mod, "vkGetPhysicalDeviceMemoryProperties");
                fns.GetPhysicalDeviceQueueFamilyProperties = LoadExported<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(mod, "vkGetPhysicalDeviceQueueFamilyProperties");
                fns.CreateCommandPool = LoadExported<PFN_vkCreateCommandPool>(mod, "vkCreateCommandPool");
                fns.DestroyCommandPool = LoadExported<PFN_vkDestroyCommandPool>(mod, "vkDestroyCommandPool");
                fns.AllocateCommandBuffers = LoadExported<PFN_vkAllocateCommandBuffers>(mod, "vkAllocateCommandBuffers");
                fns.BeginCommandBuffer = LoadExported<PFN_vkBeginCommandBuffer>(mod, "vkBeginCommandBuffer");
                fns.EndCommandBuffer = LoadExported<PFN_vkEndCommandBuffer>(mod, "vkEndCommandBuffer");
                fns.CmdPipelineBarrier = LoadExported<PFN_vkCmdPipelineBarrier>(mod, "vkCmdPipelineBarrier");
                fns.CmdCopyImageToBuffer = LoadExported<PFN_vkCmdCopyImageToBuffer>(mod, "vkCmdCopyImageToBuffer");
                fns.QueueSubmit = LoadExported<PFN_vkQueueSubmit>(mod, "vkQueueSubmit");
                fns.QueueWaitIdle = LoadExported<PFN_vkQueueWaitIdle>(mod, "vkQueueWaitIdle");
                fns.MapMemory = LoadExported<PFN_vkMapMemory>(mod, "vkMapMemory");
                fns.UnmapMemory = LoadExported<PFN_vkUnmapMemory>(mod, "vkUnmapMemory");
                if (!fns.GetDeviceProcAddr || !fns.CreateBuffer || !fns.AllocateMemory || !fns.SignalSemaphore)
                {
                    error = "vulkan-1.dll is missing required core entry points";
                    return false;
                }
                fns.GetMemoryWin32HandleKHR = reinterpret_cast<PFN_vkGetMemoryWin32HandleKHR>(
                    fns.GetDeviceProcAddr(device, "vkGetMemoryWin32HandleKHR"));
                fns.GetSemaphoreWin32HandleKHR = reinterpret_cast<PFN_vkGetSemaphoreWin32HandleKHR>(
                    fns.GetDeviceProcAddr(device, "vkGetSemaphoreWin32HandleKHR"));
                if (!fns.GetMemoryWin32HandleKHR || !fns.GetSemaphoreWin32HandleKHR)
                {
                    error = "vkGetMemoryWin32HandleKHR / vkGetSemaphoreWin32HandleKHR are unavailable; "
                            "VK_KHR_external_memory_win32 / VK_KHR_external_semaphore_win32 were not enabled";
                    return false;
                }
                fns.ready = true;
                return true;
            }

            std::uint32_t ChannelCountForFormat(AZ::RHI::Format format)
            {
                using F = AZ::RHI::Format;
                switch (format)
                {
                case F::R8G8B8A8_UNORM:
                case F::R8G8B8A8_UNORM_SRGB:
                case F::R8G8B8A8_UINT:
                case F::R8G8B8A8_SNORM:
                case F::R16G16B16A16_FLOAT:
                    return 4;
                case F::R16G16_FLOAT:
                    return 2;
                case F::R10G10B10A2_UNORM:
                    return 1;
                case F::R32_FLOAT:
                case F::R32_UINT:
                case F::R32_SINT:
                case F::D32_FLOAT:
                    return 1;
                default:
                    break;
                }
                const std::uint32_t size = AZ::RHI::GetFormatSize(format);
                return size == 0 ? 1u : (size <= 4u ? 1u : 4u);
            }

            bool FindMemoryType(
                const VulkanExportFns& fns,
                VkPhysicalDevice physical,
                std::uint32_t typeBits,
                VkMemoryPropertyFlags required,
                std::uint32_t& outIndex)
            {
                VkPhysicalDeviceMemoryProperties props{};
                fns.GetPhysicalDeviceMemoryProperties(physical, &props);
                for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i)
                {
                    if ((typeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & required) == required)
                    {
                        outIndex = i;
                        return true;
                    }
                }
                return false;
            }

            class VulkanExportExtensionHandler
                : public AZ::Vulkan::DeviceRequirementBus::Handler
            {
            public:
                void Connect()
                {
                    if (!m_connected)
                    {
                        AZ::Vulkan::DeviceRequirementBus::Handler::BusConnect();
                        m_connected = true;
                    }
                }

                void CollectAdditionalRequiredDeviceExtensions(AZStd::vector<AZStd::string>& extensions) override
                {
                    extensions.push_back(VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME);
                    extensions.push_back(VK_KHR_EXTERNAL_SEMAPHORE_EXTENSION_NAME);
                    extensions.push_back(VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME);
                    extensions.push_back(VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME);
                    extensions.push_back(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME);
                }

            private:
                bool m_connected = false;
            };


            struct RetainedVulkanExport
            {
                VkDevice device = VK_NULL_HANDLE;
                VkBuffer buffer = VK_NULL_HANDLE;
                VkDeviceMemory memory = VK_NULL_HANDLE;
                VkSemaphore semaphore = VK_NULL_HANDLE;
                // PTC-76: defer CloseHandle until retain retire — immediate close after
                // Success without Poll WaitForIdle was undefined with live GPU export.
                HANDLE ntMemory = nullptr;
                HANDLE ntSemaphore = nullptr;
                std::uint32_t age = 0;
            };

            AZStd::vector<RetainedVulkanExport>& RetainedVulkanExports()
            {
                static AZStd::vector<RetainedVulkanExport> s_retained;
                return s_retained;
            }

            void DestroyRetainedVulkanExport(RetainedVulkanExport& item)
            {
                // Close NT handles first (even if device load fails), then Vk objects.
                if (item.ntMemory)
                {
                    ::CloseHandle(item.ntMemory);
                    item.ntMemory = nullptr;
                }
                if (item.ntSemaphore)
                {
                    ::CloseHandle(item.ntSemaphore);
                    item.ntSemaphore = nullptr;
                }
                if (!item.device)
                {
                    item = {};
                    return;
                }
                VulkanExportFns local{};
                AZStd::string err;
                if (!LoadVulkanExportFns(item.device, local, err))
                {
                    item = {};
                    return;
                }
                if (item.semaphore && local.DestroySemaphore)
                {
                    local.DestroySemaphore(item.device, item.semaphore, nullptr);
                }
                if (item.buffer && local.DestroyBuffer)
                {
                    local.DestroyBuffer(item.device, item.buffer, nullptr);
                }
                if (item.memory && local.FreeMemory)
                {
                    local.FreeMemory(item.device, item.memory, nullptr);
                }
                item = {};
            }


            // PTC76_VK_COPY_MODE: full (default) | noop (UseCopyAttachment, no copy) | skipattach (no UseCopyAttachment)
            const char* VulkanCopyMode()
            {
                static char buf[64] = {};
                static const char* mode = []() -> const char* {
                    const DWORD n = ::GetEnvironmentVariableA("PTC76_VK_COPY_MODE", buf, static_cast<DWORD>(sizeof(buf)));
                    return (n > 0 && n < sizeof(buf) && buf[0]) ? buf : "full";
                }();
                return mode;
            }

            VulkanExportExtensionHandler& ExportExtensionHandler()
            {
                static VulkanExportExtensionHandler s_handler;
                return s_handler;
            }
        } // namespace

        void IsaacLabRegisterVulkanExportExtensions()
        {
            ExportExtensionHandler().Connect();
        }

        void IsaacLabVulkanWaitDeviceIdle();

        void IsaacLabVulkanFlushRetainedExports()
        {
            // GPU may still reference retained buffers for a few frames; idle first
            // (no-op when device marked unhealthy after QueueSubmit DEVICE_LOST).
            IsaacLabVulkanWaitDeviceIdle();
            auto& retained = RetainedVulkanExports();
            for (auto& item : retained)
            {
                DestroyRetainedVulkanExport(item);
            }
            retained.clear();
        }

        // TICK_RETAINED_EXPORTS_ON_FG_FLUSH_V1: age retained Vulkan exports on FrameGraph
        // flush cadence without WaitDeviceIdle (Release Success still idles; this is FG-only age tick).
        void IsaacLabVulkanTickRetainedExportsOnFrameGraphFlush()
        {
            auto& retained = RetainedVulkanExports();
            const size_t before = retained.size();
            for (auto& item : retained)
            {
                if (item.device)
                {
                    ++item.age;
                }
            }
            AZStd::vector<RetainedVulkanExport> kept;
            kept.reserve(retained.size());
            size_t destroyed = 0;
            for (auto& item : retained)
            {
                if (!item.device)
                {
                    continue;
                }
                // TRANSIENT_RETAIN_EXPORT_FRAMES_3_V1: Match ReleaseExport kRetainFrames=3.
                if (item.age >= 3u)
                {
                    DestroyRetainedVulkanExport(item);
                    ++destroyed;
                }
                else
                {
                    kept.push_back(item);
                }
            }
            retained.swap(kept);
            if (before != 0 || destroyed != 0)
            {
                AZ_Printf(
                    "IsaacLabBridge",
                    "Vulkan: TICK_RETAINED_EXPORTS_ON_FG_FLUSH_V1+TRANSIENT_RETAIN_EXPORT_FRAMES_3_V1 before=%zu destroyed=%zu left=%zu\n",
                    before,
                    destroyed,
                    retained.size());
            }
        }


        namespace
        {
            AZStd::atomic<bool> g_vulkanDeviceUnhealthy{ false };
            AZStd::string g_vulkanDeviceUnhealthyReason;
        }

        void IsaacLabVulkanMarkDeviceUnhealthy(const char* reason)
        {
            g_vulkanDeviceUnhealthy.store(true, AZStd::memory_order_release);
            if (reason && reason[0])
            {
                g_vulkanDeviceUnhealthyReason = reason;
            }
            AZ_Printf(
                "IsaacLabBridge",
                "Vulkan device marked unhealthy (%s); subsequent WaitForIdle skipped to avoid Close hang\n",
                reason ? reason : "unspecified");
        }

        bool IsaacLabVulkanDeviceUnhealthy()
        {
            return g_vulkanDeviceUnhealthy.load(AZStd::memory_order_acquire);
        }

        void IsaacLabVulkanWaitDeviceIdle()
        {
            if (IsaacLabVulkanDeviceUnhealthy())
            {
                return;
            }
            auto* device = AZ::RHI::RHISystemInterface::Get()->GetDevice();
            if (device)
            {
                device->WaitForIdle();
            }
        }


        bool ResolveVulkanGraphicsQueue(
            AZ::RHI::Device* rhiDevice,
            VkDevice nativeDevice,
            const VulkanExportFns& fns,
            VkQueue& outQueue,
            std::uint32_t& outFamily,
            AZStd::string& error)
        {
            outQueue = VK_NULL_HANDLE;
            outFamily = 0;
            if (!rhiDevice || !nativeDevice)
            {
                error = "ResolveVulkanGraphicsQueue: null device";
                return false;
            }
            if (!fns.GetDeviceQueue || !fns.GetPhysicalDeviceQueueFamilyProperties)
            {
                error = "ResolveVulkanGraphicsQueue: missing queue entry points";
                return false;
            }
            const AZ::RHI::PhysicalDevice& rhiPhysical = rhiDevice->GetPhysicalDevice();
            auto& vkPhysical = const_cast<AZ::Vulkan::PhysicalDevice&>(
                static_cast<const AZ::Vulkan::PhysicalDevice&>(rhiPhysical));
            VkPhysicalDevice nativePhysical = vkPhysical.GetNativePhysicalDevice();
            if (!nativePhysical)
            {
                error = "ResolveVulkanGraphicsQueue: null physical device";
                return false;
            }
            std::uint32_t familyCount = 0;
            fns.GetPhysicalDeviceQueueFamilyProperties(nativePhysical, &familyCount, nullptr);
            if (familyCount == 0)
            {
                error = "ResolveVulkanGraphicsQueue: no queue families";
                return false;
            }
            AZStd::vector<VkQueueFamilyProperties> props(familyCount);
            fns.GetPhysicalDeviceQueueFamilyProperties(nativePhysical, &familyCount, props.data());
            bool found = false;
            for (std::uint32_t i = 0; i < familyCount; ++i)
            {
                if (props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)
                {
                    outFamily = i;
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                error = "ResolveVulkanGraphicsQueue: no GRAPHICS queue family";
                return false;
            }
            fns.GetDeviceQueue(nativeDevice, outFamily, 0, &outQueue);
            if (!outQueue)
            {
                error = AZStd::string::format(
                    "ResolveVulkanGraphicsQueue: null VkQueue (family=%u)", outFamily);
                return false;
            }
            return true;
        }


        void IsaacLabVulkanReleaseOobHandles(
            void*& vkDevice,
            void*& vkBuffer,
            void*& vkMemory,
            void*& vkImage,
            void*& vkImageObject)
        {
            if (!vkDevice)
            {
                vkBuffer = nullptr;
                vkMemory = nullptr;
                vkImage = nullptr;
                vkImageObject = nullptr;
                return;
            }
            VulkanExportFns fns{};
            AZStd::string err;
            VkDevice device = reinterpret_cast<VkDevice>(vkDevice);
            if (LoadVulkanExportFns(device, fns, err))
            {
                if (vkBuffer && fns.DestroyBuffer)
                {
                    fns.DestroyBuffer(device, reinterpret_cast<VkBuffer>(vkBuffer), nullptr);
                }
                if (vkMemory && fns.FreeMemory)
                {
                    fns.FreeMemory(device, reinterpret_cast<VkDeviceMemory>(vkMemory), nullptr);
                }
            }
            vkBuffer = nullptr;
            vkMemory = nullptr;
            vkImage = nullptr;
            vkImageObject = nullptr;
            vkDevice = nullptr;
        }

        bool IsaacLabVulkanMapCpuOobStaging(
            void* vkDevice,
            void* vkMemory,
            std::uint32_t width,
            std::uint32_t height,
            std::uint32_t bpp,
            AZ::RHI::Format format,
            AZStd::vector<std::uint8_t>& outStaging,
            AZ::RHI::ImageDescriptor& outDesc,
            AZStd::string& error)
        {
            outStaging.clear();
            outDesc = {};
            error.clear();
            if (!vkDevice || !vkMemory || !width || !height || !bpp)
            {
                error = "IsaacLabVulkanMapCpuOobStaging: invalid args";
                return false;
            }
            if (IsaacLabVulkanDeviceUnhealthy())
            {
                error = "Vulkan device already unhealthy; refusing OOB map";
                return false;
            }
            VulkanExportFns fns{};
            VkDevice nativeDevice = reinterpret_cast<VkDevice>(vkDevice);
            if (!LoadVulkanExportFns(nativeDevice, fns, error) || !fns.MapMemory || !fns.UnmapMemory)
            {
                if (error.empty())
                {
                    error = "OOB map missing entry points";
                }
                return false;
            }
            auto* rhiDevice = AZ::RHI::RHISystemInterface::Get()->GetDevice();
            if (rhiDevice)
            {
                rhiDevice->WaitForIdle();
            }
            const VkDeviceSize byteCount = static_cast<VkDeviceSize>(width) * height * bpp;
            void* mapped = nullptr;
            VkDeviceMemory memory = reinterpret_cast<VkDeviceMemory>(vkMemory);
            if (fns.MapMemory(nativeDevice, memory, 0, byteCount, 0, &mapped) != VK_SUCCESS || !mapped)
            {
                error = "vkMapMemory failed for FrameGraph CPU OOB";
                return false;
            }
            outStaging.resize(static_cast<size_t>(byteCount));
            memcpy(outStaging.data(), mapped, static_cast<size_t>(byteCount));
            fns.UnmapMemory(nativeDevice, memory);
            outDesc.m_size.m_width = width;
            outDesc.m_size.m_height = height;
            outDesc.m_format = format;
            return true;
        }

        bool IsaacLabVulkanTryCpuOutOfBandReadback(
            const AZStd::vector<AZStd::string>& /*passHierarchy*/,
            const AZStd::string& /*slotName*/,
            AZStd::vector<std::uint8_t>& outStaging,
            AZ::RHI::ImageDescriptor& outDesc,
            AZStd::string& error)
        {
            // PTC-76: external vkQueueSubmit removed (DEVICE_LOST race). FrameGraph ScopeProducer
            // records the copy; Poll maps via IsaacLabVulkanMapCpuOobStaging.
            outStaging.clear();
            outDesc = {};
            error.clear();
            return false;
        }

        void IsaacLabVulkanReleaseExport(NativeHost::OffscreenSharedExportState& state)
        {
            if (!state.vulkanBackend)
            {
                return;
            }

            constexpr std::uint32_t kRetainFrames = 3; // TRANSIENT_RETAIN_EXPORT_FRAMES_3_V1: delay retain retire past step-2 neighborhood
            auto& retained = RetainedVulkanExports();

            for (auto& item : retained)
            {
                if (item.device)
                {
                    ++item.age;
                }
            }
            AZStd::vector<RetainedVulkanExport> kept;
            kept.reserve(retained.size() + 1);
            for (auto& item : retained)
            {
                if (!item.device)
                {
                    continue;
                }
                if (item.age >= kRetainFrames)
                {
                    DestroyRetainedVulkanExport(item);
                }
                else
                {
                    kept.push_back(item);
                }
            }
            retained.swap(kept);

            VkDevice device = reinterpret_cast<VkDevice>(state.vkDevice);
            if (device && (state.vkBuffer || state.vkMemory || state.vkSemaphore
                           || state.resourceHandle || state.fenceHandle))
            {
                RetainedVulkanExport item;
                item.device = device;
                item.buffer = reinterpret_cast<VkBuffer>(state.vkBuffer);
                item.memory = reinterpret_cast<VkDeviceMemory>(state.vkMemory);
                item.semaphore = reinterpret_cast<VkSemaphore>(state.vkSemaphore);
                // Defer NT CloseHandle into retain retire (see DestroyRetainedVulkanExport).
                item.ntMemory = state.resourceHandle;
                item.ntSemaphore = state.fenceHandle;
                item.age = 0;
                retained.push_back(item);
                state.resourceHandle = nullptr;
                state.fenceHandle = nullptr;
            }

            state.vkSemaphore = 0;
            state.vkBuffer = 0;
            state.vkMemory = 0;
            state.vkCompiledImage = 0;
            state.vkImageObject = 0;
            state.vkDevice = 0;
        }

        bool NativeHost::SubmitOffscreenSharedExportVulkan(
            std::int32_t viewId,
            std::uint32_t aovs,
            const FramePin& pin,
            std::uint64_t& captureId,
            AZStd::string& error,
            const OffscreenSubmitOverrides* overrides)
        {
            captureId = 0;
            if (!m_open)
            {
                error = "native host is not open";
                return false;
            }
            if (m_captureState == "pending")
            {
                error = "one capture is already pending";
                return false;
            }

            const bool wantColor = (aovs & static_cast<std::uint32_t>(OffscreenAov::Color)) != 0;
            const bool wantDepth = (aovs & static_cast<std::uint32_t>(OffscreenAov::DepthLinear)) != 0;
            const bool wantSeg = (aovs & static_cast<std::uint32_t>(OffscreenAov::SegmentationId)) != 0;
            const int wantCount = (wantColor ? 1 : 0) + (wantDepth ? 1 : 0) + (wantSeg ? 1 : 0);
            if (wantCount != 1)
            {
                error = "submit_offscreen_shared_export requires exactly one of Color, DepthLinear, or SegmentationId";
                return false;
            }

            AZStd::shared_ptr<OffscreenViewState> view;
            {
                AZStd::scoped_lock lock(m_offscreenMutex);
                if (m_pendingOffscreenCaptureId != 0)
                {
                    error = "one offscreen readback is already pending";
                    return false;
                }
                auto it = m_offscreenViews.find(viewId);
                if (it == m_offscreenViews.end() || !it->second)
                {
                    error = "offscreen view not found";
                    return false;
                }
                if (it->second->destroying.load(AZStd::memory_order_acquire))
                {
                    error = "offscreen view is being destroyed";
                    return false;
                }
                view = it->second;
            }

            if (!overrides || !overrides->hasSlotOverride)
            {
                if (!ResolveLiveOffscreenSlots(*view, error))
                {
                    return false;
                }
            }

            const OffscreenAov aov = wantColor
                ? OffscreenAov::Color
                : (wantDepth ? OffscreenAov::DepthLinear : OffscreenAov::SegmentationId);
            if (wantSeg)
            {
                if (view->segmentationHierarchy.empty() || view->segmentationSlot.empty())
                {
                    error = "IsaacLabIdPass.IdOutput was not resolved; SegmentationId stays fail-closed";
                    return false;
                }
                if (view->segmentationSampleCount != 1)
                {
                    error = AZStd::string::format(
                        "A.17: refusing MSAA or non-1x segmentation export (sample_count=%u)",
                        view->segmentationSampleCount);
                    return false;
                }
                if (view->segmentationFormat != AZ::RHI::Format::R32_UINT)
                {
                    error = AZStd::string::format(
                        "A.17: refusing segmentation attachment format %s (expected R32_UINT)",
                        AZ::RHI::ToString(view->segmentationFormat));
                    return false;
                }
            }

            AZStd::vector<AZStd::string> hierarchy;
            AZStd::string slot;
            AZStd::string attPath;
            if (overrides && overrides->hasSlotOverride)
            {
                hierarchy = overrides->passHierarchy;
                slot = overrides->slotName;
            }
            else if (wantColor)
            {
                hierarchy = view->colorHierarchy;
                slot = view->colorSlot;
                attPath = view->colorAttachmentPath;
            }
            else if (wantDepth)
            {
                hierarchy = view->depthHierarchy;
                slot = view->depthSlot;
                attPath = view->depthAttachmentPath;
            }
            else
            {
                hierarchy = view->segmentationHierarchy;
                slot = view->segmentationSlot;
                attPath = view->segmentationAttachmentPath;
            }
            if (hierarchy.empty() || slot.empty())
            {
                error = "live pass hierarchy for the requested AOV is empty";
                return false;
            }

            AZ::RPI::PassFilter passFilter = AZ::RPI::PassFilter::CreateWithPassHierarchy(hierarchy);
            AZ::RPI::Pass* pass = AZ::RPI::PassSystemInterface::Get()->FindFirstPass(passFilter);
            if (!pass)
            {
                error = "Failed to find pass from hierarchy for shared export";
                return false;
            }
            const AZ::RPI::PassAttachmentBinding* binding = pass->FindAttachmentBinding(AZ::Name(slot.c_str()));
            AZ::RPI::Ptr<AZ::RPI::PassAttachment> attachment = binding ? binding->GetAttachment() : nullptr;
            if (!attachment)
            {
                error = AZStd::string::format("Failed to find attachment for pass slot %s", slot.c_str());
                return false;
            }
            if (attachment->GetAttachmentType() != AZ::RHI::AttachmentType::Image)
            {
                error = "shared export requires an image attachment";
                return false;
            }

            AZ::RHI::ImageDescriptor imageDesc = attachment->m_descriptor.m_image;
            if (imageDesc.m_format == AZ::RHI::Format::Unknown || imageDesc.m_size.m_width == 0 || imageDesc.m_size.m_height == 0)
            {
                attachment->Update(true);
                imageDesc = attachment->m_descriptor.m_image;
            }
            if (imageDesc.m_format == AZ::RHI::Format::Unknown || imageDesc.m_size.m_width == 0 || imageDesc.m_size.m_height == 0)
            {
                error = "shared export fail-closed: attachment image descriptor is unresolved";
                return false;
            }
            if (imageDesc.m_multisampleState.m_samples != 1)
            {
                error = AZStd::string::format(
                    "shared export refuses MSAA attachments (sample_count=%u)",
                    imageDesc.m_multisampleState.m_samples);
                return false;
            }

            AZ::RHI::Device* rhiDevicePtr = AZ::RHI::RHISystemInterface::Get()->GetDevice(0);
            if (!rhiDevicePtr)
            {
                error = "shared export fail-closed: RHI device 0 is null";
                return false;
            }
            auto& vkDevice = static_cast<AZ::Vulkan::Device&>(*rhiDevicePtr);
            VkDevice nativeDevice = vkDevice.GetNativeDevice();
            if (!nativeDevice)
            {
                error = "shared export fail-closed: Vulkan device pointer is null";
                return false;
            }

            const auto& rhiPhysical = rhiDevicePtr->GetPhysicalDevice();
            auto& vkPhysical = const_cast<AZ::Vulkan::PhysicalDevice&>(static_cast<const AZ::Vulkan::PhysicalDevice&>(rhiPhysical));
            VkPhysicalDevice nativePhysical = vkPhysical.GetNativePhysicalDevice();
            if (!nativePhysical)
            {
                error = "shared export fail-closed: Vulkan physical device is null";
                return false;
            }

            VulkanExportFns fns{};
            if (!LoadVulkanExportFns(nativeDevice, fns, error))
            {
                return false;
            }

            const std::uint32_t width = imageDesc.m_size.m_width;
            const std::uint32_t height = imageDesc.m_size.m_height;
            const std::uint32_t bpp = AZ::RHI::GetFormatSize(imageDesc.m_format);
            if (bpp == 0)
            {
                error = AZStd::string::format(
                    "shared export fail-closed: unknown format size for %s",
                    AZ::RHI::ToString(imageDesc.m_format));
                return false;
            }
            const std::uint32_t rowPitch = (width * bpp + 255u) & ~255u;
            const VkDeviceSize totalBytes = static_cast<VkDeviceSize>(rowPitch) * height;

            VkExternalMemoryBufferCreateInfo extBuf{ VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO };
            extBuf.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;

            VkBufferCreateInfo bufInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
            bufInfo.pNext = &extBuf;
            bufInfo.size = totalBytes;
            bufInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            bufInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

            VkBuffer buffer = VK_NULL_HANDLE;
            if (fns.CreateBuffer(nativeDevice, &bufInfo, nullptr, &buffer) != VK_SUCCESS || !buffer)
            {
                error = "vkCreateBuffer(exportable TRANSFER_DST) failed";
                return false;
            }

            VkMemoryRequirements memReq{};
            fns.GetBufferMemoryRequirements(nativeDevice, buffer, &memReq);
            std::uint32_t memType = 0;
            if (!FindMemoryType(fns, nativePhysical, memReq.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, memType))
            {
                fns.DestroyBuffer(nativeDevice, buffer, nullptr);
                error = "no DEVICE_LOCAL memory type for the exportable Vulkan buffer";
                return false;
            }

            VkExportMemoryAllocateInfo exportAlloc{ VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO };
            exportAlloc.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
            VkMemoryDedicatedAllocateInfo dedicated{ VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO };
            dedicated.pNext = &exportAlloc;
            dedicated.buffer = buffer;

            VkMemoryAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
            allocInfo.pNext = &dedicated;
            allocInfo.allocationSize = memReq.size;
            allocInfo.memoryTypeIndex = memType;

            VkDeviceMemory memory = VK_NULL_HANDLE;
            if (fns.AllocateMemory(nativeDevice, &allocInfo, nullptr, &memory) != VK_SUCCESS || !memory)
            {
                fns.DestroyBuffer(nativeDevice, buffer, nullptr);
                error = "vkAllocateMemory(exportable dedicated) failed";
                return false;
            }
            if (fns.BindBufferMemory(nativeDevice, buffer, memory, 0) != VK_SUCCESS)
            {
                fns.FreeMemory(nativeDevice, memory, nullptr);
                fns.DestroyBuffer(nativeDevice, buffer, nullptr);
                error = "vkBindBufferMemory failed";
                return false;
            }

            VkExportSemaphoreCreateInfo exportSem{ VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO };
            exportSem.handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32_BIT;
            VkSemaphoreTypeCreateInfo typeInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO };
            typeInfo.pNext = &exportSem;
            typeInfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
            typeInfo.initialValue = 0;
            VkSemaphoreCreateInfo semInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
            semInfo.pNext = &typeInfo;
            VkSemaphore semaphore = VK_NULL_HANDLE;
            if (fns.CreateSemaphore(nativeDevice, &semInfo, nullptr, &semaphore) != VK_SUCCESS || !semaphore)
            {
                fns.FreeMemory(nativeDevice, memory, nullptr);
                fns.DestroyBuffer(nativeDevice, buffer, nullptr);
                error = "vkCreateSemaphore(timeline, exportable) failed";
                return false;
            }

            VkMemoryGetWin32HandleInfoKHR memHandleInfo{ VK_STRUCTURE_TYPE_MEMORY_GET_WIN32_HANDLE_INFO_KHR };
            memHandleInfo.memory = memory;
            memHandleInfo.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
            HANDLE resourceHandle = nullptr;
            if (fns.GetMemoryWin32HandleKHR(nativeDevice, &memHandleInfo, &resourceHandle) != VK_SUCCESS || !resourceHandle)
            {
                fns.DestroySemaphore(nativeDevice, semaphore, nullptr);
                fns.FreeMemory(nativeDevice, memory, nullptr);
                fns.DestroyBuffer(nativeDevice, buffer, nullptr);
                error = "vkGetMemoryWin32HandleKHR failed";
                return false;
            }

            VkSemaphoreGetWin32HandleInfoKHR semHandleInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_GET_WIN32_HANDLE_INFO_KHR };
            semHandleInfo.semaphore = semaphore;
            semHandleInfo.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32_BIT;
            HANDLE fenceHandle = nullptr;
            if (fns.GetSemaphoreWin32HandleKHR(nativeDevice, &semHandleInfo, &fenceHandle) != VK_SUCCESS || !fenceHandle)
            {
                ::CloseHandle(resourceHandle);
                fns.DestroySemaphore(nativeDevice, semaphore, nullptr);
                fns.FreeMemory(nativeDevice, memory, nullptr);
                fns.DestroyBuffer(nativeDevice, buffer, nullptr);
                error = "vkGetSemaphoreWin32HandleKHR failed";
                return false;
            }

            auto exportState = AZStd::make_shared<OffscreenSharedExportState>();
            exportState->vulkanBackend = true;
            exportState->vkDevice = reinterpret_cast<std::uint64_t>(nativeDevice);
            exportState->vkBuffer = reinterpret_cast<std::uint64_t>(buffer);
            exportState->vkMemory = reinterpret_cast<std::uint64_t>(memory);
            exportState->vkSemaphore = reinterpret_cast<std::uint64_t>(semaphore);
            exportState->resourceHandle = resourceHandle;
            exportState->fenceHandle = fenceHandle;
            exportState->vkRowPitch = rowPitch;
            exportState->vkBytesPerPixel = bpp;
            exportState->vkWidth = width;
            exportState->vkHeight = height;
            exportState->vkGetDeviceProcAddr = reinterpret_cast<void*>(fns.GetDeviceProcAddr);
            exportState->deferredTransient = true;
            exportState->attachmentId = attachment->GetAttachmentId();

            const std::uint64_t newId = [&]()
            {
                AZStd::scoped_lock lock(m_offscreenMutex);
                return m_nextOffscreenCaptureId++;
            }();

            SharedExportInfo& info = exportState->info;
            info.pin = pin;
            info.pin.captureId = newId;
            if (info.pin.sceneGeneration == 0)
            {
                info.pin.sceneGeneration = m_assignedGeneration.load();
            }
            info.pin.frameId = (pin.frameId >= 0) ? pin.frameId : m_lastTickReceipt.lastAppliedFrameId;
            info.width = width;
            info.height = height;
            info.bytesPerRow = rowPitch;
            info.channels = ChannelCountForFormat(imageDesc.m_format);
            info.sampleCount = imageDesc.m_multisampleState.m_samples;
            info.format = imageDesc.m_format;
            info.aov = aov;
            info.state = OffscreenReadbackState::Pending;
            info.formatName = AZ::RHI::ToString(imageDesc.m_format);
            if (info.formatName.empty())
            {
                info.formatName = "Unknown";
            }
            info.passHierarchy = hierarchy;
            info.slotName = slot;
            info.attachmentPath = attPath.empty() ? attachment->GetAttachmentId().GetCStr() : attPath;
            // CUDA import size must be the VkDeviceMemory allocation size, not just the tightly packed image.
            info.byteCount = static_cast<size_t>(memReq.size);
            info.resourceHandle = static_cast<std::uint64_t>(reinterpret_cast<uintptr_t>(resourceHandle));
            info.fenceHandle = static_cast<std::uint64_t>(reinterpret_cast<uintptr_t>(fenceHandle));
            info.fenceValue = 1;
            info.apiName = "vulkan";
            info.memoryHandleType = "opaque_win32";
            info.semaphoreHandleType = "timeline_opaque_win32";

            {
                AZStd::scoped_lock lock(m_offscreenMutex);
                m_sharedExports.emplace(newId, exportState);
            }
            captureId = newId;
            return true;
        }

        bool NativeHost::PollOffscreenSharedExportVulkan(OffscreenSharedExportState& state)
        {
            if (!state.vulkanBackend
                || state.info.state != OffscreenReadbackState::Pending
                || !state.vkSemaphore
                || !state.vkDevice)
            {
                return true;
            }
            const char* mode = VulkanCopyMode();
            if (std::strcmp(mode, "nblit") == 0)
            {
                // Diag: fail before WaitForIdle / QueueSubmit / Import side effects.
                state.info.state = OffscreenReadbackState::Failed;
                return true;
            }
            const bool outOfBand = (std::strcmp(mode, "pollblit") == 0 || std::strcmp(mode, "snapshot") == 0);
            if (!outOfBand && !state.blitRecorded)
            {
                return true;
            }
            auto* device = AZ::RHI::RHISystemInterface::Get()->GetDevice();
            if (!device)
            {
                state.info.state = OffscreenReadbackState::Failed;
                return true;
            }
            // PTC-76: do NOT WaitForIdle here for FrameGraph `full` blit (prior hang after
            // UseCopyAttachment+CmdCopy at before step 1). Forbidden retry path #1.
            // Out-of-band pollblit/snapshot still syncs after its own QueueSubmit below.
            if (outOfBand)
            {
                device->WaitForIdle();
            }
            VulkanExportFns fns{};
            AZStd::string error;
            VkDevice nativeDevice = reinterpret_cast<VkDevice>(state.vkDevice);
            if (!LoadVulkanExportFns(nativeDevice, fns, error))
            {
                state.info.state = OffscreenReadbackState::Failed;
                return true;
            }

            if (outOfBand && !state.blitRecorded)
            {
                AZ::RPI::PassFilter passFilter = AZ::RPI::PassFilter::CreateWithPassHierarchy(state.info.passHierarchy);
                AZ::RPI::Pass* pass = AZ::RPI::PassSystemInterface::Get()->FindFirstPass(passFilter);
                AZ::RPI::Ptr<AZ::RPI::PassAttachment> attachment;
                if (pass)
                {
                    const AZ::RPI::PassAttachmentBinding* binding =
                        pass->FindAttachmentBinding(AZ::Name(state.info.slotName.c_str()));
                    attachment = binding ? binding->GetAttachment() : nullptr;
                }
                if (!attachment || !attachment->m_importedResource)
                {
                    // Attachment not ready yet (early launch ticks): keep Pending for another pump.
                    return true;
                }
                auto* attImage = static_cast<AZ::RPI::AttachmentImage*>(attachment->m_importedResource.get());
                AZ::RHI::Image* rhiImage = attImage ? attImage->GetRHIImage() : nullptr;
                if (!rhiImage)
                {
                    return true;
                }
                AZ::RHI::Ptr<AZ::RHI::DeviceImage> deviceImage = rhiImage->GetDeviceImage(0);
                if (!deviceImage)
                {
                    return true;
                }
                auto& vkImage = static_cast<AZ::Vulkan::Image&>(*deviceImage);
                VkImage nativeImage = vkImage.GetNativeImage();
                if (!nativeImage || !state.vkBuffer)
                {
                    state.info.state = OffscreenReadbackState::Failed;
                    return true;
                }
                if (!fns.CreateCommandPool || !fns.AllocateCommandBuffers || !fns.BeginCommandBuffer
                    || !fns.EndCommandBuffer || !fns.CmdPipelineBarrier || !fns.CmdCopyImageToBuffer
                    || !fns.QueueSubmit || !fns.GetDeviceQueue || !fns.DestroyCommandPool)
                {
                    state.info.state = OffscreenReadbackState::Failed;
                    return true;
                }

                const bool depth = (state.info.format == AZ::RHI::Format::D32_FLOAT);
                const VkImageAspectFlags aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
                const VkImageLayout colorLayout = depth
                    ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                    : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

                VkQueue queue = VK_NULL_HANDLE;
                std::uint32_t queueFamily = 0;
                AZStd::string qerr;
                if (!ResolveVulkanGraphicsQueue(device, nativeDevice, fns, queue, queueFamily, qerr) || !queue)
                {
                    state.info.state = OffscreenReadbackState::Failed;
                    return true;
                }

                VkCommandPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
                poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
                poolInfo.queueFamilyIndex = queueFamily;
                VkCommandPool pool = VK_NULL_HANDLE;
                if (fns.CreateCommandPool(nativeDevice, &poolInfo, nullptr, &pool) != VK_SUCCESS || !pool)
                {
                    state.info.state = OffscreenReadbackState::Failed;
                    return true;
                }
                VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
                allocInfo.commandPool = pool;
                allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
                allocInfo.commandBufferCount = 1;
                VkCommandBuffer cmd = VK_NULL_HANDLE;
                if (fns.AllocateCommandBuffers(nativeDevice, &allocInfo, &cmd) != VK_SUCCESS || !cmd)
                {
                    fns.DestroyCommandPool(nativeDevice, pool, nullptr);
                    state.info.state = OffscreenReadbackState::Failed;
                    return true;
                }
                VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
                beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
                if (fns.BeginCommandBuffer(cmd, &beginInfo) != VK_SUCCESS)
                {
                    fns.DestroyCommandPool(nativeDevice, pool, nullptr);
                    state.info.state = OffscreenReadbackState::Failed;
                    return true;
                }

                VkImageMemoryBarrier toSrc{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
                toSrc.srcAccessMask = depth
                    ? (VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT)
                    : (VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT);
                toSrc.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                toSrc.oldLayout = colorLayout;
                toSrc.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                toSrc.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                toSrc.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                toSrc.image = nativeImage;
                toSrc.subresourceRange = { aspect, 0, 1, 0, 1 };
                const VkPipelineStageFlags colorStage = depth
                    ? (VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT)
                    : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
                fns.CmdPipelineBarrier(cmd, colorStage, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toSrc);

                VkBufferImageCopy region{};
                region.bufferOffset = 0;
                region.bufferRowLength = state.vkBytesPerPixel ? (state.vkRowPitch / state.vkBytesPerPixel) : 0;
                region.bufferImageHeight = 0;
                region.imageSubresource.aspectMask = aspect;
                region.imageSubresource.mipLevel = 0;
                region.imageSubresource.baseArrayLayer = 0;
                region.imageSubresource.layerCount = 1;
                region.imageOffset = { 0, 0, 0 };
                region.imageExtent = { state.vkWidth, state.vkHeight, 1 };
                fns.CmdCopyImageToBuffer(
                    cmd, nativeImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    reinterpret_cast<VkBuffer>(state.vkBuffer), 1, &region);

                VkImageMemoryBarrier toColor{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
                toColor.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                toColor.dstAccessMask = depth
                    ? (VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT)
                    : (VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT);
                toColor.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                toColor.newLayout = colorLayout;
                toColor.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                toColor.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                toColor.image = nativeImage;
                toColor.subresourceRange = { aspect, 0, 1, 0, 1 };
                fns.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, colorStage, 0, 0, nullptr, 0, nullptr, 1, &toColor);

                if (fns.EndCommandBuffer(cmd) != VK_SUCCESS)
                {
                    fns.DestroyCommandPool(nativeDevice, pool, nullptr);
                    state.info.state = OffscreenReadbackState::Failed;
                    return true;
                }
                VkSubmitInfo submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
                submit.commandBufferCount = 1;
                submit.pCommandBuffers = &cmd;
                const VkResult submitResult = fns.QueueSubmit(queue, 1, &submit, VK_NULL_HANDLE);
                if (submitResult != VK_SUCCESS)
                {
                    fns.DestroyCommandPool(nativeDevice, pool, nullptr);
                    state.info.state = OffscreenReadbackState::Failed;
                    return true;
                }
                if (fns.QueueWaitIdle)
                {
                    fns.QueueWaitIdle(queue);
                }
                else
                {
                    device->WaitForIdle();
                }
                // Intentionally do NOT call Image::SetLayout here (prior Poll+SetLayout hung at step1).
                fns.DestroyCommandPool(nativeDevice, pool, nullptr);
                state.blitRecorded = true;
            }

            if (!state.blitRecorded)
            {
                return true;
            }

            // blitSuccessArm removed: deferring Success kept pending across steps and
            // regressed AV earlier (before step 0 after 2 copies on f4900278).
            VkSemaphoreSignalInfo signalInfo{ VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO };
            signalInfo.semaphore = reinterpret_cast<VkSemaphore>(state.vkSemaphore);
            signalInfo.value = state.info.fenceValue ? state.info.fenceValue : 1ull;
            if (fns.SignalSemaphore(nativeDevice, &signalInfo) != VK_SUCCESS)
            {
                state.info.state = OffscreenReadbackState::Failed;
                return true;
            }
            state.info.fenceValue = signalInfo.value;
            state.info.state = OffscreenReadbackState::Success;
            state.vkCompiledImage = 0;
            state.vkImageObject = 0;
            // Drop FrameGraph producer after Success so later frames do not keep a live
            // ScopeProducer on the Offscreen Output import attachment.
            state.scopeProducer.reset();
            // CLEAR_ATTACHMENT_BINDING_ON_SUCCESS_V1: also drop AttachmentId / import flags so
            // SERIALIZE + later Flush cannot treat this completed export as still bound to the
            // live Transient color around step-2 FrameGraph rebuild (not COOLDOWN; not ImportImage).
            state.scopeImported = false;
            state.attachmentId = AZ::RHI::AttachmentId{};
            state.deferredTransient = false;
            AZ_Printf(
                "IsaacLabBridge",
                "Vulkan full: CLEAR_ATTACHMENT_BINDING_ON_SUCCESS_V1 cleared attachment binding capture_id=%llu\n",
                static_cast<unsigned long long>(state.info.pin.captureId));
            return true;
        }

        void NativeHost::FlushPendingSharedExportScopesVulkan(AZ::RHI::FrameGraphBuilder* frameGraphBuilder)
        {
            // TICK_RETAINED_EXPORTS_ON_FG_FLUSH_V1: retire retained exportables on FG cadence.
            IsaacLabVulkanTickRetainedExportsOnFrameGraphFlush();
            // OOB ScopeProducers appended after shared-export loop.
            AZStd::vector<AZStd::shared_ptr<OffscreenSharedExportState>> pending;
            {
                AZStd::scoped_lock lock(m_offscreenMutex);
                for (auto& kv : m_sharedExports)
                {
                    auto& st = kv.second;
                    if (st && st->vulkanBackend && st->deferredTransient && !st->scopeImported
                        && st->info.state == OffscreenReadbackState::Pending)
                    {
                        pending.push_back(st);
                    }
                }
            }
            if (!frameGraphBuilder)
            {
                return;
            }

            for (auto& exportState : pending)
            {
                const char* modeEarly = VulkanCopyMode();
                // OOB modes never ImportScopeProducer: avoids Failed-teardown AV from
                // a live FrameGraph ScopeProducer while Python fail-closes / Close().
                if (std::strcmp(modeEarly, "pollblit") == 0
                    || std::strcmp(modeEarly, "snapshot") == 0
                    || std::strcmp(modeEarly, "nblit") == 0
                    || std::strcmp(modeEarly, "skipattach") == 0)
                {
                    exportState->scopeImported = true;
                    exportState->scopeProducer.reset();
                    continue;
                }
                // SERIALIZE_SAME_ATTACHMENT_COPY_V1: do not Import a second copy scope on the
                // same live color AttachmentId while another producer is still in-flight.
                {
                    bool attachmentBusy = false;
                    AZStd::scoped_lock lock(m_offscreenMutex);
                    for (auto& kv : m_sharedExports)
                    {
                        auto& other = kv.second;
                        if (!other || other.get() == exportState.get())
                        {
                            continue;
                        }
                        if (other->attachmentId == exportState->attachmentId
                            && other->scopeImported
                            && other->scopeProducer
                            && other->info.state == OffscreenReadbackState::Pending)
                        {
                            attachmentBusy = true;
                            break;
                        }
                    }
                    if (attachmentBusy)
                    {
                        AZ_Printf(
                            "IsaacLabBridge",
                            "Vulkan full: SERIALIZE_SAME_ATTACHMENT_COPY_V1 defer capture_id=%llu "
                            "(attachment busy)\n",
                            static_cast<unsigned long long>(exportState->info.pin.captureId));
                        continue; // keep deferredTransient; retry next frame
                    }
                }
                // PTC-76 VULKAN_TRANSIENT_OUTPUT_V1 + DETACHED_COPY_ATTACHMENT_V1:
                // Prefer Transient Offscreen Output (FrameGraph-owned): UseCopyAttachment on
                // the pass AttachmentId only — do not ImportImage a live Imported colorful RT
                // under a second id (dual FrameAttachment on one VkImage failed before step 2).
                // DETACHED ImportImage remains only for leftover Imported+RenderTarget bindings.
                AZ::RHI::Image* detachedRhiImage = nullptr;
                bool detachCopyAttachment = false;
                {
                    AZ::RPI::PassFilter passFilter =
                        AZ::RPI::PassFilter::CreateWithPassHierarchy(exportState->info.passHierarchy);
                    AZ::RPI::Pass* pass = AZ::RPI::PassSystemInterface::Get()->FindFirstPass(passFilter);
                    const AZ::RPI::PassAttachmentBinding* binding = nullptr;
                    AZ::RPI::Ptr<AZ::RPI::PassAttachment> attachment;
                    if (pass)
                    {
                        binding = pass->FindAttachmentBinding(AZ::Name(exportState->info.slotName.c_str()));
                        attachment = binding ? binding->GetAttachment() : nullptr;
                    }
                    if (!attachment
                        || attachment->GetAttachmentType() != AZ::RHI::AttachmentType::Image
                        || attachment->GetAttachmentId() != exportState->attachmentId)
                    {
                        exportState->scopeProducer.reset();
                        exportState->scopeImported = true;
                        exportState->info.state = OffscreenReadbackState::Failed;
                        AZ_Printf(
                            "IsaacLabBridge",
                            "Vulkan full: refuse copy-scope import capture_id=%llu "
                            "(missing attachment or attachmentId/type mismatch)\n",
                            static_cast<unsigned long long>(exportState->info.pin.captureId));
                        continue;
                    }
                    const bool isTransient =
                        attachment->m_lifetime == AZ::RHI::AttachmentLifetimeType::Transient;
                    const bool isImported =
                        attachment->m_lifetime == AZ::RHI::AttachmentLifetimeType::Imported;
                    if (isImported && !attachment->m_importedResource)
                    {
                        exportState->scopeProducer.reset();
                        exportState->scopeImported = true;
                        exportState->info.state = OffscreenReadbackState::Failed;
                        AZ_Printf(
                            "IsaacLabBridge",
                            "Vulkan full: refuse Imported copy without m_importedResource "
                            "capture_id=%llu\n",
                            static_cast<unsigned long long>(exportState->info.pin.captureId));
                        continue;
                    }
                    // Transient RenderTarget: UseCopyAttachment on pass id (no dual ImportImage).
                    // Imported RenderTarget: DETACHED copy-only AttachmentId (keep prior branch).
                    if (isImported && binding
                        && (binding->m_scopeAttachmentUsage == AZ::RHI::ScopeAttachmentUsage::RenderTarget
                            || binding->m_scopeAttachmentUsage == AZ::RHI::ScopeAttachmentUsage::DepthStencil))
                    {
                        auto* attImage =
                            static_cast<AZ::RPI::AttachmentImage*>(attachment->m_importedResource.get());
                        detachedRhiImage = attImage ? attImage->GetRHIImage() : nullptr;
                        if (!detachedRhiImage)
                        {
                            exportState->scopeProducer.reset();
                            exportState->scopeImported = true;
                            exportState->info.state = OffscreenReadbackState::Failed;
                            AZ_Printf(
                                "IsaacLabBridge",
                                "Vulkan full: refuse live Imported RenderTarget copy without RHI image "
                                "capture_id=%llu\n",
                                static_cast<unsigned long long>(exportState->info.pin.captureId));
                            continue;
                        }
                        const AZ::RHI::ImageDescriptor imgDesc = detachedRhiImage->GetDescriptor();
                        if (imgDesc.m_format == AZ::RHI::Format::D32_FLOAT
                            || imgDesc.m_format == AZ::RHI::Format::D24_UNORM_S8_UINT
                            || imgDesc.m_format == AZ::RHI::Format::Unknown)
                        {
                            exportState->scopeProducer.reset();
                            exportState->scopeImported = true;
                            exportState->info.state = OffscreenReadbackState::Failed;
                            AZ_Printf(
                                "IsaacLabBridge",
                                "Vulkan full: refuse depth/unknown for detached copy "
                                "capture_id=%llu\n",
                                static_cast<unsigned long long>(exportState->info.pin.captureId));
                            continue;
                        }
                        detachCopyAttachment = true;
                    }
                    else if (isTransient)
                    {
                        // TRANSIENT_SHADER_READ_COPY_V1 base: do not UseCopyAttachment on colorful Transient RT.
                        // TRANSIENT_COLOR_ATTACH_STAGE_GENERAL_COPY_V1: UseShaderAttachment ColorAttachmentOutput
                        // (not Copy/FragmentShader) + GENERAL copy layouts (not LIVE_COLOR TRANSFER pair).
                        exportState->vulkanTransientShaderCopy = true;
                        AZ_Printf(
                            "IsaacLabBridge",
                            "Vulkan full: TRANSIENT_COLOR_ATTACH_STAGE_GENERAL_COPY_V1 UseShaderAttachment(ColorAttachmentOutput) on pass id "
                            "capture_id=%llu (GENERAL copy; not Copy-stage; not LIVE_COLOR TRANSFER; not UseCopyAttachment)\n",
                            static_cast<unsigned long long>(exportState->info.pin.captureId));
                    }
                    AZ_UNUSED(isTransient);
                }

                const AZ::RHI::AttachmentId passAttachmentId = exportState->attachmentId;
                const AZ::RHI::AttachmentId attachmentId = detachCopyAttachment
                    ? AZ::RHI::AttachmentId(AZStd::string::format(
                          "IsaacLabBridge.VkCopySrc.%llu",
                          static_cast<unsigned long long>(exportState->info.pin.captureId)))
                    : passAttachmentId;
                exportState->copyScopeAttachmentId = attachmentId;
                AZStd::weak_ptr<OffscreenSharedExportState> weak = exportState;
                const AZ::Name scopeName = AZ::Name(AZStd::string::format(
                    "IsaacLabVulkanSharedExport_%llu",
                    static_cast<unsigned long long>(exportState->info.pin.captureId)));

                exportState->scopeProducer = AZStd::make_shared<AZ::RHI::ScopeProducerFunctionNoData>(
                    scopeName,
                    [weak, attachmentId, passAttachmentId, detachedRhiImage, detachCopyAttachment](AZ::RHI::FrameGraphInterface frameGraph)
                    {
                        const bool shaderCopy = [&]() {
                            if (auto st = weak.lock())
                            {
                                return st->vulkanTransientShaderCopy;
                            }
                            return false;
                        }();
                        // TRANSIENT_SHADER_EXECUTE_AFTER_V1: order copy scope after last producer of the
                        // live Transient color AttachmentId before UseShaderAttachment (still not
                        // ImportImage of live color; keep Transient Output + SHADER_COPY).
                        if (shaderCopy)
                        {
                            if (const AZ::RHI::FrameAttachment* fa =
                                    frameGraph.GetAttachmentDatabase().FindAttachment(passAttachmentId))
                            {
                                if (AZ::RHI::Scope* last = fa->GetLastScope(0))
                                {
                                    frameGraph.ExecuteAfter(last->GetId());
                                    AZ_Printf(
                                        "IsaacLabBridge",
                                        "Vulkan full: TRANSIENT_SHADER_EXECUTE_AFTER_V1 ExecuteAfter "
                                        "producer scope for id=%s\n",
                                        passAttachmentId.GetCStr());
                                }
                            }
                        }
                        if (detachCopyAttachment && detachedRhiImage)
                        {
                            auto db = frameGraph.GetAttachmentDatabase();
                            if (!db.IsAttachmentValid(attachmentId))
                            {
                                db.ImportImage(attachmentId, detachedRhiImage);
                                AZ_Printf(
                                    "IsaacLabBridge",
                                    "Vulkan full: detached copy ImportImage id=%s (not live Output RT)\n",
                                    attachmentId.GetCStr());
                            }
                        }
                        AZ::RHI::ImageScopeAttachmentDescriptor descriptor{ attachmentId };
                        if (shaderCopy)
                        {
                            // TRANSIENT_COLOR_ATTACH_STAGE_GENERAL_COPY_V1: ColorAttachmentOutput stage on pass Transient id.
                            frameGraph.UseShaderAttachment(descriptor, AZ::RHI::ScopeAttachmentAccess::Read, AZ::RHI::ScopeAttachmentStage::ColorAttachmentOutput);
                        }
                        else
                        {
                            frameGraph.UseCopyAttachment(descriptor, AZ::RHI::ScopeAttachmentAccess::Read);
                        }
                        frameGraph.SetEstimatedItemCount(1);
                    },
                    [weak, attachmentId](const AZ::RHI::FrameGraphCompileContext& context)
                    {
                        auto st = weak.lock();
                        if (!st)
                        {
                            return;
                        }
                        const AZ::RHI::Image* image = context.GetImage(attachmentId);
                        if (!image)
                        {
                            st->info.state = OffscreenReadbackState::Failed;
                            st->vkCompiledImage = 0;
                            return;
                        }
                        const auto desc = image->GetDescriptor();
                        st->info.width = desc.m_size.m_width;
                        st->info.height = desc.m_size.m_height;
                        st->info.format = desc.m_format;
                        st->info.formatName = AZ::RHI::ToString(desc.m_format);
                        st->info.channels = ChannelCountForFormat(desc.m_format);
                        st->info.sampleCount = desc.m_multisampleState.m_samples;
                        st->vkWidth = desc.m_size.m_width;
                        st->vkHeight = desc.m_size.m_height;
                        st->vkBytesPerPixel = AZ::RHI::GetFormatSize(desc.m_format);
                        if (st->vkBytesPerPixel != 0)
                        {
                            st->vkRowPitch = (st->vkWidth * st->vkBytesPerPixel + 255u) & ~255u;
                            st->info.bytesPerRow = st->vkRowPitch;
                            const size_t used = static_cast<size_t>(st->vkRowPitch) * st->vkHeight;
                            if (used > st->info.byteCount)
                            {
                                st->info.byteCount = used;
                            }
                        }
                        AZ::RHI::Ptr<AZ::RHI::DeviceImage> deviceImage = image->GetDeviceImage(0);
                        if (!deviceImage)
                        {
                            st->info.state = OffscreenReadbackState::Failed;
                            st->vkCompiledImage = 0;
                            return;
                        }
                        auto& vkImage = static_cast<AZ::Vulkan::Image&>(*deviceImage);
                        st->vkCompiledImage = reinterpret_cast<std::uint64_t>(vkImage.GetNativeImage());
                        st->vkImageObject = reinterpret_cast<std::uint64_t>(&vkImage);
                        st->compiledDeviceIndex = 0;
                        if (!st->vkCompiledImage)
                        {
                            st->info.state = OffscreenReadbackState::Failed;
                        }
                    },
                    [weak, attachmentId](const AZ::RHI::FrameGraphExecuteContext& context)
                    {
                        AZ_UNUSED(attachmentId);
                        auto st = weak.lock();
                        if (!st || st->info.state == OffscreenReadbackState::Failed
                            || !st->vkCompiledImage || !st->vkBuffer)
                        {
                            return;
                        }
                        AZ::RHI::CommandList* rhiList = context.GetCommandList();
                        if (!rhiList)
                        {
                            st->info.state = OffscreenReadbackState::Failed;
                            return;
                        }
                        auto& vkList = static_cast<AZ::Vulkan::CommandList&>(*rhiList);
                        VkCommandBuffer cmd = vkList.GetNativeCommandBuffer();
                        if (!cmd)
                        {
                            st->info.state = OffscreenReadbackState::Failed;
                            return;
                        }
                        VulkanExportFns fns{};
                        AZStd::string ignored;
                        VkDevice device = reinterpret_cast<VkDevice>(st->vkDevice);
                        if (!LoadVulkanExportFns(device, fns, ignored) || !fns.CmdCopyImageToBuffer)
                        {
                            st->info.state = OffscreenReadbackState::Failed;
                            return;
                        }
                        VkBufferImageCopy region{};
                        region.bufferOffset = 0;
                        region.bufferRowLength =
                            st->vkBytesPerPixel ? (st->vkRowPitch / st->vkBytesPerPixel) : 0;
                        region.bufferImageHeight = 0;
                        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                        if (st->info.format == AZ::RHI::Format::D32_FLOAT)
                        {
                            region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
                        }
                        region.imageSubresource.mipLevel = 0;
                        region.imageSubresource.baseArrayLayer = 0;
                        region.imageSubresource.layerCount = 1;
                        region.imageOffset = { 0, 0, 0 };
                        region.imageExtent = { st->vkWidth, st->vkHeight, 1 };
                        VkImage nativeImg = reinterpret_cast<VkImage>(st->vkCompiledImage);
                        const VkImageAspectFlags aspectMask = region.imageSubresource.aspectMask;
                        AZ_UNUSED(aspectMask);
                        // TRANSIENT_COLOR_ATTACH_STAGE_GENERAL_COPY_V1: COLOR -> GENERAL before copy.
                        if (st->vulkanTransientShaderCopy && fns.CmdPipelineBarrier && nativeImg)
                        {
                            VkImageMemoryBarrier toGeneral{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
                            toGeneral.srcAccessMask =
                                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
                            toGeneral.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                            toGeneral.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                            toGeneral.newLayout = VK_IMAGE_LAYOUT_GENERAL;
                            toGeneral.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                            toGeneral.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                            toGeneral.image = nativeImg;
                            toGeneral.subresourceRange = { aspectMask, 0, 1, 0, 1 };
                            fns.CmdPipelineBarrier(
                                cmd,
                                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                VK_PIPELINE_STAGE_TRANSFER_BIT,
                                0, 0, nullptr, 0, nullptr, 1, &toGeneral);
                        }
                        fns.CmdCopyImageToBuffer(
                            cmd,
                            nativeImg,
                            VK_IMAGE_LAYOUT_GENERAL,
                            reinterpret_cast<VkBuffer>(st->vkBuffer),
                            1,
                            &region);
                        // Keep CmdPipelineBarrier. MEMORY barrier after copy (and optional IMAGE back).
                        if (fns.CmdPipelineBarrier)
                        {
                            VkMemoryBarrier mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
                            mb.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
                            mb.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
                            fns.CmdPipelineBarrier(
                                cmd,
                                VK_PIPELINE_STAGE_TRANSFER_BIT,
                                VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                0,
                                1,
                                &mb,
                                0,
                                nullptr,
                                0,
                                nullptr);
                        }
                        st->blitRecorded = true;
                        // TRANSIENT_COLOR_ATTACH_STAGE_GENERAL_COPY_V1: GENERAL -> COLOR_ATTACHMENT after copy.
                        // Keeps RESTORE_COLOR_OUT intent without TRANSFER_SRC / LIVE_COLOR TRANSFER pair.
                        if (st->vulkanTransientShaderCopy && fns.CmdPipelineBarrier && nativeImg)
                        {
                            VkImageMemoryBarrier toColor{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
                            toColor.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                            toColor.dstAccessMask =
                                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
                            toColor.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
                            toColor.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                            toColor.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                            toColor.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                            toColor.image = nativeImg;
                            toColor.subresourceRange = { aspectMask, 0, 1, 0, 1 };
                            fns.CmdPipelineBarrier(
                                cmd,
                                VK_PIPELINE_STAGE_TRANSFER_BIT,
                                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                0, 0, nullptr, 0, nullptr, 1, &toColor);
                        }
                        AZ_Printf(
                            "IsaacLabBridge",
                            "Vulkan full TRANSIENT_COLOR_ATTACH_STAGE_GENERAL_COPY_V1 CmdCopy recorded capture_id=%llu\n",
                            static_cast<unsigned long long>(st->info.pin.captureId));
                    });

                frameGraphBuilder->ImportScopeProducer(*exportState->scopeProducer);
                exportState->scopeImported = true;
            }

// PTC-76 CapturePass CPU OOB: record copy on FrameGraph cmd list (no external QueueSubmit).
            AZStd::vector<AZStd::shared_ptr<OffscreenCaptureState>> oobPending;
            {
                AZStd::scoped_lock lock(m_offscreenMutex);
                for (auto& kv : m_offscreenCaptures)
                {
                    auto& cap = kv.second;
                    if (cap && cap->vulkanCpuOutOfBand && !cap->oobScopeImported
                        && !cap->oobCopyRecorded && !cap->oobFailed
                        && cap->state == OffscreenReadbackState::Pending
                        && !cap->abandoned.load(AZStd::memory_order_acquire)
                        && !cap->completed.load(AZStd::memory_order_acquire))
                    {
                        oobPending.push_back(cap);
                    }
                }
            }
            for (auto& capture : oobPending)
            {
                if (!capture)
                {
                    continue;
                }
                if (!capture->oobVkBuffer)
                {
                    AZStd::string err;
                    AZ::RPI::PassFilter passFilter = AZ::RPI::PassFilter::CreateWithPassHierarchy(capture->passHierarchy);
                    AZ::RPI::Pass* pass = AZ::RPI::PassSystemInterface::Get()->FindFirstPass(passFilter);
                    AZ::RPI::Ptr<AZ::RPI::PassAttachment> attachment;
                    const AZ::RPI::PassAttachmentBinding* binding = nullptr;
                    if (pass)
                    {
                        binding = pass->FindAttachmentBinding(AZ::Name(capture->slotName.c_str()));
                        attachment = binding ? binding->GetAttachment() : nullptr;
                    }
                    // PTC-76 VULKAN_TRANSIENT_OUTPUT_V1: Transient Output has no m_importedResource;
                    // size/format come from PassAttachment descriptor; Compile GetImage fills VkImage.
                    // DETACHED ImportImage only for leftover Imported+RenderTarget bindings.
                    AZ::RHI::Image* rhiImage = nullptr;
                    if (attachment && attachment->m_importedResource)
                    {
                        auto* attImage = static_cast<AZ::RPI::AttachmentImage*>(attachment->m_importedResource.get());
                        rhiImage = attImage ? attImage->GetRHIImage() : nullptr;
                    }
                    const bool oobIsTransient = attachment
                        && attachment->m_lifetime == AZ::RHI::AttachmentLifetimeType::Transient;
                    const bool oobDetachCopy = (!oobIsTransient) && binding
                        && (binding->m_scopeAttachmentUsage == AZ::RHI::ScopeAttachmentUsage::RenderTarget
                            || binding->m_scopeAttachmentUsage == AZ::RHI::ScopeAttachmentUsage::DepthStencil)
                        && rhiImage != nullptr;
                    capture->oobTransientShaderCopy = oobIsTransient;
                    if (!attachment)
                    {
                        continue;
                    }
                    AZ::RHI::ImageDescriptor desc = attachment->m_descriptor.m_image;
                    if (rhiImage)
                    {
                        desc = rhiImage->GetDescriptor();
                    }
                    if (desc.m_format == AZ::RHI::Format::Unknown || desc.m_size.m_width == 0 || desc.m_size.m_height == 0)
                    {
                        attachment->Update(true);
                        desc = attachment->m_descriptor.m_image;
                    }
                    if (!rhiImage && !oobIsTransient)
                    {
                        continue;
                    }
                    if (desc.m_format == AZ::RHI::Format::D32_FLOAT
                        || desc.m_format == AZ::RHI::Format::D24_UNORM_S8_UINT
                        || desc.m_format == AZ::RHI::Format::Unknown)
                    {
                        capture->oobFailed = true;
                        capture->oobError = "OOB refusing depth/unknown attachment format";
                        continue;
                    }
                    capture->oobWidth = desc.m_size.m_width;
                    capture->oobHeight = desc.m_size.m_height;
                    capture->oobFormat = desc.m_format;
                    capture->oobBpp = AZ::RHI::GetFormatSize(desc.m_format);
                    if (!capture->oobWidth || !capture->oobHeight || !capture->oobBpp)
                    {
                        capture->oobFailed = true;
                        capture->oobError = "invalid OOB image descriptor";
                        continue;
                    }
                    auto* rhiDevice = AZ::RHI::RHISystemInterface::Get()->GetDevice();
                    if (!rhiDevice)
                    {
                        continue;
                    }
                    AZ::Vulkan::Image* vkImagePtr = nullptr;
                    if (rhiImage)
                    {
                        AZ::RHI::Ptr<AZ::RHI::DeviceImage> deviceImage = rhiImage->GetDeviceImage(0);
                        if (!deviceImage)
                        {
                            continue;
                        }
                        vkImagePtr = &static_cast<AZ::Vulkan::Image&>(*deviceImage);
                    }
                    auto* vkDevice = static_cast<AZ::Vulkan::Device*>(rhiDevice);
                    VkDevice nativeDevice = vkDevice->GetNativeDevice();
                    const AZ::RHI::PhysicalDevice& rhiPhysical = rhiDevice->GetPhysicalDevice();
                    auto& vkPhysical = const_cast<AZ::Vulkan::PhysicalDevice&>(
                        static_cast<const AZ::Vulkan::PhysicalDevice&>(rhiPhysical));
                    VkPhysicalDevice nativePhysical = vkPhysical.GetNativePhysicalDevice();
                    VulkanExportFns fns{};
                    if (!nativeDevice || !nativePhysical || !LoadVulkanExportFns(nativeDevice, fns, err)
                        || !fns.CreateBuffer || !fns.AllocateMemory || !fns.BindBufferMemory
                        || !fns.GetBufferMemoryRequirements || !fns.DestroyBuffer || !fns.FreeMemory)
                    {
                        capture->oobFailed = true;
                        capture->oobError = err.empty() ? "OOB staging setup missing entry points" : err;
                        continue;
                    }
                    const VkDeviceSize byteCount =
                        static_cast<VkDeviceSize>(capture->oobWidth) * capture->oobHeight * capture->oobBpp;
                    VkBufferCreateInfo bufferInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
                    bufferInfo.size = byteCount;
                    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
                    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                    VkBuffer buffer = VK_NULL_HANDLE;
                    if (fns.CreateBuffer(nativeDevice, &bufferInfo, nullptr, &buffer) != VK_SUCCESS || !buffer)
                    {
                        capture->oobFailed = true;
                        capture->oobError = "OOB vkCreateBuffer failed";
                        continue;
                    }
                    VkMemoryRequirements memReq{};
                    fns.GetBufferMemoryRequirements(nativeDevice, buffer, &memReq);
                    std::uint32_t memType = 0;
                    if (!FindMemoryType(
                            fns,
                            nativePhysical,
                            memReq.memoryTypeBits,
                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                            memType))
                    {
                        fns.DestroyBuffer(nativeDevice, buffer, nullptr);
                        capture->oobFailed = true;
                        capture->oobError = "OOB no host-visible memory";
                        continue;
                    }
                    VkMemoryAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
                    allocInfo.allocationSize = memReq.size;
                    allocInfo.memoryTypeIndex = memType;
                    VkDeviceMemory memory = VK_NULL_HANDLE;
                    if (fns.AllocateMemory(nativeDevice, &allocInfo, nullptr, &memory) != VK_SUCCESS || !memory)
                    {
                        fns.DestroyBuffer(nativeDevice, buffer, nullptr);
                        capture->oobFailed = true;
                        capture->oobError = "OOB vkAllocateMemory failed";
                        continue;
                    }
                    if (fns.BindBufferMemory(nativeDevice, buffer, memory, 0) != VK_SUCCESS)
                    {
                        fns.FreeMemory(nativeDevice, memory, nullptr);
                        fns.DestroyBuffer(nativeDevice, buffer, nullptr);
                        capture->oobFailed = true;
                        capture->oobError = "OOB vkBindBufferMemory failed";
                        continue;
                    }
                    capture->oobVkDevice = reinterpret_cast<void*>(nativeDevice);
                    capture->oobVkBuffer = reinterpret_cast<void*>(buffer);
                    capture->oobVkMemory = reinterpret_cast<void*>(memory);
                    capture->oobVkImage = vkImagePtr ? reinterpret_cast<void*>(vkImagePtr->GetNativeImage()) : nullptr;
                    capture->oobVkImageObject = vkImagePtr ? reinterpret_cast<void*>(vkImagePtr) : nullptr;
                    // DETACHED_COPY_ATTACHMENT_V1: do not put live Output RT AttachmentId into OOB copy scope.
                    if (oobDetachCopy)
                    {
                        capture->oobAttachmentId = AZ::RHI::AttachmentId(AZStd::string::format(
                            "IsaacLabBridge.VkOobCopySrc.%llu",
                            static_cast<unsigned long long>(capture->captureId)));
                    }
else
                    {
                        capture->oobAttachmentId = attachment->GetAttachmentId();
                    }
                    capture->imageDescriptor = desc;
                    capture->oobDetachedRhiImage = oobDetachCopy ? rhiImage : nullptr;
                }

                AZStd::weak_ptr<OffscreenCaptureState> weak = capture;
                const AZ::Name scopeName = AZ::Name(AZStd::string::format(
                    "IsaacLabVulkanCpuOob_%llu",
                    static_cast<unsigned long long>(capture->captureId)));
                // SERIALIZE_SAME_ATTACHMENT_COPY_V1 for OOB: one in-flight copy scope per attachment.
                {
                    bool attachmentBusy = false;
                    AZStd::scoped_lock lock(m_offscreenMutex);
                    for (auto& kv : m_offscreenCaptures)
                    {
                        auto& other = kv.second;
                        if (!other || other.get() == capture.get())
                        {
                            continue;
                        }
                        if (other->vulkanCpuOutOfBand
                            && other->oobScopeImported
                            && other->oobScopeProducer
                            && !other->oobCopyRecorded
                            && !other->oobFailed
                            && other->oobAttachmentId == capture->oobAttachmentId
                            && other->state == OffscreenReadbackState::Pending)
                        {
                            attachmentBusy = true;
                            break;
                        }
                    }
                    if (attachmentBusy)
                    {
                        AZ_Printf(
                            "IsaacLabBridge",
                            "Vulkan OOB: SERIALIZE_SAME_ATTACHMENT_COPY_V1 defer capture_id=%llu "
                            "(attachment busy)\n",
                            static_cast<unsigned long long>(capture->captureId));
                        continue;
                    }
                }
                capture->oobScopeProducer = AZStd::make_shared<AZ::RHI::ScopeProducerFunctionNoData>(
                    scopeName,
                    [weak](AZ::RHI::FrameGraphInterface frameGraph)
                    {
                        // DETACHED_COPY_ATTACHMENT_V1: if oobDetachedRhiImage set, ImportImage under
                        // dedicated copy id (not live Output RenderTarget AttachmentId).
                        if (auto cap = weak.lock())
                        {
                            if (!cap->oobAttachmentId.IsEmpty())
                            {
                                if (cap->oobTransientShaderCopy)
                                {
                                    // TRANSIENT_SHADER_EXECUTE_AFTER_V1 for OOB CapturePass CPU path.
                                    if (const AZ::RHI::FrameAttachment* fa =
                                            frameGraph.GetAttachmentDatabase().FindAttachment(cap->oobAttachmentId))
                                    {
                                        if (AZ::RHI::Scope* last = fa->GetLastScope(0))
                                        {
                                            frameGraph.ExecuteAfter(last->GetId());
                                            AZ_Printf(
                                                "IsaacLabBridge",
                                                "Vulkan OOB: TRANSIENT_SHADER_EXECUTE_AFTER_V1 ExecuteAfter\n");
                                        }
                                    }
                                }
                                if (cap->oobDetachedRhiImage)
                                {
                                    auto db = frameGraph.GetAttachmentDatabase();
                                    if (!db.IsAttachmentValid(cap->oobAttachmentId))
                                    {
                                        db.ImportImage(
                                            cap->oobAttachmentId,
                                            static_cast<AZ::RHI::Image*>(cap->oobDetachedRhiImage));
                                        AZ_Printf(
                                            "IsaacLabBridge",
                                            "Vulkan OOB: detached copy ImportImage id=%s\n",
                                            cap->oobAttachmentId.GetCStr());
                                    }
                                }
                                AZ::RHI::ImageScopeAttachmentDescriptor descriptor{ cap->oobAttachmentId };
                                if (cap->oobTransientShaderCopy)
                                {
                                    // TRANSIENT_COLOR_ATTACH_STAGE_GENERAL_COPY_V1 for OOB CapturePass CPU path.
                                    frameGraph.UseShaderAttachment(descriptor, AZ::RHI::ScopeAttachmentAccess::Read, AZ::RHI::ScopeAttachmentStage::ColorAttachmentOutput);
                                    AZ_Printf(
                                        "IsaacLabBridge",
                                        "Vulkan OOB: TRANSIENT_COLOR_ATTACH_STAGE_GENERAL_COPY_V1 UseShaderAttachment(ColorAttachmentOutput) id=%s\n",
                                        cap->oobAttachmentId.GetCStr());
                                }
                                else
                                {
                                    frameGraph.UseCopyAttachment(descriptor, AZ::RHI::ScopeAttachmentAccess::Read);
                                }
                            }
                        }
                        frameGraph.SetEstimatedItemCount(1);
                    },
                    [weak](const AZ::RHI::FrameGraphCompileContext& context)
                    {
                        auto cap = weak.lock();
                        if (!cap || cap->oobAttachmentId.IsEmpty())
                        {
                            return;
                        }
                        const AZ::RHI::Image* image = context.GetImage(cap->oobAttachmentId);
                        if (!image)
                        {
                            cap->oobFailed = true;
                            cap->oobError = "OOB Compile GetImage returned null";
                            return;
                        }
                        AZ::RHI::Ptr<AZ::RHI::DeviceImage> deviceImage = image->GetDeviceImage(0);
                        if (!deviceImage)
                        {
                            cap->oobFailed = true;
                            cap->oobError = "OOB Compile GetDeviceImage null";
                            return;
                        }
                        auto& vkImage = static_cast<AZ::Vulkan::Image&>(*deviceImage);
                        cap->oobVkImage = reinterpret_cast<void*>(vkImage.GetNativeImage());
                        cap->oobVkImageObject = reinterpret_cast<void*>(&vkImage);
                    },
                    [weak](const AZ::RHI::FrameGraphExecuteContext& context)
                    {
                        auto cap = weak.lock();
                        if (!cap || cap->oobCopyRecorded || cap->oobFailed
                            || cap->abandoned.load(AZStd::memory_order_acquire))
                        {
                            return;
                        }
                        if (!cap->oobVkBuffer || !cap->oobVkImage || !cap->oobVkDevice)
                        {
                            return;
                        }
                        AZ::RHI::CommandList* rhiList = context.GetCommandList();
                        if (!rhiList)
                        {
                            cap->oobFailed = true;
                            cap->oobError = "OOB FrameGraph Execute missing command list";
                            return;
                        }
                        auto& vkList = static_cast<AZ::Vulkan::CommandList&>(*rhiList);
                        VkCommandBuffer cmd = vkList.GetNativeCommandBuffer();
                        if (!cmd)
                        {
                            cap->oobFailed = true;
                            cap->oobError = "OOB FrameGraph Execute missing VkCommandBuffer";
                            return;
                        }
                        VulkanExportFns fns{};
                        AZStd::string err;
                        VkDevice device = reinterpret_cast<VkDevice>(cap->oobVkDevice);
                        if (!LoadVulkanExportFns(device, fns, err) || !fns.CmdCopyImageToBuffer || !fns.CmdPipelineBarrier)
                        {
                            cap->oobFailed = true;
                            cap->oobError = err.empty() ? "OOB Execute missing entry points" : err;
                            return;
                        }
                        const bool depth = (cap->oobFormat == AZ::RHI::Format::D32_FLOAT);
                        const VkImageAspectFlags aspect =
                            depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
                        VkImage nativeImage = reinterpret_cast<VkImage>(cap->oobVkImage);
                        VkBuffer nativeBuffer = reinterpret_cast<VkBuffer>(cap->oobVkBuffer);
                        // TRANSIENT_USESHADER_STAGE_COPY_V1 OOB: no SHADER_READ image barrier; RHI Copy stage.
                        VkBufferImageCopy region{};
                        region.imageSubresource.aspectMask = aspect;
                        region.imageSubresource.layerCount = 1;
                        region.imageExtent = { cap->oobWidth, cap->oobHeight, 1 };
                        if (cap->oobTransientShaderCopy && fns.CmdPipelineBarrier && nativeImage)
                        {
                            VkImageMemoryBarrier toGeneral{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
                            toGeneral.srcAccessMask =
                                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
                            toGeneral.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                            toGeneral.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                            toGeneral.newLayout = VK_IMAGE_LAYOUT_GENERAL;
                            toGeneral.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                            toGeneral.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                            toGeneral.image = nativeImage;
                            toGeneral.subresourceRange = { aspect, 0, 1, 0, 1 };
                            fns.CmdPipelineBarrier(
                                cmd,
                                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                VK_PIPELINE_STAGE_TRANSFER_BIT,
                                0, 0, nullptr, 0, nullptr, 1, &toGeneral);
                        }
                        fns.CmdCopyImageToBuffer(
                            cmd, nativeImage, VK_IMAGE_LAYOUT_GENERAL, nativeBuffer, 1, &region);
                        // MEMORY barrier after CmdCopy.
                        VkMemoryBarrier mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
                        mb.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
                        mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT | VK_ACCESS_MEMORY_READ_BIT;
                        fns.CmdPipelineBarrier(
                            cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                            0, 1, &mb, 0, nullptr, 0, nullptr);
                        // TRANSIENT_COLOR_ATTACH_STAGE_GENERAL_COPY_V1 OOB: GENERAL -> COLOR_ATTACHMENT.
                        if (cap->oobTransientShaderCopy && fns.CmdPipelineBarrier && nativeImage)
                        {
                            VkImageMemoryBarrier toColor{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
                            toColor.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                            toColor.dstAccessMask =
                                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
                            toColor.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
                            toColor.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                            toColor.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                            toColor.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                            toColor.image = nativeImage;
                            toColor.subresourceRange = { aspect, 0, 1, 0, 1 };
                            fns.CmdPipelineBarrier(
                                cmd,
                                VK_PIPELINE_STAGE_TRANSFER_BIT,
                                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                0, 0, nullptr, 0, nullptr, 1, &toColor);
                        }
                        AZ_UNUSED(aspect);
                        AZ_UNUSED(depth);
                        AZ_UNUSED(nativeImage);
                        cap->oobCopyRecorded = true;
                        AZ_Printf(
                            "IsaacLabBridge",
                            "Vulkan CapturePass OOB TRANSIENT_COLOR_ATTACH_STAGE_GENERAL_COPY_V1 CPU copy recorded capture_id=%llu\n",
                            static_cast<unsigned long long>(cap->captureId));
                    });
                frameGraphBuilder->ImportScopeProducer(*capture->oobScopeProducer);
                capture->oobScopeImported = true;
            }
        }
#endif // AZ_PLATFORM_WINDOWS

    }
}

#if defined(AZ_PLATFORM_WINDOWS)
namespace AZ
{
    namespace Vulkan
    {
        VkDevice Device::GetNativeDevice() const
        {
            return m_nativeDevice;
        }

        VkImage Image::GetNativeImage() const
        {
            return m_vkImage;
        }

        AZStd::vector<Image::SubresourceRangeLayout> Image::GetLayout(const RHI::ImageSubresourceRange* range) const
        {
            AZStd::lock_guard<AZStd::mutex> lock(m_layoutMutex);
            return m_layout.Get(range ? *range : RHI::ImageSubresourceRange(GetDescriptor()));
        }

        void Image::SetLayout(VkImageLayout layout, const RHI::ImageSubresourceRange* range)
        {
            AZStd::lock_guard<AZStd::mutex> lock(m_layoutMutex);
            m_layout.Set(range ? *range : RHI::ImageSubresourceRange(GetDescriptor()), layout);
        }

        PipelineAccessFlags Image::GetPipelineAccess(const RHI::ImageSubresourceRange* range) const
        {
            AZStd::lock_guard<AZStd::mutex> lock(m_pipelineAccessMutex);
            PipelineAccessFlags pipelineAccessFlags = {};
            for (const auto& propertyRange : m_pipelineAccess.Get(range ? *range : RHI::ImageSubresourceRange(GetDescriptor())))
            {
                pipelineAccessFlags.m_pipelineStage |= propertyRange.m_property.m_pipelineStage;
                pipelineAccessFlags.m_access |= propertyRange.m_property.m_access;
            }
            return pipelineAccessFlags;
        }

        void Image::SetPipelineAccess(const PipelineAccessFlags& pipelineAccess, const RHI::ImageSubresourceRange* range)
        {
            AZStd::lock_guard<AZStd::mutex> lock(m_pipelineAccessMutex);
            m_pipelineAccess.Set(range ? *range : RHI::ImageSubresourceRange(GetDescriptor()), pipelineAccess);
        }

        VkCommandBuffer CommandList::GetNativeCommandBuffer() const
        {
            return m_nativeCommandBuffer;
        }

        const VkPhysicalDevice& PhysicalDevice::GetNativePhysicalDevice() const
        {
            return m_vkPhysicalDevice;
        }
    }
}
#endif
