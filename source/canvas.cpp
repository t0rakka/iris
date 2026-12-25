/*
    Copyright (C) 2012-2026 Twilight Finland 3D Oy Ltd. All rights reserved.
*/
#include <iris/canvas.hpp>

#include <algorithm>
#include <cstring>
#include <mango/core/exception.hpp>
#include <mango/core/print.hpp>
#include <mango/filesystem/file.hpp>
#include <mango/image/image.hpp>
#include <mango/vulkan/compiler.hpp>

namespace iris
{
    namespace
    {
        const char* shader = R"(
            #version 450
            layout(local_size_x=8, local_size_y=8) in;
            layout(binding=0) uniform sampler2D scene;
            layout(binding=3) uniform sampler2D camera;
            layout(binding=1, rgba16f) uniform image2D outputImage;
            layout(binding=2, std430) readonly buffer Icons { uint pixels[]; };
            layout(push_constant) uniform Params {
                ivec4 rect;
                vec4 color;
                int bevel;
                int offset;
                ivec2 iconSize;
                vec4 segment;
                uint mask[16];
            };
            void main()
            {
                ivec2 p = ivec2(gl_GlobalInvocationID.xy);
                ivec2 dst = rect.xy + p;
                if (any(greaterThanEqual(p, rect.zw)) || any(lessThan(dst, ivec2(0))) ||
                    any(greaterThanEqual(dst, imageSize(outputImage)))) return;

                vec4 c = color;
                if (bevel == -3)
                {
                    int cell = p.x / iconSize.x;
                    if ((mask[cell / 32] & (1u << (cell % 32))) == 0u ||
                        p.x % iconSize.x >= iconSize.y) return;
                    if (c.a < 1.0)
                        c = vec4(c.rgb * c.a, c.a) + imageLoad(outputImage, dst) * (1.0 - c.a);
                }
                else if (bevel == -2)
                {
                    vec2 local = (vec2(p) + 0.5) * segment.zw / vec2(rect.zw);
                    vec2 uv = segment.xy + clamp(local, vec2(0.5), segment.zw - 0.5);
                    vec4 texel = textureLod(camera, uv / vec2(textureSize(camera, 0)), 0.0);
                    c = vec4(mix(imageLoad(outputImage, dst).rgb, texel.rgb, texel.a), 1.0);
                }
                else if (bevel < 0)
                {
                    vec2 q = vec2(p) + 0.5 - vec2(rect.zw) * 0.5;
                    vec2 v = segment.xy;
                    float t = clamp(dot(q,v) / max(dot(v,v), 0.001), 0, 1);
                    float d = min(length(q - t*v) - segment.z, length(q - v) - segment.w);
                    c = mix(imageLoad(outputImage, dst), color, 1.0 - smoothstep(-0.7,0.7,d));
                }
                else if (iconSize.x > 0)
                {
                    // Filter the small RGBA icons in linear light with premultiplied alpha.
                    vec2 uv = (vec2(p) + 0.5) / vec2(rect.zw);
                    vec2 src = uv * vec2(iconSize) - 0.5;
                    vec2 f = fract(src);
                    vec4 sum = vec4(0);
                    for (int i = 0; i < 4; ++i)
                    {
                        ivec2 d = ivec2(i & 1, i >> 1);
                        ivec2 q = clamp(ivec2(floor(src)) + d, ivec2(0), iconSize - 1);
                        vec4 sampleColor = unpackUnorm4x8(pixels[offset + q.y * iconSize.x + q.x]);
                        sampleColor.rgb = pow(sampleColor.rgb, vec3(2.2)) * sampleColor.a;
                        vec2 w = mix(1.0 - f, f, vec2(d));
                        sum += sampleColor * (w.x * w.y);
                    }
                    c = sum + imageLoad(outputImage, dst) * (1.0 - sum.a);
                }
                else if (color.a < -1.0)
                    c = textureLod(camera, (vec2(p) + 0.5) / vec2(rect.zw), 0.0);
                else if (color.a < 0.0)
                    c = textureLod(scene, (vec2(p) + 0.5) / vec2(rect.zw), 0.0);
                else
                {
                    if (bevel > 0)
                    {
                        c.rgb *= mix(1.13, 0.87, float(p.y) / float(rect.w));
                        if (p.x < bevel || p.y < bevel) c.rgb += 0.055;
                        if (p.x >= rect.z - bevel || p.y >= rect.w - bevel) c.rgb *= 0.32;
                    }
                    if (c.a < 1.0)
                    {
                        vec4 dstColor = imageLoad(outputImage, dst);
                        c = vec4(c.rgb * c.a, c.a) + dstColor * (1.0 - c.a);
                    }
                }
                imageStore(outputImage, dst, c);
            }
        )";

