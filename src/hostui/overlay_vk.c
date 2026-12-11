/* The settings overlay's Vulkan pass (Phase 6): the picture overlay.c draws,
 * uploaded when it changes and drawn over the presented image as one
 * blended full-screen triangle, sampled nearest (4x pixel for pixel at
 * 3840x2160). Called by the toolkit's presenter (fb_present_vulkan.c) on its
 * thread, inside its command buffer, with the target in
 * COLOR_ATTACHMENT_OPTIMAL and no rendering begun.
 */
#include <stdio.h>
#include <string.h>

#include "overlay.h"
#include "overlay_vulkan.h"
#include "d3d/nv2a_vk_core.h"
#include "d3d/nv2a_vk_glsl.h"

#define RING 4   /* staging buffers: one is never reused while a frame may read it */

static const char s_vs[] =
    "#version 450\n"
    "layout(location = 0) out vec2 uv;\n"
    "void main() {\n"
    "    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);\n"
    "    uv = p;\n"
    "    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";
static const char s_fs[] =
    "#version 450\n"
    "layout(set = 0, binding = 0) uniform sampler2D picture;\n"
    "layout(location = 0) in vec2 uv;\n"
    "layout(location = 0) out vec4 colour;\n"
    "void main() { colour = texture(picture, uv); }\n";

static struct {
    int tried, ok;
    const struct nvk_core *C;
    VkSampler sampler;
    VkDescriptorSetLayout dsl;
    VkPipelineLayout pl;
    VkDescriptorPool pool;
    VkDescriptorSet ds;
    VkShaderModule vs, fs;
    VkPipeline pso;
    VkFormat pso_fmt;
    struct nvk_image img;
    struct nvk_buffer staging[RING];
    unsigned next, gen;
} O;

static VkShaderModule module(enum nvk_stage st, const char *src)
{
    char err[1024];
    const uint32_t *w;
    size_t n;
    int compiled;
    VkShaderModuleCreateInfo ci;
    VkShaderModule m = VK_NULL_HANDLE;

    if (!nvk_glsl_spirv(st, src, &w, &n, &compiled, err, sizeof err)) {
        fprintf(stderr, "[OVERLAY] shader: %s\n", err);
        return VK_NULL_HANDLE;
    }
    memset(&ci, 0, sizeof ci);
    ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ci.codeSize = n * 4;
    ci.pCode = w;
    if (vkCreateShaderModule(O.C->dev, &ci, NULL, &m) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    return m;
}

static int init(const struct nvk_core *C)
{
    VkSamplerCreateInfo si;
    VkDescriptorSetLayoutBinding b;
    VkDescriptorSetLayoutCreateInfo dl;
    VkPipelineLayoutCreateInfo pli;
    VkDescriptorPoolSize ps;
    VkDescriptorPoolCreateInfo pi;
    VkDescriptorSetAllocateInfo ai;
    VkDescriptorImageInfo ii;
    VkWriteDescriptorSet wr;
    int i;

    O.C = C;
    memset(&si, 0, sizeof si);
    si.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(C->dev, &si, NULL, &O.sampler) != VK_SUCCESS)
        return 0;
    memset(&b, 0, sizeof b);
    b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    b.descriptorCount = 1;
    b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    memset(&dl, 0, sizeof dl);
    dl.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dl.bindingCount = 1;
    dl.pBindings = &b;
    if (vkCreateDescriptorSetLayout(C->dev, &dl, NULL, &O.dsl) != VK_SUCCESS)
        return 0;
    memset(&pli, 0, sizeof pli);
    pli.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &O.dsl;
    if (vkCreatePipelineLayout(C->dev, &pli, NULL, &O.pl) != VK_SUCCESS)
        return 0;
    ps.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    ps.descriptorCount = 1;
    memset(&pi, 0, sizeof pi);
    pi.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pi.maxSets = 1;
    pi.poolSizeCount = 1;
    pi.pPoolSizes = &ps;
    if (vkCreateDescriptorPool(C->dev, &pi, NULL, &O.pool) != VK_SUCCESS)
        return 0;
    memset(&ai, 0, sizeof ai);
    ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    ai.descriptorPool = O.pool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &O.dsl;
    if (vkAllocateDescriptorSets(C->dev, &ai, &O.ds) != VK_SUCCESS)
        return 0;
    if (!nvk_image_new(&O.img, VK_FORMAT_R8G8B8A8_UNORM, OVERLAY_W, OVERLAY_H, 1,
                       VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                       VK_IMAGE_ASPECT_COLOR_BIT))
        return 0;
    for (i = 0; i < RING; i++)
        if (!nvk_buffer_new(&O.staging[i], (VkDeviceSize)OVERLAY_W * OVERLAY_H * 4,
                            VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                            0) || !O.staging[i].map)
            return 0;
    memset(&ii, 0, sizeof ii);
    ii.sampler = O.sampler;
    ii.imageView = O.img.view;
    ii.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    memset(&wr, 0, sizeof wr);
    wr.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    wr.dstSet = O.ds;
    wr.descriptorCount = 1;
    wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    wr.pImageInfo = &ii;
    vkUpdateDescriptorSets(C->dev, 1, &wr, 0, NULL);
    O.vs = module(NVK_STAGE_VERTEX, s_vs);
    O.fs = module(NVK_STAGE_FRAGMENT, s_fs);
    return O.vs && O.fs;
}

