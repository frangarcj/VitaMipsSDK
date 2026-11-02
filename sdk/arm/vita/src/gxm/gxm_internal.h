#ifndef VITAMIPS_ARM_VITA_GXM_INTERNAL_H
#define VITAMIPS_ARM_VITA_GXM_INTERNAL_H

#include <psp2/gxm.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include <stdint.h>

#include <vitamips/arm/vita/gxm.h>
#include <vitamips/ge_primitive.h>
#include <vitamips/gpu_arena.h>

#define VITAMIPS_GXM_WIDTH 960u
#define VITAMIPS_GXM_HEIGHT 544u
#define VITAMIPS_GXM_STRIDE 960u
/* Triple buffering: with two buffers and one pending flip, a list that
   arrives while the previous frame awaits vsync blocks the whole GE
   dispatcher inside sceGxmDisplayQueueAddEntry; a third buffer absorbs
   that jitter so 60Hz clients keep streaming. */
#define VITAMIPS_GXM_BUFFER_COUNT 3u
#define VITAMIPS_GXM_FRAMEBUFFER_BYTES \
  (VITAMIPS_GXM_STRIDE * VITAMIPS_GXM_HEIGHT * 4u)
#define VITAMIPS_GXM_MAX_VERTICES 96u
#define VITAMIPS_GXM_PSP_WIDTH 480u
#define VITAMIPS_GXM_PSP_HEIGHT 272u
#define VITAMIPS_GXM_PSP_MAX_STRIDE 1024u
/* FBW 1024: the classic PSP off-screen surface (e.g. an emulator's VRAM).
   Its GXM target spans the GE's full 1024-wide drawing space and 512 rows. */
#define VITAMIPS_GXM_WIDE_WIDTH 1024u
#define VITAMIPS_GXM_WIDE_HEIGHT 512u
#define VITAMIPS_GXM_GE_VERTEX_CAPACITY 4096u
/* GPU scene submission is asynchronous: sceGxmEndScene() returns before the
   GPU has finished reading the vertices a scene referenced. A single
   monotonic arena reused by the very next list would let the CPU overwrite
   vertices the GPU is still consuming. Three rotating arenas, each guarded
   by its own completion fence (see vitamips/gpu_arena.h), give the GPU two
   full lists of slack before a begin_list has to actually wait. */
#define VITAMIPS_GXM_GE_VERTEX_ARENAS 3u
#define VITAMIPS_GXM_GE_TEXTURE_CAPACITY (2u * 1024u * 1024u)
#define VITAMIPS_GXM_GE_TEXTURE_CACHE_ENTRIES 64u
#define VITAMIPS_GXM_GE_BLEND_CACHE_ENTRIES 32u
#define VITAMIPS_GXM_INDEX_CAPACITY VITAMIPS_GE_MAX_LOWERED_VERTICES
#define VITAMIPS_GXM_TOTAL_LEGACY_VERTICES \
  (3u + VITAMIPS_GXM_MAX_VERTICES)

#ifdef VITAMIPS_RAZOR
void vitamips_razor_init(void);
void vitamips_razor_register(void *base, unsigned int bytes);
void vitamips_razor_frame(void);
#endif

typedef struct VitaMipsGxmLegacyVertex {
  float x;
  float y;
} VitaMipsGxmLegacyVertex;

