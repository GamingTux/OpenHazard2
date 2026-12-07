/*
===========================================================================
This file is part of the port of Star Trek: Voyager -- Elite Force II, whose
engine descends from id Tech 3 through OpenMoHAA.

It is free software; you can redistribute it and/or modify it under the terms of
the GNU General Public License as published by the Free Software Foundation;
either version 2 of the License, or (at your option) any later version.

It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
PURPOSE.  See the GNU General Public License, COPYING.txt at the repository
root, for more details.
===========================================================================
*/
// SPDX-License-Identifier: GPL-2.0-or-later
// Modified 2026-10-04 for this port; the changes are listed in PROVENANCE.tsv.
/*
===========================================================================
This file is part of the port of Star Trek: Voyager -- Elite Force II, whose
engine descends from id Tech 3 through OpenMoHAA.

It is free software; you can redistribute it and/or modify it under the terms of
the GNU General Public License as published by the Free Software Foundation;
either version 2 of the License, or (at your option) any later version.

It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
PURPOSE.  See the GNU General Public License, COPYING.txt at the repository
root, for more details.
===========================================================================
*/
// SPDX-License-Identifier: GPL-2.0-or-later
#include "vk_local.h"
#include "tr_local.h"

#include <stdlib.h>
#include <string.h>

/* retail's target is 24-bit depth with an 8-bit stencil (the shadow volumes
   count stencil), so the combined format is asked for first; a depth-only pick
   leaves stencilBits 0 and the whole volume path stands down */
static const VkFormat vk_depthFormats[] = {
	VK_FORMAT_D24_UNORM_S8_UINT,
	VK_FORMAT_D32_SFLOAT_S8_UINT,
	VK_FORMAT_D32_SFLOAT,
	VK_FORMAT_D16_UNORM
};

static qboolean VK_Target_HasStencil( VkFormat format )
{
	return ( format == VK_FORMAT_D24_UNORM_S8_UINT
			 || format == VK_FORMAT_D32_SFLOAT_S8_UINT ) ? qtrue : qfalse;
}

static qboolean VK_Target_DepthOk( VkFormat format )
{
	VkFormatProperties props;

	memset( &props, 0, sizeof( props ) );
	qvk.GetPhysicalDeviceFormatProperties( vk.physicalDevice, format, &props );

	return ( props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT ) ? qtrue : qfalse;
}

static void VK_Target_PickDepth( void )
{
	size_t i;

	for ( i = 0; i < sizeof( vk_depthFormats ) / sizeof( vk_depthFormats[0] ); i++ ) {
		if ( VK_Target_DepthOk( vk_depthFormats[i] ) ) {
			vk.depthFormat = vk_depthFormats[i];
			vkConfig.stencilBits = VK_Target_HasStencil( vk.depthFormat ) ? 8 : 0;
			return;
		}
	}

	vk.depthFormat = VK_FORMAT_UNDEFINED;
	vkConfig.stencilBits = 0;
	VK_Guard_Hit( VK_GSITE_DEVICE, "no depth-stencil format", VK_ERROR_FORMAT_NOT_SUPPORTED );
}

/* The plane's readback arms at target creation, and both halves of the arm -- the
   image's TRANSFER_SRC usage and the pass's stencil STORE -- are fixed when the
   target is created, so a boot that arms it later gets no copy rather than a
   stale one. */

/* one frame in this many is copied and counted: a readback waits that frame's
   fence, so the row cannot ride every frame */


/* r_deferredClear: the swapchain pass's colour attachment opens with DONT_CARE
   and the clear moves to the first colour write of the frame (VK_DeferredClear_*).
   The pass is built once, so a change of the cvar takes a vid_restart; a pass
   built with the load op it names is never cleared by both paths. */