        struct Params
        {
            Rect rect;
            math::float32x4 color;
            int bevel;
            int offset, width, height;
            math::float32x4 segment;
            u32 mask[16];
        };
        static_assert(sizeof(Params) == 128);

        void check(VkResult result)
        {
            if (result != VK_SUCCESS)
                MANGO_EXCEPTION("[canvas] Vulkan error {}", int(result));
        }

        void barrier(VkCommandBuffer cmd, VkPipelineStageFlags src, VkAccessFlags writes)
        {
            VkMemoryBarrier memory { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
            memory.srcAccessMask = writes;
            memory.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
            vkCmdPipelineBarrier(cmd, src, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                0, 1, &memory, 0, nullptr, 0, nullptr);
        }
    }

    void Canvas::loadIcons(const filesystem::Path& data, std::span<const char* const> icons)
    {
        const image::Format format(32, image::Format::UNORM, image::Format::RGBA, 8, 8, 8, 8);
        // Keep a valid descriptor on canvases without controls (external monitor).
        std::vector<u32> pixels(1, 0);
        for (const char* name : icons)
        {
            Icon icon {};
            try
            {
                image::Bitmap bitmap(filesystem::File(data, name), format);
                icon = { int(pixels.size()), bitmap.width, bitmap.height };
                for (int y = 0; y < bitmap.height; ++y)
                {
                    const u32* row = bitmap.address<u32>(0, y);
                    pixels.insert(pixels.end(), row, row + bitmap.width);
                }
            }
            catch (const std::exception& e)
            {
                printLine(Print::Warning, "[ui] Icon '{}': {}", name, e.what());
                icon = {};
            }
            m_icons.push_back(icon);
        }

        auto& allocator = m_device.allocator;
        const size_t bytes = pixels.size() * sizeof(u32);
        m_pixels = allocator.createBuffer(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
            vulkan::MemoryUsage::Upload, true);
        if (!m_pixels.mapped)
            MANGO_EXCEPTION("[canvas] Failed to allocate icon buffer");
        std::memcpy(m_pixels.mapped, pixels.data(), bytes);
        allocator.flush(m_pixels.allocation, 0, bytes);
    }

