/*
    Copyright (C) 2012-2026 Twilight Finland 3D Oy Ltd. All rights reserved.
*/
#pragma once

#include <iris/rect.hpp>
#include <span>
#include <vector>
#include <memory>
#include <mango/filesystem/path.hpp>
#include <mango/math/math.hpp>
#include <mango/vulkan/allocator.hpp>
#include <mango/vulkan/render_target.hpp>

namespace iris
{
    using namespace mango;

    // Borrowed handles. The owner keeps these alive for the lifetime of the canvas.
    struct Device
    {
        VkPhysicalDevice physical;
        VkDevice logical;
        VkQueue queue;
        u32 queueFamily;
        vulkan::Allocator& allocator;
    };

    // Each output owns its resolve pipeline and color transform. Both sample
    // the same linear scene image on the graphics queue.
    class Canvas : private NonCopyable
    {
        struct Icon
        {
            int offset, width, height;
        };

        Device m_device;
        std::vector<Icon> m_icons;
        vulkan::BufferAllocation m_pixels;
        void loadIcons(const filesystem::Path& data, std::span<const char* const> icons);
        void dispatch(Rect rect, math::float32x4 color, int bevel, Icon icon, math::float32x4 segment = math::float32x4(0.0f));
        std::unique_ptr<vulkan::RenderTarget> m_target;
        VkImageView m_camera = VK_NULL_HANDLE;
        VkImageView m_scene = VK_NULL_HANDLE;
        VkDescriptorSetLayout m_layout = VK_NULL_HANDLE;
        VkDescriptorPool m_pool = VK_NULL_HANDLE;
        VkDescriptorSet m_set = VK_NULL_HANDLE;
        VkSampler m_sampler = VK_NULL_HANDLE;
        VkPipelineLayout m_pipelineLayout = VK_NULL_HANDLE;
        VkPipeline m_pipeline = VK_NULL_HANDLE;
        VkCommandBuffer m_cmd = VK_NULL_HANDLE;

    public:
        explicit Canvas(Device device, const filesystem::Path& data = filesystem::Path(""),
                        std::span<const char* const> icons = {});
        ~Canvas();

        vulkan::RenderTarget& target() { return *m_target; }
        bool begin(VkCommandBuffer cmd, VkExtent2D extent, VkImageView scene, VkImageView camera = VK_NULL_HANDLE);
        // Straight linear RGB and opacity (0 skips the draw, 1 overwrites).
        void draw(Rect rect, math::float32x4 color, int bevel = 0);
        // Equal-width cells, one palette index per cell. Gap is in pixels.
        // Indices outside the palette leave their cells untouched.
        void strip(Rect rect, std::span<const u8> cells, std::span<const math::float32x4> palette, int gap = 0);
        bool icon(Rect rect, size_t index);
        void axis(Rect rect, math::float32x4 color, float x, float y);
        // Sample a pixel rectangle of the secondary image, clamped to texel centers.
        void atlas(Rect destination, Rect source);
        void preview(Rect rect, VkExtent2D source, bool camera = false);
    };
}
