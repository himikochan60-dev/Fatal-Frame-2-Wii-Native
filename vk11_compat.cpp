// Dynamic rendering dan synchronization2 ditiru dengan render pass Vulkan 1.0/1.1.
#define UC_VK11_IMPL
#include "vk11_compat.h"
#include <algorithm>
#include <map>
#include <mutex>
#include <vector>

namespace {
struct View { VkImage image; VkFormat format; };
struct Attach {
    VkFormat format;
    VkAttachmentLoadOp load;
    VkAttachmentStoreOp store;
    VkImageLayout layout;
};
std::mutex lock_;
std::map<VkImage, VkSampleCountFlagBits> images_;
std::map<VkImageView, View> views_;
std::map<std::vector<uint64_t>, VkRenderPass> passes_;
std::map<std::vector<uint64_t>, VkFramebuffer> framebuffers_;   // kunci: pass, lebar, tinggi, view...

VkImageLayout layout11(VkImageLayout l, bool depth) {
    switch (int(l)) {
    case VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL:
        return depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    case VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL:
        return depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    case VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL:
    case VK_IMAGE_LAYOUT_STENCIL_ATTACHMENT_OPTIMAL:
        return VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    case VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL:
    case VK_IMAGE_LAYOUT_STENCIL_READ_ONLY_OPTIMAL:
        return VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    default:
        return l;
    }
}

// colors: format UNDEFINED = slot kosong.  resolves: sejajar dengan colors.  Dipanggil dengan lock_.
VkRenderPass render_pass(VkDevice device, const std::vector<Attach>& colors, const std::vector<Attach>& resolves,
                         const Attach& depth, VkSampleCountFlagBits samples) {
    std::vector<uint64_t> key{uint64_t(colors.size()), uint64_t(samples)};
    auto add = [&](const Attach& a) {
        key.insert(key.end(), {uint64_t(a.format), uint64_t(a.load), uint64_t(a.store), uint64_t(a.layout)});
    };
    for (auto& a : colors) add(a);
    for (auto& a : resolves) add(a);
    add(depth);
    auto found = passes_.find(key);
    if (found != passes_.end()) return found->second;

    std::vector<VkAttachmentDescription> list;
    auto describe = [&](const Attach& a, VkSampleCountFlagBits count) {
        VkAttachmentReference ref{VK_ATTACHMENT_UNUSED, VK_IMAGE_LAYOUT_UNDEFINED};
        if (a.format == VK_FORMAT_UNDEFINED) return ref;
        VkAttachmentDescription d{};
        d.format = a.format;
        d.samples = count;
        d.loadOp = d.stencilLoadOp = a.load;
        d.storeOp = d.stencilStoreOp = a.store;
        d.initialLayout = d.finalLayout = a.layout;
        ref = {uint32_t(list.size()), a.layout};
        list.push_back(d);
        return ref;
    };
    std::vector<VkAttachmentReference> color_refs, resolve_refs;
    for (auto& a : colors) color_refs.push_back(describe(a, samples));
    bool any_resolve = false;
    for (auto& a : resolves) {
        resolve_refs.push_back(describe(a, VK_SAMPLE_COUNT_1_BIT));
        any_resolve |= a.format != VK_FORMAT_UNDEFINED;
    }
    const VkAttachmentReference depth_ref = describe(depth, samples);
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = uint32_t(color_refs.size());
    subpass.pColorAttachments = color_refs.data();
    subpass.pResolveAttachments = any_resolve ? resolve_refs.data() : nullptr;
    subpass.pDepthStencilAttachment = depth.format != VK_FORMAT_UNDEFINED ? &depth_ref : nullptr;
    VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    info.attachmentCount = uint32_t(list.size());
    info.pAttachments = list.data();
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    VkRenderPass pass = VK_NULL_HANDLE;
    if (vkCreateRenderPass(device, &info, nullptr, &pass) != VK_SUCCESS) return VK_NULL_HANDLE;
    passes_.emplace(key, pass);
    return pass;
}

// VkCommandBuffer tidak membawa device: renderer hanya punya satu.
VkDevice device_ = VK_NULL_HANDLE;
thread_local bool began_ = false;

VkPipelineStageFlags stages(VkPipelineStageFlags2 s, VkPipelineStageFlags none) {
    VkPipelineStageFlags out = VkPipelineStageFlags(s & 0xFFFFFFFFull);
    if (s & (VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_RESOLVE_BIT | VK_PIPELINE_STAGE_2_BLIT_BIT |
             VK_PIPELINE_STAGE_2_CLEAR_BIT))
        out |= VK_PIPELINE_STAGE_TRANSFER_BIT;
    if (s & (VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT | VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT))
        out |= VK_PIPELINE_STAGE_VERTEX_INPUT_BIT;
    if (s & VK_PIPELINE_STAGE_2_PRE_RASTERIZATION_SHADERS_BIT) out |= VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
    return out ? out : none;
}
VkAccessFlags access(VkAccessFlags2 a) {
    VkAccessFlags out = VkAccessFlags(a & 0xFFFFFFFFull);
    if (a & (VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT)) out |= VK_ACCESS_SHADER_READ_BIT;
    if (a & VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT) out |= VK_ACCESS_SHADER_WRITE_BIT;
    return out;
}
}  // namespace