static VkPipeline pipeline(VkFormat fmt)
{
    VkPipelineShaderStageCreateInfo ss[2];
    VkPipelineVertexInputStateCreateInfo vi;
    VkPipelineInputAssemblyStateCreateInfo ia;
    VkPipelineViewportStateCreateInfo vp;
    VkPipelineRasterizationStateCreateInfo rs;
    VkPipelineMultisampleStateCreateInfo ms;
    VkPipelineColorBlendAttachmentState cba;
    VkPipelineColorBlendStateCreateInfo cb;
    VkPipelineDynamicStateCreateInfo dy;
    VkPipelineRenderingCreateInfo pr;
    VkGraphicsPipelineCreateInfo gp;
    static const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};

    if (O.pso && O.pso_fmt == fmt)
        return O.pso;
    if (O.pso) {
        vkDeviceWaitIdle(O.C->dev);         /* a new swapchain format: rare */
        vkDestroyPipeline(O.C->dev, O.pso, NULL);
        O.pso = VK_NULL_HANDLE;
    }
    memset(ss, 0, sizeof ss);
    ss[0].sType = ss[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    ss[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    ss[0].module = O.vs;
    ss[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    ss[1].module = O.fs;
    ss[0].pName = ss[1].pName = "main";
    memset(&vi, 0, sizeof vi);
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    memset(&ia, 0, sizeof ia);
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    memset(&vp, 0, sizeof vp);
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = vp.scissorCount = 1;
    memset(&rs, 0, sizeof rs);
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1.0f;
    memset(&ms, 0, sizeof ms);
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    memset(&cba, 0, sizeof cba);
    cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
                       | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    cba.blendEnable = VK_TRUE;
    cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cba.colorBlendOp = VK_BLEND_OP_ADD;
    /* coverage into alpha: over an HDR frame the presenter draws this onto a
     * cleared image and encodes it over the frame by that alpha */
    cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cba.alphaBlendOp = VK_BLEND_OP_ADD;
    memset(&cb, 0, sizeof cb);
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;
    memset(&dy, 0, sizeof dy);
    dy.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dy.dynamicStateCount = 2;
    dy.pDynamicStates = dyn;
    memset(&pr, 0, sizeof pr);
    pr.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    pr.colorAttachmentCount = 1;
    pr.pColorAttachmentFormats = &fmt;
    memset(&gp, 0, sizeof gp);
    gp.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gp.pNext = &pr;
    gp.stageCount = 2;
    gp.pStages = ss;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dy;
    gp.layout = O.pl;
    if (vkCreateGraphicsPipelines(O.C->dev, VK_NULL_HANDLE, 1, &gp, NULL, &O.pso) != VK_SUCCESS)
        O.pso = VK_NULL_HANDLE;
    O.pso_fmt = fmt;
    return O.pso;
}

void xbox_OverlayVulkanDraw(const struct nvk_core *C, VkCommandBuffer cb, VkImageView view,
                            uint32_t w, uint32_t h, VkFormat fmt, uint32_t images)
{
    struct nvk_buffer *st;
    VkRenderingAttachmentInfo att;
    VkRenderingInfo ri;
    VkViewport vp;
    VkRect2D sc;
    VkPipeline p;

    (void)images;
    if (!O.tried) {
        O.tried = 1;
        O.ok = init(C);
        if (!O.ok)
            fprintf(stderr, "[OVERLAY] Vulkan setup failed: no overlay\n");
    }
    if (!O.ok || !(p = pipeline(fmt)))
        return;

    /* A new picture: through the next staging buffer of the ring. */
    st = &O.staging[O.next];
    if (overlay_picture(st->map, &O.gen)) {
        VkBufferImageCopy r;
        memset(&r, 0, sizeof r);
        r.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        r.imageSubresource.layerCount = 1;
        r.imageExtent.width = OVERLAY_W;
        r.imageExtent.height = OVERLAY_H;
        r.imageExtent.depth = 1;
        nvk_image_to(cb, &O.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdCopyBufferToImage(cb, st->buf, O.img.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
        O.next = (O.next + 1) % RING;
    }
    nvk_image_to(cb, &O.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    memset(&att, 0, sizeof att);
    att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    att.imageView = view;
    att.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    memset(&ri, 0, sizeof ri);
    ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    ri.renderArea.extent.width = w;
    ri.renderArea.extent.height = h;
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &att;
    vkCmdBeginRendering(cb, &ri);
    memset(&vp, 0, sizeof vp);
    vp.width = (float)w;
    vp.height = (float)h;
    vp.maxDepth = 1.0f;
    sc.offset.x = sc.offset.y = 0;
    sc.extent.width = w;
    sc.extent.height = h;
    vkCmdSetViewport(cb, 0, 1, &vp);
    vkCmdSetScissor(cb, 0, 1, &sc);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, O.pl, 0, 1, &O.ds, 0, NULL);
    vkCmdDraw(cb, 3, 1, 0, 0);
    vkCmdEndRendering(cb);
}