typedef struct VitaMipsGxmTextureCacheEntry {
  /* Cache key is address+full-descriptor+flush_sequence, all carried inside
     state: vitamips_ge_texture_descriptor_matches() now folds
     flush_sequence into the comparison (the PSP's own TFLUSH generation),
     so a hit is proven by one struct compare with no source-byte content
     hashing -- see ge_texture_codec.c and
     ARCHITECTURE_PERFORMANCE_REVIEW.md P2. */
  VitaMipsGeTextureState state;
  SceGxmTexture texture;
  int valid;
  /* Hash of exactly the source bytes staging consumed (every mip level the
     CPU copied/decoded, plus CLUT bytes; CLUT only for direct textures).
     Lets a draw whose descriptor differs from this entry only by
     flush_sequence prove the staged content is still current with one
     source read instead of a full re-decode -- the revalidation path for
     titles that TFLUSH every frame (gpSP). */
  uint64_t content_hash;
  /* Fence of the most recent scene that referenced this entry. The slice
     of ge_texture_memory it points at cannot be evicted/overwritten until
     this fence is observed complete. */
  VitaMipsGpuFenceTag fence;
} VitaMipsGxmTextureCacheEntry;

#define VITAMIPS_GXM_GE_SPECIAL_ENTRIES 32u
#define VITAMIPS_GXM_GE_TARGETS 6u

/* A render target sized for an off-screen GE surface, with the private depth and
   stencil a draw without a PSP depth buffer falls back to. */
typedef struct VitaMipsGxmGeTarget {
  uint32_t width;
  uint32_t height;
  SceGxmRenderTarget *target;
  SceGxmDepthStencilSurface depth_surface;
  SceUID depth_uid;
  SceUID stencil_uid;
  uint32_t stencil_stride;
} VitaMipsGxmGeTarget;

/* One generated __nativecolor fragment shader (ge_special.c). */
typedef struct VitaMipsGxmSpecial {
  uint32_t key;
  SceGxmProgram *gxp;
  SceGxmShaderPatcherId id;
  SceGxmFragmentProgram *program[2];
  const SceGxmProgramParameter *quant, *pixel_mask, *tfx_a, *tfx_b, *tfx_c;
  const SceGxmProgramParameter *tex_env, *alpha_test, *alpha_mask_lo;
  const SceGxmProgramParameter *alpha_mask_hi, *alpha_step, *color_test;
  const SceGxmProgramParameter *color_mask;
  const SceGxmProgramParameter *src_f, *src_k, *dst_f, *dst_k, *blend_op;
  const SceGxmProgramParameter *dither_map, *depth_range, *sampler;
  const SceGxmProgramParameter *lod;
} VitaMipsGxmSpecial;

typedef struct VitaMipsGxmBlendCacheEntry {
  SceGxmFragmentProgram *program;
  uint32_t blend_key;
  uint8_t shader_key;
  uint8_t valid;
} VitaMipsGxmBlendCacheEntry;