VkResult uc11_CreateImage(VkDevice d, const VkImageCreateInfo* info, const VkAllocationCallbacks* a, VkImage* out) {
    const VkResult r = vkCreateImage(d, info, a, out);
    std::lock_guard guard(lock_);
    device_ = d;
    if (r == VK_SUCCESS) images_[*out] = info->samples;
    return r;
}
void uc11_DestroyImage(VkDevice d, VkImage image, const VkAllocationCallbacks* a) {
    { std::lock_guard guard(lock_); images_.erase(image); }
    vkDestroyImage(d, image, a);
}
VkResult uc11_CreateImageView(VkDevice d, const VkImageViewCreateInfo* info, const VkAllocationCallbacks* a, VkImageView* out) {
    const VkResult r = vkCreateImageView(d, info, a, out);
    std::lock_guard guard(lock_);
    device_ = d;
    if (r == VK_SUCCESS) views_[*out] = {info->image, info->format};
    return r;
}
void uc11_DestroyImageView(VkDevice d, VkImageView view, const VkAllocationCallbacks* a) {
    {
        std::lock_guard guard(lock_);
        for (auto it = framebuffers_.begin(); it != framebuffers_.end();) {
            if (std::find(it->first.begin() + 3, it->first.end(), uint64_t(view)) != it->first.end()) {
                vkDestroyFramebuffer(d, it->second, nullptr);
                it = framebuffers_.erase(it);
            } else {
                ++it;
            }
        }
        views_.erase(view);
    }
    vkDestroyImageView(d, view, a);
}
void uc11_DestroyDevice(VkDevice d, const VkAllocationCallbacks* a) {
    {
        std::lock_guard guard(lock_);
        for (auto& f : framebuffers_) vkDestroyFramebuffer(d, f.second, nullptr);
        for (auto& p : passes_) vkDestroyRenderPass(d, p.second, nullptr);
        framebuffers_.clear();
        passes_.clear();
        views_.clear();
        images_.clear();
        device_ = VK_NULL_HANDLE;
    }
    vkDestroyDevice(d, a);
}