    Canvas::Canvas(Device device, const filesystem::Path& data, std::span<const char* const> icons)
        : m_device(device)
    {
        const VkDevice vk = device.logical;
        vulkan::Compiler compiler;
        auto code = compiler.compile(shader, vulkan::ShaderStage::Compute);
        if (!code)
            MANGO_EXCEPTION("[canvas] {}", code.log);

        VkDescriptorSetLayoutBinding bindings[] =
        {
            { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
            { 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT },
            { 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
            { 3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
        };
        VkDescriptorSetLayoutCreateInfo layout { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
        layout.bindingCount = std::size(bindings);
        layout.pBindings = bindings;
        check(vkCreateDescriptorSetLayout(vk, &layout, nullptr, &m_layout));

        VkDescriptorPoolSize sizes[] =
        {
            { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 },
            { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1 },
            { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 },
        };
        VkDescriptorPoolCreateInfo pool { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
        pool.maxSets = 1;
        pool.poolSizeCount = std::size(sizes);
        pool.pPoolSizes = sizes;
        check(vkCreateDescriptorPool(vk, &pool, nullptr, &m_pool));

        VkDescriptorSetAllocateInfo alloc { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        alloc.descriptorPool = m_pool;
        alloc.descriptorSetCount = 1;
        alloc.pSetLayouts = &m_layout;
        check(vkAllocateDescriptorSets(vk, &alloc, &m_set));

        VkSamplerCreateInfo sampler { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
        sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
        sampler.addressModeU = sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        check(vkCreateSampler(vk, &sampler, nullptr, &m_sampler));

        VkPushConstantRange range { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Params) };
        VkPipelineLayoutCreateInfo info { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
        info.setLayoutCount = 1;
        info.pSetLayouts = &m_layout;
        info.pushConstantRangeCount = 1;
        info.pPushConstantRanges = &range;
        check(vkCreatePipelineLayout(vk, &info, nullptr, &m_pipelineLayout));

        VkComputePipelineCreateInfo pipeline { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
        pipeline.layout = m_pipelineLayout;
        pipeline.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        pipeline.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pipeline.stage.module = vulkan::Compiler::createShaderModule(vk, code);
        pipeline.stage.pName = "main";
        auto result = vkCreateComputePipelines(vk, VK_NULL_HANDLE, 1, &pipeline, nullptr, &m_pipeline);
        vkDestroyShaderModule(vk, pipeline.stage.module, nullptr);
        check(result);

        loadIcons(data, icons);
        VkDescriptorBufferInfo buffer { m_pixels.buffer, 0, VK_WHOLE_SIZE };
        VkWriteDescriptorSet write { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        write.dstSet = m_set;
        write.dstBinding = 2;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.pBufferInfo = &buffer;
        vkUpdateDescriptorSets(vk, 1, &write, 0, nullptr);
    }

    Canvas::~Canvas()
    {
        const VkDevice vk = m_device.logical;
        vkDeviceWaitIdle(vk);
        vkDestroyPipeline(vk, m_pipeline, nullptr);
        vkDestroyPipelineLayout(vk, m_pipelineLayout, nullptr);
        vkDestroyDescriptorPool(vk, m_pool, nullptr);
        vkDestroyDescriptorSetLayout(vk, m_layout, nullptr);
        vkDestroySampler(vk, m_sampler, nullptr);
        m_device.allocator.destroyBuffer(m_pixels);
    }

    bool Canvas::begin(VkCommandBuffer cmd, VkExtent2D extent, VkImageView scene, VkImageView camera)
    {
        auto vk = m_device.logical;
        const bool resized = !m_target || extent.width != target().extent().width ||
                            extent.height != target().extent().height;
        if (!camera)
            camera = scene;
        if (resized || scene != m_scene || camera != m_camera)
        {
            vkDeviceWaitIdle(vk);
            if (resized)
            {
                m_target = std::make_unique<vulkan::RenderTarget>(vulkan::RenderTarget::CreateInfo {
                    vk, &m_device.allocator, m_device.queue,
                    m_device.queueFamily, vulkan::RenderTargetFormat::Float16, extent });
            }
            m_scene = scene;
            m_camera = camera;
            VkDescriptorImageInfo images[] =
            {
                { m_sampler, scene, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
                { VK_NULL_HANDLE, target().view(), VK_IMAGE_LAYOUT_GENERAL },
                { m_sampler, camera, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
            };
            VkWriteDescriptorSet writes[3] {};
            for (u32 i = 0; i < 3; ++i)
            {
                writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[i].dstSet = m_set;
                writes[i].dstBinding = i == 2 ? 3 : i;
                writes[i].descriptorCount = 1;
                writes[i].descriptorType = i == 1 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &images[i];
            }
            vkUpdateDescriptorSets(vk, 3, writes, 0, nullptr);
        }

        m_cmd = cmd;
        barrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_WRITE_BIT);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineLayout,
            0, 1, &m_set, 0, nullptr);
        draw({ 0, 0, int(extent.width), int(extent.height) }, math::float32x4 { 0.012f, 0.012f, 0.018f, 1 });
        return resized;
    }

    void Canvas::draw(Rect rect, math::float32x4 color, int bevel)
    {
        if (color.w <= 0.0f)
            return;
        color.w = std::min(float(color.w), 1.0f);
        dispatch(rect, color, bevel, {});
    }

    void Canvas::strip(Rect rect, std::span<const u8> cells,
                       std::span<const math::float32x4> palette, int gap)
    {
        if (rect.w <= 0 || rect.h <= 0 || cells.empty() || cells.size() > size_t(rect.w))
            return;

        const int stride = rect.w / int(cells.size());
        const int width = stride - std::clamp(gap, 0, stride - 1);
        // A 512-bit mask fits alongside the normal parameters in Vulkan's
        // guaranteed push constant space. All writes are disjoint, so only
        // the next canvas operation needs a barrier.
        constexpr int batch = 512;
        for (int first = 0; first < int(cells.size()); first += batch)
        {
            const int count = std::min(batch, int(cells.size()) - first);
            Rect r { rect.x + first * stride, rect.y, count * stride, rect.h };
            for (size_t i = 0; i < std::min<size_t>(palette.size(), 256); ++i)
            {
                if (palette[i].w <= 0)
                    continue;
                Params params { r, palette[i], -3, 0, stride, width, math::float32x4(0.0f), {} };
                bool used = false;
                for (int j = 0; j < count; ++j)
                {
                    if (cells[first + j] == i)
                    {
                        params.mask[j / 32] |= 1u << (j % 32);
                        used = true;
                    }
                }
                if (!used)
                    continue;
                vkCmdPushConstants(m_cmd, m_pipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params), &params);
                vkCmdDispatch(m_cmd, (r.w + 7) / 8, (r.h + 7) / 8, 1);
            }
        }
        barrier(m_cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT);
    }

    bool Canvas::icon(Rect rect, size_t index)
    {
        if (index >= m_icons.size() || m_icons[index].width <= 0 || m_icons[index].height <= 0)
            return false;
        dispatch(rect, math::float32x4(0.0f), 0, m_icons[index]);
        return true;
    }

    void Canvas::axis(Rect rect, math::float32x4 color, float x, float y)
    {
        const float unit = rect.w / 96.0f;
        dispatch(rect, color, -1, {}, math::float32x4 { x * unit * 30, y * unit * 30, unit, unit * 3.5f });
    }

    void Canvas::dispatch(Rect rect, math::float32x4 color, int bevel, Icon icon, math::float32x4 segment)
    {
        if (rect.w <= 0 || rect.h <= 0)
            return;
        const Params params { rect, color, bevel, icon.offset, icon.width, icon.height, segment, {} };
        vkCmdPushConstants(m_cmd, m_pipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params), &params);
        vkCmdDispatch(m_cmd, (rect.w + 7) / 8, (rect.h + 7) / 8, 1);
        barrier(m_cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT);
    }

    void Canvas::atlas(Rect destination, Rect source)
    {
        if (source.w <= 0 || source.h <= 0)
            return;
        dispatch(destination.fit(source.w, source.h), math::float32x4(0.0f), -2, {},
                 math::float32x4 { float(source.x), float(source.y), float(source.w), float(source.h) });
    }

    void Canvas::preview(Rect rect, VkExtent2D source, bool camera)
    {
        dispatch(rect.fit(int(source.width), int(source.height)),
                 math::float32x4 { 0, 0, 0, camera ? -2.0f : -1.0f }, 0, {});
    }
}