static qboolean VK_Target_DeferredClear( void )
{
	/* Default 0 (native TBDR LOAD_OP_CLEAR): on Broadcom VideoCore VII (Pi 5) and
	   modern desktop GPUs, render-pass LOAD_OP_CLEAR uses hardware fast-clear while
	   r_deferredClear 1 emits an in-pass vkCmdClearAttachments quad that breaks fast
	   clear and costs ~10-12 ms/frame at 1080p. */
	cvar_t	*cv = ri.Cvar_Get( "r_deferredClear", "0", 0 );

	return ( cv && cv->integer ) ? qtrue : qfalse;
}

static VkSampleCountFlagBits VK_Target_PickSamples( void )
{
	cvar_t *cv = r_ext_multisample ? r_ext_multisample
								   : ri.Cvar_Get( "r_ext_multisample", "2", CVAR_ARCHIVE | CVAR_LATCH );
	int req = cv ? cv->integer : 0;
	VkSampleCountFlags avail;

	if ( req < 2 ) {
		return VK_SAMPLE_COUNT_1_BIT;
	}
	avail = vk.deviceProps.limits.framebufferColorSampleCounts
			& vk.deviceProps.limits.framebufferDepthSampleCounts;

	if ( vk.depthFormat != VK_FORMAT_UNDEFINED && VK_Target_HasStencil( vk.depthFormat ) ) {
		avail &= vk.deviceProps.limits.framebufferStencilSampleCounts;
	}

	if ( qvk.GetPhysicalDeviceImageFormatProperties && vk.physicalDevice != VK_NULL_HANDLE ) {
		VkImageFormatProperties fmtProps;
		if ( vk.swapchainFormat != VK_FORMAT_UNDEFINED ) {
			memset( &fmtProps, 0, sizeof( fmtProps ) );
			if ( qvk.GetPhysicalDeviceImageFormatProperties(
					vk.physicalDevice, vk.swapchainFormat, VK_IMAGE_TYPE_2D,
					VK_IMAGE_TILING_OPTIMAL,
					VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT,
					0, &fmtProps ) == VK_SUCCESS ) {
				avail &= fmtProps.sampleCounts;
			}
		}
		if ( vk.depthFormat != VK_FORMAT_UNDEFINED ) {
			memset( &fmtProps, 0, sizeof( fmtProps ) );
			if ( qvk.GetPhysicalDeviceImageFormatProperties(
					vk.physicalDevice, vk.depthFormat, VK_IMAGE_TYPE_2D,
					VK_IMAGE_TILING_OPTIMAL,
					VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
					0, &fmtProps ) == VK_SUCCESS ) {
				avail &= fmtProps.sampleCounts;
			}
		}
	}

	if ( req >= 8 && ( avail & VK_SAMPLE_COUNT_8_BIT ) ) return VK_SAMPLE_COUNT_8_BIT;
	if ( req >= 4 && ( avail & VK_SAMPLE_COUNT_4_BIT ) ) return VK_SAMPLE_COUNT_4_BIT;
	if ( req >= 2 && ( avail & VK_SAMPLE_COUNT_2_BIT ) ) return VK_SAMPLE_COUNT_2_BIT;
	return VK_SAMPLE_COUNT_1_BIT;
}