struct VitaMipsVitaGxm {
  int initialized;
  /* Set once sceGxmVshInitialize() succeeds; guards the balancing
     sceGxmTerminate() call so a create() that fails partway through never
     leaves the GXM global state initialized without a matching terminate. */
  int vsh_initialized;
  int ge_initialized;
  int ge_list_active;
  /* The process is on its way out: no more GXM from the GE worker. */
  volatile int ge_stopping;
  int ge_scene_active;
  /* Set when a GE scene has rendered into framebuffers[back] since the last
     present, so a list whose final span carries no draws (scene closed at the
     last stall) still presents the accumulated frame at end_list. */
  int ge_frame_dirty;
  int shark_initialized;
  int display_result;
  /* Double-buffered swapchain. Scenes render into framebuffers[back] with
     display_sync[back] as their fragment sync object; presenting queues a
     flip against display_sync[front] (the buffer being displaced) and swaps
     the indices. capture reads framebuffers[front], the last presented
     frame. */
  SceGxmSyncObject *display_sync[VITAMIPS_GXM_BUFFER_COUNT];
  SceUID mutex;
  const char *last_stage;
  /* Presents that came from rendered content (GE lists, legacy draws) as
     opposed to the periodic PSP-framebuffer blit; the host uses this to
     keep the blit from flashing over an actively rendering application. */
  uint32_t rendered_present_count;
  /* Count of sceGxmDisplayQueueAddEntry() failures observed by
     present_locked(); pending_flips and the front/back indices are rolled
     back on each one so scanout keeps retrying, but a hardware-diagnosis
     read needs to see that it happened. */
  uint32_t present_failures;
  void *context_host;
  SceGxmContext *context;
  SceGxmRenderTarget *target;
  SceGxmShaderPatcher *patcher;
  SceGxmColorSurface surfaces[VITAMIPS_GXM_BUFFER_COUNT];
  SceGxmDepthStencilSurface depth_surface;
  SceGxmShaderPatcherId vertex_id;
  SceGxmShaderPatcherId fragment_id;
  SceGxmVertexProgram *vertex_program;
  SceGxmFragmentProgram *fragment_program;
  SceGxmShaderPatcherId ge_vertex_id;
  SceGxmShaderPatcherId ge_vertex_3d_id;
  SceGxmShaderPatcherId ge_fragment_id;
  SceGxmShaderPatcherId ge_alpha_fragment_id;
  SceGxmShaderPatcherId ge_texture_vertex_id;
  SceGxmShaderPatcherId ge_texture_vertex_3d_id;
  SceGxmShaderPatcherId ge_texture_fragment_id;
  SceGxmShaderPatcherId ge_texture_alpha_fragment_id;
  SceGxmVertexProgram *ge_vertex_program;
  SceGxmVertexProgram *ge_vertex_3d_program;
  SceGxmFragmentProgram *ge_fragment_program;
  SceGxmFragmentProgram *ge_fragment_3d_program;
  SceGxmFragmentProgram *ge_fragment_no_color_program;
  /* Clears write alpha (stencil) only when asked; draws never do. */
  SceGxmFragmentProgram *ge_fragment_clear_all_program;
  SceGxmFragmentProgram *ge_fragment_clear_alpha_program;
  SceGxmFragmentProgram *ge_alpha_fragment_program;
  SceGxmFragmentProgram *ge_alpha_fragment_3d_program;
  SceGxmVertexProgram *ge_texture_vertex_program;
  SceGxmVertexProgram *ge_texture_vertex_3d_program;
  SceGxmFragmentProgram *ge_texture_fragment_program;
  SceGxmFragmentProgram *ge_texture_fragment_3d_program;
  SceGxmFragmentProgram *ge_texture_alpha_fragment_program;
  SceGxmFragmentProgram *ge_texture_alpha_fragment_3d_program;
  SceGxmProgram *ge_vertex_gxp;
  SceGxmProgram *ge_vertex_3d_gxp;
  SceGxmProgram *ge_fragment_gxp;
  SceGxmProgram *ge_alpha_fragment_gxp;
  SceGxmProgram *ge_texture_vertex_gxp;
  SceGxmProgram *ge_texture_vertex_3d_gxp;
  SceGxmProgram *ge_texture_fragment_gxp;
  SceGxmProgram *ge_texture_alpha_fragment_gxp;
  const SceGxmProgramParameter *ge_model_parameter;
  const SceGxmProgramParameter *ge_view_parameter;
  const SceGxmProgramParameter *ge_projection_parameter;
  const SceGxmProgramParameter *ge_fog_parameter;
  const SceGxmProgramParameter *ge_fog_color_parameter;
  const SceGxmProgramParameter *ge_light_direction_parameter[4];
  const SceGxmProgramParameter *ge_light_attenuation_parameter[4];
  const SceGxmProgramParameter *ge_light_spot_parameter[4];
  const SceGxmProgramParameter *ge_light_cutoff_parameter[4];
  const SceGxmProgramParameter *ge_ambient_light_parameter;
  const SceGxmProgramParameter *ge_lighting_alpha_parameter;
  const SceGxmProgramParameter *ge_material_ambient_parameter;
  const SceGxmProgramParameter *ge_material_diffuse_parameter;
  const SceGxmProgramParameter *ge_light_ambient_parameter[4];
  const SceGxmProgramParameter *ge_light_diffuse_parameter[4];
  const SceGxmProgramParameter *ge_material_specular_parameter;
  const SceGxmProgramParameter *ge_light_specular_parameter[4];
  const SceGxmProgramParameter *ge_material_emissive_parameter;
  const SceGxmProgramParameter *ge_texture_model_parameter;
  const SceGxmProgramParameter *ge_texture_view_parameter;
  const SceGxmProgramParameter *ge_texture_projection_parameter;
  const SceGxmProgramParameter *ge_texture_fog_parameter;
  const SceGxmProgramParameter *ge_texture_fog_color_parameter;
  const SceGxmProgramParameter *ge_texture_light_direction_parameter[4];
  const SceGxmProgramParameter *ge_texture_light_attenuation_parameter[4];
  const SceGxmProgramParameter *ge_texture_light_spot_parameter[4];
  const SceGxmProgramParameter *ge_texture_light_cutoff_parameter[4];
  const SceGxmProgramParameter *ge_texture_ambient_light_parameter;
  const SceGxmProgramParameter *ge_texture_lighting_alpha_parameter;
  const SceGxmProgramParameter *ge_texture_material_ambient_parameter;
  const SceGxmProgramParameter *ge_texture_material_diffuse_parameter;
  const SceGxmProgramParameter *ge_texture_light_ambient_parameter[4];
  const SceGxmProgramParameter *ge_texture_light_diffuse_parameter[4];
  const SceGxmProgramParameter *ge_texture_material_specular_parameter;
  const SceGxmProgramParameter *ge_texture_light_specular_parameter[4];
  const SceGxmProgramParameter *ge_texture_material_emissive_parameter;
  const SceGxmProgramParameter *ge_texture_matrix_parameter;
  const SceGxmProgramParameter *ge_texture_scale_offset_parameter;
  const SceGxmProgramParameter *ge_texture_matrix_mode_parameter;
  const SceGxmProgramParameter *ge_texture_uv_projection_parameter;
  const SceGxmProgramParameter *ge_depth_clamp_parameter;
  const SceGxmProgramParameter *ge_texture_depth_clamp_parameter;
  const SceGxmProgramParameter *ge_fog_color_2d_parameter;
  const SceGxmProgramParameter *ge_texture_fog_color_2d_parameter;
  const SceGxmProgramParameter *ge_texture_env_u_parameter;
  const SceGxmProgramParameter *ge_texture_env_v_parameter;
  const SceGxmProgramParameter *ge_tfx_a_parameter[2];
  const SceGxmProgramParameter *ge_tfx_b_parameter[2];
  const SceGxmProgramParameter *ge_tfx_c_parameter[2];
  const SceGxmProgramParameter *ge_tex_env_parameter[2];
  const SceGxmProgramParameter *ge_alpha_test_parameter;
  const SceGxmProgramParameter *ge_alpha_step_parameter;
  const SceGxmProgramParameter *ge_texture_alpha_test_parameter;
  const SceGxmProgramParameter *ge_texture_alpha_step_parameter;
  uint32_t ge_texture_sampler;
  uint32_t ge_texture_alpha_sampler;
  const SceGxmProgramParameter *color_parameter;
  SceUID vdm_uid;
  SceUID vertex_ring_uid;
  SceUID fragment_ring_uid;
  SceUID fragment_usse_uid;
  SceUID patcher_uid;
  SceUID patcher_vertex_usse_uid;
  SceUID patcher_fragment_usse_uid;
  SceUID framebuffer_uids[VITAMIPS_GXM_BUFFER_COUNT];
  SceUID depth_uid;
  SceUID stencil_uid;
  SceUID vertex_uid;
  SceUID index_uid;
  SceUID ge_vertex_uid;
  SceUID ge_texture_uid;
  void *fragment_usse;
  void *patcher_vertex_usse;
  void *patcher_fragment_usse;
  uint32_t *framebuffers[VITAMIPS_GXM_BUFFER_COUNT];
  uint32_t back;
  uint32_t front;
  VitaMipsGxmLegacyVertex *vertices;
  uint16_t *indices;
  VitaMipsGeVertex *ge_vertices;
  uint8_t *ge_texture_memory;
  uint8_t *shared_cdram;
  uint32_t shared_cdram_size;
  int shared_cdram_mapped;
  uint8_t *shared_high;
  uint32_t shared_high_size;
  /* Rotating fenced vertex staging arenas: ge_vertices holds
     VITAMIPS_GXM_GE_VERTEX_ARENAS * VITAMIPS_GXM_GE_VERTEX_CAPACITY
     vertices back to back, and this pool tracks, per arena, the bump
     cursor and the fence protecting its current contents. */
  VitaMipsGpuArenaPool ge_vertex_arena_pool;
  SceGxmNotification ge_vertex_notifications[VITAMIPS_GXM_GE_VERTEX_ARENAS];
  /* Monotonic fence sequence shared by every vertex arena and by texture
     cache entries; never zero (0 means "no fence" / untagged). */
  uint32_t ge_fence_next;
  /* Count of begin_list calls that had to sceGxmNotificationWait() because
     the next arena in rotation was still GPU-owned. */
  uint32_t ge_vertex_arena_stalls;
  /* Fence and arena of the latest GE scene handed to sceGxmEndScene(); a
     zero fence means no GE scene has ended yet. Fragment notifications on
     the single context retire in order, so it covers every earlier scene. */
  uint32_t ge_last_fence;
  uint32_t ge_last_fence_arena;
  /* GPU-idle waits (sceGeDrawSync) that actually blocked on that fence. */
  uint32_t ge_gpu_idle_waits;
  uint32_t ge_scene_count;
  uint32_t ge_scene_breaks[VITAMIPS_GXM_GE_BREAK_KINDS];
  /* Worker time: whole lists, and the part spent staging textures. */
  uint64_t ge_list_us;
  uint64_t ge_stage_us;
  uint32_t ge_list_started_us;
  /* Stencil plane of the last stencil scene, owed to framebuffer alpha. */
  uint8_t *ge_stencil_plane;
  uint32_t ge_stencil_plane_stride;
  void *ge_stencil_frame;
  uint32_t ge_stencil_frame_stride;
  uint32_t ge_stencil_format;
  uint32_t ge_stencil_width;
  uint32_t ge_stencil_height;
  int ge_stencil_dirty;
  /* The plane holds this framebuffer's alpha. */
  int ge_stencil_valid;
  /* The next scene clears the whole plane, so loading it is wasted. */
  int ge_stencil_overwrite;
  /* The draw since the last reload steps stencil with INCR or DECR in 5551 or 4444. */
  int ge_stencil_stepped;
  int ge_scene_depth_bound;
  /* The draw since the last reload may have stored a value the format cannot keep. */
  int ge_stencil_unkept;
  /* The rectangle the open scene has drawn on, which a later texture read should see. */
  int ge_scene_drawn;
  int ge_dirty_x1;
  int ge_dirty_y1;
  int ge_dirty_x2;
  int ge_dirty_y2;
  int ge_special_preloading;
  /* The program copying stencil to alpha, built on first use. */
  SceGxmFragmentProgram *ge_stencil_alpha_program;
  const SceGxmProgramParameter *ge_stencil_alpha_scale;
  const SceGxmProgramParameter *ge_stencil_alpha_sampler;
  SceGxmFragmentProgram *ge_stencil_stepped_program;
  const SceGxmProgramParameter *ge_stencil_stepped_scale;
  const SceGxmProgramParameter *ge_stencil_stepped_sampler;
  /* And the one copying alpha to stencil, with the plane as its colour surface. */
  SceGxmFragmentProgram *ge_alpha_stencil_program;
  const SceGxmProgramParameter *ge_alpha_stencil_scale;
  const SceGxmProgramParameter *ge_alpha_stencil_sampler;
  SceGxmColorSurface ge_stencil_load_surface;
  uint32_t ge_list_count;
  /* Highest vertex-arena cursor observed at a successful reservation: the
     most normalized vertices any single arena has held live at once, across
     its VITAMIPS_GXM_GE_VERTEX_CAPACITY budget. */
  uint32_t ge_vertex_high_water;
  uint32_t ge_texture_cursor;
  VitaMipsGxmTextureCacheEntry
      ge_texture_cache[VITAMIPS_GXM_GE_TEXTURE_CACHE_ENTRIES];
  VitaMipsGxmBlendCacheEntry
      ge_blend_cache[VITAMIPS_GXM_GE_BLEND_CACHE_ENTRIES];
  VitaMipsGxmSpecial ge_special[VITAMIPS_GXM_GE_SPECIAL_ENTRIES];
  SceGxmProgram *ge_fast_gxp[6];
  SceGxmShaderPatcherId ge_fast_ids[6];
  SceGxmFragmentProgram *ge_fast_programs[6][2];
  const SceGxmProgramParameter *ge_fast_alpha_test[6];
  const SceGxmProgramParameter *ge_fast_alpha_step[6];
  SceGxmFragmentProgram *ge_fragment_clear_rgb_program;
  /* One 4x4 texture per dither matrix seen, used in turn. */
  uint8_t *ge_dither_memory;
  SceUID ge_dither_uid;
  uint32_t ge_dither_slot;
  uint16_t ge_dither_rows[4];
  int ge_dither_valid;
  SceGxmTexture ge_dither_texture;
  /* PSP-resolution GE target: scenes render into the actual framebuffer
     bytes in shared CDRAM (hardware semantics - memory is the single
     source of truth; the 60Hz scanout below presents it). */
  SceGxmRenderTarget *psp_target;
  SceGxmDepthStencilSurface psp_depth_surface;
  SceUID psp_depth_uid;
  SceUID psp_stencil_uid;
  /* Vita-extended 960x544 GE target. Dedicated for the same reason
     psp_target exists: GE scenes and the scanout/presenter scenes overlap
     in flight (sceGxmEndScene is asynchronous and the host tick begins the
     scanout scene as soon as the mutex is free), and gxm->target is sized
     for scenesPerFrame=1. Extended-mode GE scenes borrowing gxm->target
     put two-plus concurrent scenes on that one target, which corrupts its
     internal tiling jobs - seen on hardware as misplaced/stale tile
     rectangles. */
  SceGxmRenderTarget *ext_target;
  SceGxmDepthStencilSurface ext_depth_surface;
  SceUID ext_depth_uid;
  SceUID ext_stencil_uid;
  /* PSP 1024x512 GE target for FBW 1024, dedicated for the same reason as
     ext_target. Created on first use so titles that never draw there do
     not pay its 4 MiB of private depth/stencil. */
  VitaMipsGxmGeTarget ge_targets[VITAMIPS_GXM_GE_TARGETS];
  SceGxmColorSurface ge_frame_surface;
  SceGxmDepthStencilSurface ge_depth_surface;
  void *ge_frame_pixels;
  void *ge_depth_pixels;
  uint32_t ge_frame_stride;
  uint32_t ge_frame_format;
  uint32_t ge_depth_stride;
  int ge_depth_private;
  /* Last raster.depth_address (ZBP/ZBW) observed at a successful scene
     begin, and whether one has been observed yet. */
  uint32_t ge_last_depth_address;
  int ge_depth_address_valid;
  /* Nonzero while the open scene targets the Vita-extended 960x544 mode.
     (Future third mode, PPSSPP-style trick scaling: PSP coordinates over an
     N-times private surface; the uInvHalf normalization uniform is the
     hook.) */
  /* Dimensions of the open GE scene's render target. */
  uint32_t ge_scene_width;
  uint32_t ge_scene_height;
  const SceGxmProgramParameter *ge_inv_half_parameter;
  const SceGxmProgramParameter *ge_texture_inv_half_parameter;
  /* 60Hz memory scanout (CPU-drawn PSP framebuffers). */
  int scanout_initialized;
  SceGxmProgram *scanout_vertex_gxp;
  SceGxmProgram *scanout_fragment_gxp;
  SceGxmShaderPatcherId scanout_vertex_id;
  SceGxmShaderPatcherId scanout_fragment_id;
  SceGxmVertexProgram *scanout_vertex_program;
  SceGxmFragmentProgram *scanout_fragment_program;
  uint32_t scanout_sampler;
  SceUID scanout_geometry_uid;
  void *scanout_vertices;
  const uint16_t *scanout_indices;
  uint32_t ge_texture_cache_count;
  uint32_t ge_texture_cache_hits;
  uint32_t ge_texture_cache_misses;
  uint32_t ge_texture_cache_resets;
  /* Lookup misses that were satisfied by content-hash revalidation of a
     generation-stale entry (no copy/decode/upload). A subset of misses. */
  uint32_t ge_texture_cache_revalidated;
  /* Count of periodic host-tick scanout calls that found the GXM mutex
     held by an in-progress GE list and skipped the vblank instead of
     blocking (see vitamips_vita_gxm_scanout_memory()/try_lock). */
  uint32_t scanout_skips;
  uint32_t scanout_retries; /* Skips recovered before the next vblank. */
  uint32_t scanout_presents;
  /* Count of scenes that began with raster.depth_address different from
     the previous scene's (see ge_last_depth_address above). */
  uint32_t ge_depth_target_switches;
};