VkResult uc11_CreateGraphicsPipelines(VkDevice d, VkPipelineCache cache, uint32_t count,
                                      const VkGraphicsPipelineCreateInfo* infos, const VkAllocationCallbacks* a,
                                      VkPipeline* out) {
    std::vector<VkGraphicsPipelineCreateInfo> copy(infos, infos + count);
    for (auto& info : copy) {
        if (info.renderPass) continue;
        auto* next = static_cast<const VkBaseInStructure*>(info.pNext);
        while (next && next->sType != VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO) next = next->pNext;
        if (!next) continue;
        auto* r = reinterpret_cast<const VkPipelineRenderingCreateInfo*>(next);
        const auto plain = [](VkFormat f, VkImageLayout l) {
            return Attach{f, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE, l};
        };
        std::vector<Attach> colors, resolves;
        for (uint32_t i = 0; i < r->colorAttachmentCount; ++i) {
            colors.push_back(plain(r->pColorAttachmentFormats[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL));
            resolves.push_back(plain(VK_FORMAT_UNDEFINED, VK_IMAGE_LAYOUT_UNDEFINED));
        }
        const auto samples = info.pMultisampleState ? info.pMultisampleState->rasterizationSamples : VK_SAMPLE_COUNT_1_BIT;
        std::lock_guard guard(lock_);
        info.renderPass = render_pass(d, colors, resolves,
            plain(r->depthAttachmentFormat, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL), samples);
        info.subpass = 0;
    }
    return vkCreateGraphicsPipelines(d, cache, count, copy.data(), a, out);
}

void uc11_CmdBeginRendering(VkCommandBuffer cmd, const VkRenderingInfo* info) {
    std::lock_guard guard(lock_);
    std::vector<Attach> colors, resolves;
    std::vector<VkImageView> color_views, resolve_views;
    std::vector<VkClearValue> color_clears, resolve_clears;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    const auto sample_of = [](VkImageView v) {
        auto view = views_.find(v);
        if (view == views_.end()) return VK_SAMPLE_COUNT_1_BIT;
        auto image = images_.find(view->second.image);   // gambar swapchain tidak tercatat: 1 sample
        return image == images_.end() ? VK_SAMPLE_COUNT_1_BIT : image->second;
    };
    const Attach none{VK_FORMAT_UNDEFINED, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
                      VK_IMAGE_LAYOUT_UNDEFINED};
    for (uint32_t i = 0; i < info->colorAttachmentCount; ++i) {
        const auto& c = info->pColorAttachments[i];
        Attach color = none, resolve = none;
        if (c.imageView) {
            color = {views_[c.imageView].format, c.loadOp, c.storeOp, layout11(c.imageLayout, false)};
            samples = sample_of(c.imageView);
            color_views.push_back(c.imageView);
            color_clears.push_back(c.clearValue);
        }
        if (c.imageView && c.resolveMode != VK_RESOLVE_MODE_NONE && c.resolveImageView) {
            resolve = {views_[c.resolveImageView].format, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE,
                       layout11(c.resolveImageLayout, false)};
            resolve_views.push_back(c.resolveImageView);
            resolve_clears.push_back(VkClearValue{});
        }
        colors.push_back(color);
        resolves.push_back(resolve);
    }
    Attach depth = none;
    const auto* z = info->pDepthAttachment;   // resolve depth tidak ada di render pass 1.0: diabaikan
    if (z && z->imageView) {
        depth = {views_[z->imageView].format, z->loadOp, z->storeOp, layout11(z->imageLayout, true)};
        samples = sample_of(z->imageView);
    }
    const VkRenderPass pass = render_pass(device_, colors, resolves, depth, samples);
    began_ = false;
    if (!pass) return;

    std::vector<VkImageView> attachments = color_views;
    attachments.insert(attachments.end(), resolve_views.begin(), resolve_views.end());
    std::vector<VkClearValue> clears = color_clears;
    clears.insert(clears.end(), resolve_clears.begin(), resolve_clears.end());
    if (depth.format != VK_FORMAT_UNDEFINED) {
        attachments.push_back(z->imageView);
        clears.push_back(z->clearValue);
    }
    const uint32_t width = info->renderArea.offset.x + info->renderArea.extent.width;
    const uint32_t height = info->renderArea.offset.y + info->renderArea.extent.height;
    std::vector<uint64_t> key{uint64_t(pass), width, height};
    for (auto v : attachments) key.push_back(uint64_t(v));
    VkFramebuffer& framebuffer = framebuffers_[key];
    if (!framebuffer) {
        VkFramebufferCreateInfo f{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        f.renderPass = pass;
        f.attachmentCount = uint32_t(attachments.size());
        f.pAttachments = attachments.data();
        f.width = width;
        f.height = height;
        f.layers = 1;
        if (vkCreateFramebuffer(device_, &f, nullptr, &framebuffer) != VK_SUCCESS) return;
    }
    VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    begin.renderPass = pass;
    begin.framebuffer = framebuffer;
    begin.renderArea = info->renderArea;
    begin.clearValueCount = uint32_t(clears.size());
    begin.pClearValues = clears.data();
    vkCmdBeginRenderPass(cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
    began_ = true;
}
void uc11_CmdEndRendering(VkCommandBuffer cmd) {
    if (began_) vkCmdEndRenderPass(cmd);
    began_ = false;
}

void uc11_CmdPipelineBarrier2(VkCommandBuffer cmd, const VkDependencyInfo* dep) {
    VkPipelineStageFlags2 src = 0, dst = 0;
    std::vector<VkMemoryBarrier> memory;
    std::vector<VkBufferMemoryBarrier> buffers;
    std::vector<VkImageMemoryBarrier> images;
    for (uint32_t i = 0; i < dep->memoryBarrierCount; ++i) {
        const auto& b = dep->pMemoryBarriers[i];
        src |= b.srcStageMask; dst |= b.dstStageMask;
        memory.push_back({VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, access(b.srcAccessMask), access(b.dstAccessMask)});
    }
    for (uint32_t i = 0; i < dep->bufferMemoryBarrierCount; ++i) {
        const auto& b = dep->pBufferMemoryBarriers[i];
        src |= b.srcStageMask; dst |= b.dstStageMask;
        buffers.push_back({VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, nullptr, access(b.srcAccessMask), access(b.dstAccessMask),
                           b.srcQueueFamilyIndex, b.dstQueueFamilyIndex, b.buffer, b.offset, b.size});
    }
    for (uint32_t i = 0; i < dep->imageMemoryBarrierCount; ++i) {
        const auto& b = dep->pImageMemoryBarriers[i];
        src |= b.srcStageMask; dst |= b.dstStageMask;
        const bool depth = b.subresourceRange.aspectMask & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT);
        images.push_back({VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, access(b.srcAccessMask), access(b.dstAccessMask),
                          layout11(b.oldLayout, depth), layout11(b.newLayout, depth), b.srcQueueFamilyIndex,
                          b.dstQueueFamilyIndex, b.image, b.subresourceRange});
    }
    vkCmdPipelineBarrier(cmd, stages(src, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT), stages(dst, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT),
                         dep->dependencyFlags, uint32_t(memory.size()), memory.data(), uint32_t(buffers.size()),
                         buffers.data(), uint32_t(images.size()), images.data());
}

VkResult uc11_QueueSubmit2(VkQueue queue, uint32_t count, const VkSubmitInfo2* submits, VkFence fence) {
    struct Data {
        std::vector<VkSemaphore> wait, signal;
        std::vector<VkPipelineStageFlags> wait_stage;
        std::vector<VkCommandBuffer> commands;
    };
    std::vector<Data> data(count);
    std::vector<VkSubmitInfo> old(count, {VK_STRUCTURE_TYPE_SUBMIT_INFO});
    for (uint32_t i = 0; i < count; ++i) {
        const auto& s = submits[i];
        auto& d = data[i];
        for (uint32_t j = 0; j < s.waitSemaphoreInfoCount; ++j) {
            d.wait.push_back(s.pWaitSemaphoreInfos[j].semaphore);
            d.wait_stage.push_back(stages(s.pWaitSemaphoreInfos[j].stageMask, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT));
        }
        for (uint32_t j = 0; j < s.commandBufferInfoCount; ++j) d.commands.push_back(s.pCommandBufferInfos[j].commandBuffer);
        for (uint32_t j = 0; j < s.signalSemaphoreInfoCount; ++j) d.signal.push_back(s.pSignalSemaphoreInfos[j].semaphore);
        old[i].waitSemaphoreCount = uint32_t(d.wait.size());
        old[i].pWaitSemaphores = d.wait.data();
        old[i].pWaitDstStageMask = d.wait_stage.data();
        old[i].commandBufferCount = uint32_t(d.commands.size());
        old[i].pCommandBuffers = d.commands.data();
        old[i].signalSemaphoreCount = uint32_t(d.signal.size());
        old[i].pSignalSemaphores = d.signal.data();
    }
    return vkQueueSubmit(queue, count, old.data(), fence);
}

void uc11_CmdWriteTimestamp2(VkCommandBuffer cmd, VkPipelineStageFlags2 stage, VkQueryPool pool, uint32_t query) {
    VkPipelineStageFlags s = stages(stage, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT);
    s &= ~s + 1;   // harus satu bit
    vkCmdWriteTimestamp(cmd, VkPipelineStageFlagBits(s), pool, query);
}