VkRenderPass VK_Target_MakePass( VkFormat colourFormat, VkImageLayout finalLayout, qboolean withDepth,
								 VkAttachmentLoadOp colourLoad, VkSampleCountFlagBits samples )
{
	VkAttachmentDescription attachments[3];
	VkAttachmentReference colourRef;
	VkAttachmentReference depthRef;
	VkAttachmentReference resolveRef;
	VkSubpassDescription subpass;
	VkSubpassDependency dependencies[2];
	VkRenderPassCreateInfo createInfo;
	VkRenderPass pass = VK_NULL_HANDLE;
	qboolean useMsaa = ( samples > VK_SAMPLE_COUNT_1_BIT ) ? qtrue : qfalse;
	uint32_t attachmentCount = 1;
	VkResult result;

	memset( &attachments, 0, sizeof( attachments ) );
	memset( &colourRef, 0, sizeof( colourRef ) );
	memset( &depthRef, 0, sizeof( depthRef ) );
	memset( &resolveRef, 0, sizeof( resolveRef ) );
	memset( &subpass, 0, sizeof( subpass ) );
	memset( &dependencies, 0, sizeof( dependencies ) );
	memset( &createInfo, 0, sizeof( createInfo ) );

	attachments[0].format = colourFormat;
	attachments[0].samples = samples;
	attachments[0].loadOp = colourLoad;
	/* When MSAA is active, attachment 0 is a transient on-chip tile buffer resolved
	   at subpass end into attachment[resolveIdx] — STORE_OP_DONT_CARE avoids writing
	   4x color samples to RAM on VideoCore VII / TBDR GPUs. */
	attachments[0].storeOp = useMsaa ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
	attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	attachments[0].finalLayout = useMsaa ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : finalLayout;

	colourRef.attachment = 0;
	colourRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = 1;
	subpass.pColorAttachments = &colourRef;

	if ( withDepth && vk.depthFormat != VK_FORMAT_UNDEFINED ) {
		attachments[1].format = vk.depthFormat;
		attachments[1].samples = samples;
		attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		/* the volume pass counts stencil from zero, so the pass clears it and
		   keeps it for the draws between: retail's glClear(STENCIL) */
		attachments[1].stencilLoadOp = VK_Target_HasStencil( vk.depthFormat )
									   ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

		depthRef.attachment = 1;
		depthRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		subpass.pDepthStencilAttachment = &depthRef;
		attachmentCount = 2;
	}

	if ( useMsaa ) {
		uint32_t resolveIdx = attachmentCount;
		attachments[resolveIdx].format = colourFormat;
		attachments[resolveIdx].samples = VK_SAMPLE_COUNT_1_BIT;
		attachments[resolveIdx].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		attachments[resolveIdx].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		attachments[resolveIdx].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		attachments[resolveIdx].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		attachments[resolveIdx].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		attachments[resolveIdx].finalLayout = finalLayout;

		resolveRef.attachment = resolveIdx;
		resolveRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		subpass.pResolveAttachments = &resolveRef;
		attachmentCount++;
	}

	dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
	dependencies[0].dstSubpass = 0;
	dependencies[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
								   | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT
								   | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	dependencies[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
									| VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	dependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
								   | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT
								   | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT
									| VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
									| VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT
									| VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

	dependencies[1].srcSubpass = 0;
	dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
	dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
								   | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
									| VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	if ( finalLayout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR ) {
		/* Swapchain present synchronizes via renderSemaphore; avoid stalling
		   subsequent frame fragment/transfer work behind an external barrier. */
		dependencies[1].dstStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
		dependencies[1].dstAccessMask = 0;
	} else {
		dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
									   | VK_PIPELINE_STAGE_TRANSFER_BIT;
		dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT
										| VK_ACCESS_TRANSFER_READ_BIT;
	}

	createInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	createInfo.attachmentCount = attachmentCount;
	createInfo.pAttachments = attachments;
	createInfo.subpassCount = 1;
	createInfo.pSubpasses = &subpass;
	createInfo.dependencyCount = 2;
	createInfo.pDependencies = dependencies;

	result = qvk.CreateRenderPass( vk.device, &createInfo, NULL, &pass );
	if ( result != VK_SUCCESS ) {
		VK_Guard_Hit( VK_GSITE_SYNC, "vkCreateRenderPass", result );
		return VK_NULL_HANDLE;
	}

	return pass;
}

static qboolean VK_Target_MsaaColorCreate( void )
{
	VkImageCreateInfo createInfo;
	VkImageViewCreateInfo viewInfo;

	if ( vk.msaaSamples <= VK_SAMPLE_COUNT_1_BIT ) {
		return qtrue;
	}

	memset( &createInfo, 0, sizeof( createInfo ) );
	createInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	createInfo.imageType = VK_IMAGE_TYPE_2D;
	createInfo.format = vk.swapchainFormat;
	createInfo.extent.width = vk.swapchainExtent.width;
	createInfo.extent.height = vk.swapchainExtent.height;
	createInfo.extent.depth = 1;
	createInfo.mipLevels = 1;
	createInfo.arrayLayers = 1;
	createInfo.samples = vk.msaaSamples;
	createInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	createInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
					   | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
	createInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	createInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

	if ( !VK_Guard_Result( VK_GSITE_ALLOC, qvk.CreateImage( vk.device, &createInfo, NULL, &vk.msaaColorImage ),
						   "vkCreateImage(msaaColor)" ) ) {
		return qfalse;
	}

	if ( !VK_Memory_AllocImage( vk.msaaColorImage,
							   VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT
							   | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
							   &vk.msaaColorMemory ) ) {
		return qfalse;
	}

	memset( &viewInfo, 0, sizeof( viewInfo ) );
	viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	viewInfo.image = vk.msaaColorImage;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = vk.swapchainFormat;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.layerCount = 1;

	return VK_Guard_Result( VK_GSITE_ALLOC, qvk.CreateImageView( vk.device, &viewInfo, NULL, &vk.msaaColorView ),
							"vkCreateImageView(msaaColor)" );
}

static void VK_Target_MsaaColorDestroy( void )
{
	if ( vk.msaaColorView != VK_NULL_HANDLE && qvk.DestroyImageView ) {
		qvk.DestroyImageView( vk.device, vk.msaaColorView, NULL );
	}
	vk.msaaColorView = VK_NULL_HANDLE;

	if ( vk.msaaColorImage != VK_NULL_HANDLE && qvk.DestroyImage ) {
		qvk.DestroyImage( vk.device, vk.msaaColorImage, NULL );
	}
	vk.msaaColorImage = VK_NULL_HANDLE;

	if ( vk.msaaColorMemory != VK_NULL_HANDLE && qvk.FreeMemory ) {
		qvk.FreeMemory( vk.device, vk.msaaColorMemory, NULL );
	}
	vk.msaaColorMemory = VK_NULL_HANDLE;
}

static qboolean VK_Target_DepthCreate( void )
{
	VkImageCreateInfo createInfo;
	VkImageViewCreateInfo viewInfo;

	if ( vk.depthFormat == VK_FORMAT_UNDEFINED ) {
		return qfalse;
	}

	memset( &createInfo, 0, sizeof( createInfo ) );
	createInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	createInfo.imageType = VK_IMAGE_TYPE_2D;
	createInfo.format = vk.depthFormat;
	createInfo.extent.width = vk.swapchainExtent.width;
	createInfo.extent.height = vk.swapchainExtent.height;
	createInfo.extent.depth = 1;
	createInfo.mipLevels = 1;
	createInfo.arrayLayers = 1;
	createInfo.samples = ( vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT ) ? vk.msaaSamples : VK_SAMPLE_COUNT_1_BIT;
	createInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	createInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
					   | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
	createInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	createInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

	if ( !VK_Guard_Result( VK_GSITE_ALLOC, qvk.CreateImage( vk.device, &createInfo, NULL, &vk.depthImage ),
						   "vkCreateImage(depth)" ) ) {
		return qfalse;
	}

	if ( !VK_Memory_AllocImage( vk.depthImage,
							   VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT
							   | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
							   &vk.depthMemory ) ) {
		return qfalse;
	}

	memset( &viewInfo, 0, sizeof( viewInfo ) );
	viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	viewInfo.image = vk.depthImage;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = vk.depthFormat;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT
										  | ( VK_Target_HasStencil( vk.depthFormat )
											  ? VK_IMAGE_ASPECT_STENCIL_BIT : 0 );
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.layerCount = 1;

	return VK_Guard_Result( VK_GSITE_ALLOC, qvk.CreateImageView( vk.device, &viewInfo, NULL, &vk.depthView ),
							"vkCreateImageView(depth)" );
}

static void VK_Target_FramebuffersDestroy( void )
{
	uint32_t i;

	if ( vk.framebuffers ) {
		for ( i = 0; i < vk.framebufferCount; i++ ) {
			if ( vk.framebuffers[i] != VK_NULL_HANDLE && qvk.DestroyFramebuffer ) {
				qvk.DestroyFramebuffer( vk.device, vk.framebuffers[i], NULL );
			}
		}
		free( vk.framebuffers );
		vk.framebuffers = NULL;
	}
	vk.framebufferCount = 0;
}

qboolean VK_Target_Init( void )
{
	uint32_t i;

	vk.targetReady = qfalse;

	if ( vk.swapchain == VK_NULL_HANDLE || vk.swapchainImageCount == 0 ) {
		VK_Guard_Hit( VK_GSITE_SYNC, "target init without a swapchain", VK_ERROR_INITIALIZATION_FAILED );
		return qfalse;
	}

	VK_Target_PickDepth();
	vk.msaaSamples = VK_Target_PickSamples();

	/* the walk's debt of a colour clear rides on the load op the pass is built
	   with, so the two are chosen together and never disagree at run time */
	vk.colorLoadDeferred = VK_Target_DeferredClear();
	vk.renderPass = VK_Target_MakePass( vk.swapchainFormat, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, qtrue,
										vk.colorLoadDeferred ? VK_ATTACHMENT_LOAD_OP_DONT_CARE
															 : VK_ATTACHMENT_LOAD_OP_CLEAR,
										vk.msaaSamples );
	/* an offscreen target's clear is its content: it keeps the 1x load-op clear */
	vk.offscreenPass = VK_Target_MakePass( VK_FORMAT_R8G8B8A8_UNORM,
										   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, qfalse,
										   VK_ATTACHMENT_LOAD_OP_CLEAR,
										   VK_SAMPLE_COUNT_1_BIT );

	if ( vk.renderPass == VK_NULL_HANDLE ) {
		return qfalse;
	}

	if ( !VK_Target_MsaaColorCreate() ) {
		return qfalse;
	}

	if ( !VK_Target_DepthCreate() ) {
		return qfalse;
	}

	vk.framebuffers = (VkFramebuffer *)calloc( vk.swapchainImageCount, sizeof( VkFramebuffer ) );
	if ( !vk.framebuffers ) {
		VK_Guard_Hit( VK_GSITE_ALLOC, "framebuffer array", VK_ERROR_OUT_OF_HOST_MEMORY );
		return qfalse;
	}
	vk.framebufferCount = vk.swapchainImageCount;

	for ( i = 0; i < vk.swapchainImageCount; i++ ) {
		VkImageView attachments[3];
		VkFramebufferCreateInfo createInfo;
		uint32_t attCount = 0;

		if ( vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT ) {
			attachments[attCount++] = vk.msaaColorView;
			if ( vk.depthView != VK_NULL_HANDLE ) {
				attachments[attCount++] = vk.depthView;
			}
			attachments[attCount++] = vk.swapchainViews[i];
		} else {
			attachments[attCount++] = vk.swapchainViews[i];
			if ( vk.depthView != VK_NULL_HANDLE ) {
				attachments[attCount++] = vk.depthView;
			}
		}

		memset( &createInfo, 0, sizeof( createInfo ) );
		createInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		createInfo.renderPass = vk.renderPass;
		createInfo.attachmentCount = attCount;
		createInfo.pAttachments = attachments;
		createInfo.width = vk.swapchainExtent.width;
		createInfo.height = vk.swapchainExtent.height;
		createInfo.layers = 1;

		if ( !VK_Guard_Result( VK_GSITE_SYNC, qvk.CreateFramebuffer( vk.device, &createInfo, NULL,
																	 &vk.framebuffers[i] ),
							   "vkCreateFramebuffer" ) ) {
			return qfalse;
		}
	}

	vk.targetFormat = vk.swapchainFormat;
	vk.targetSamples = vk.msaaSamples;
	vk.targetReady = qtrue;
	ri.Printf( PRINT_ALL, "OpenHazard2 Vulkan target: %ux%u (%ux zero-FBO MSAA)\n",
			   vk.swapchainExtent.width, vk.swapchainExtent.height,
			   (unsigned)( vk.msaaSamples > VK_SAMPLE_COUNT_1_BIT ? vk.msaaSamples : 1 ) );

	return qtrue;
}

void VK_Target_Shutdown( void )
{
	VK_Target_FramebuffersDestroy();
	VK_Target_MsaaColorDestroy();

	if ( vk.depthView != VK_NULL_HANDLE && qvk.DestroyImageView ) {
		qvk.DestroyImageView( vk.device, vk.depthView, NULL );
	}
	vk.depthView = VK_NULL_HANDLE;

	if ( vk.depthImage != VK_NULL_HANDLE && qvk.DestroyImage ) {
		qvk.DestroyImage( vk.device, vk.depthImage, NULL );
	}
	vk.depthImage = VK_NULL_HANDLE;

	if ( vk.depthMemory != VK_NULL_HANDLE && qvk.FreeMemory ) {
		qvk.FreeMemory( vk.device, vk.depthMemory, NULL );
	}
	vk.depthMemory = VK_NULL_HANDLE;

	if ( vk.renderPass != VK_NULL_HANDLE && qvk.DestroyRenderPass ) {
		qvk.DestroyRenderPass( vk.device, vk.renderPass, NULL );
	}
	vk.renderPass = VK_NULL_HANDLE;

	if ( vk.offscreenPass != VK_NULL_HANDLE && qvk.DestroyRenderPass ) {
		qvk.DestroyRenderPass( vk.device, vk.offscreenPass, NULL );
	}
	vk.offscreenPass = VK_NULL_HANDLE;


	vk.targetReady = qfalse;
}

qboolean VK_Target_Recreate( void )
{
	VkFormat oldFormat = vk.targetFormat;
	VkSampleCountFlagBits oldSamples = vk.targetSamples;

	VK_Target_FramebuffersDestroy();
	VK_Target_MsaaColorDestroy();

	if ( vk.depthView != VK_NULL_HANDLE && qvk.DestroyImageView ) {
		qvk.DestroyImageView( vk.device, vk.depthView, NULL );
		vk.depthView = VK_NULL_HANDLE;
	}
	if ( vk.depthImage != VK_NULL_HANDLE && qvk.DestroyImage ) {
		qvk.DestroyImage( vk.device, vk.depthImage, NULL );
		vk.depthImage = VK_NULL_HANDLE;
	}
	if ( vk.depthMemory != VK_NULL_HANDLE && qvk.FreeMemory ) {
		qvk.FreeMemory( vk.device, vk.depthMemory, NULL );
		vk.depthMemory = VK_NULL_HANDLE;
	}
	if ( vk.renderPass != VK_NULL_HANDLE && qvk.DestroyRenderPass ) {
		qvk.DestroyRenderPass( vk.device, vk.renderPass, NULL );
		vk.renderPass = VK_NULL_HANDLE;
	}
	if ( vk.offscreenPass != VK_NULL_HANDLE && qvk.DestroyRenderPass ) {
		qvk.DestroyRenderPass( vk.device, vk.offscreenPass, NULL );
		vk.offscreenPass = VK_NULL_HANDLE;
	}

	if ( !VK_Target_Init() ) {
		/* the old target is gone and the new one did not land: RecordBegin refuses
		   on the framebuffer range until something rebuilds, so the next acquire
		   owes the pair */
		vk.swapchainRebuildDue = qtrue;
		return qfalse;
	}

	if ( oldFormat != vk.swapchainFormat || oldSamples != vk.msaaSamples ) {
		VK_Shade_ResetPipelines();
		VK_Draw_ResetPipelines();
		VK_Pipeline_Rebuild();
	}

	return qtrue;
}