/* Flips queued but not yet displayed. Written by the presenter and the
   display-queue thread; read by the scanout to stay non-blocking. */
extern volatile int vitamips_gxm_pending_flips;

void vitamips_vita_gxm_enable_shader_log(void);
int vitamips_vita_gxm_lock(VitaMipsVitaGxm *gxm);
/* Non-blocking counterpart to vitamips_vita_gxm_lock(): returns 0 and holds
   the mutex on success, or a negative result immediately (including
   SCE_KERNEL_ERROR_WAIT_TIMEOUT-shaped failures from sceKernelTryLockMutex)
   if another thread -- in practice the GE transport thread decoding a list
   -- already owns it. Used by the periodic host-tick scanout path, which
   must never stall waiting for a long GE list. */
int vitamips_vita_gxm_try_lock(VitaMipsVitaGxm *gxm);
int vitamips_vita_gxm_lock_timeout(VitaMipsVitaGxm *gxm, uint32_t timeout_us);
void vitamips_vita_gxm_unlock(VitaMipsVitaGxm *gxm);
void *vitamips_vita_gxm_alloc(uint32_t size, uint32_t attributes,
                              SceUID *uid);
/* Counterpart to vitamips_vita_gxm_alloc(): unmaps and frees a mapped
   memblock, or does nothing if uid is negative (never allocated / already
   freed). Shared by device.c's destroy() and the staged rollback paths in
   ge.c/scanout.c so partial GE or scanout init state can be torn down
   without duplicating the unmap-then-free sequence. */
void vitamips_vita_gxm_free(SceUID uid);
int vitamips_vita_gxm_present_surface(VitaMipsVitaGxm *gxm,
                                      const char *complete_stage);
int vitamips_vita_gxm_present_locked(VitaMipsVitaGxm *gxm,
                                     const char *complete_stage);
int vitamips_vita_gxm_ge_stage_texture(
    VitaMipsVitaGxm *gxm, const VitaMipsGeTextureState *state,
    const void *const pixels[8], const void *clut_pixels,
    SceGxmTexture *texture);

#endif
