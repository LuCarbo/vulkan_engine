# Project Onboarding Audit — Vulkan 1.4 Low-Poly & PSX Engine

> **Start here for new agents & chat sessions.**  
> **Folder `agents/` Index:**
> - [`agents/AUDIT.md`](AUDIT.md) — Current codebase snapshot, module map, render graph, git milestones, known issues, and active backlog *(this file)*.
> - [`agents/GEMINI.md`](GEMINI.md) — Original master plan & exam deliverable constraints *(moved from `.md/GEMINI.md`)*.
> - [`agents/task.md`](task.md) — Original Phase 1–4 execution checklist & validation audit status.

---

## 1. Project Summary & Tech Stack

- **Executable / Project:** `VulkanRenderer` (`CMakeLists.txt`)
- **Language & Build:** **C++20** (`CMAKE_CXX_STANDARD 20`, MSVC `/W4 /permissive-`, `NOMINMAX`), **CMake >= 3.22** + **Ninja** (`out/build/x64-Debug`).
- **Graphics API:** **Vulkan 1.4 Core** (Dynamic Rendering, Synchronization2, Push Descriptors, Debug Utils, Timestamp Queries).
- **Dependencies (`CMakeLists.txt`):**
  - **Vulkan SDK** (`find_package(Vulkan REQUIRED)` + `glslc` auto-compilation via `CompileShaders` target)
  - **GLFW `3.4`** (`FetchContent`)
  - **GLM** (`${Vulkan_INCLUDE_DIRS}/glm` with `FetchContent` fallback `1.0.1`, configured with `GLM_FORCE_RADIANS` and `GLM_FORCE_DEPTH_ZERO_TO_ONE`)
  - **Vulkan Memory Allocator (VMA)** (`${Vulkan_INCLUDE_DIRS}/vma` with `FetchContent` fallback `v3.2.1`)
  - **tinyobjloader `v2.0.0rc13`** (`FetchContent`)
  - **Dear ImGui `v1.90.9`** (`FetchContent`, compiled as static library `imgui` with `imgui_impl_glfw` + `imgui_impl_vulkan` using `UseDynamicRendering = true`)
- **Exam Deliverable Goal:** Computer graphics project graded via **screen recording + live backend / RenderDoc inspection** demonstrating modern Vulkan 1.4 architecture, low-poly + PSX retro rendering, shadow mapping, and real-time GPU/VMA telemetry.

---

## 2. Repository Structure & Module Map

### C++ Sources (`src/`)
- **`src/main.cpp`**: Entry point. Creates `Window(1280, 720, "Vulkan 1.4 Low-Poly Engine")` $\rightarrow$ `Context` $\rightarrow$ `Swapchain` $\rightarrow$ `Pipeline` (`shaders/lowpoly.vert.spv` / `shaders/lowpoly.frag.spv`) $\rightarrow$ `Renderer`, drives the main frame loop, and calls `context.waitIdle()` before teardown.
- **`src/core/Window.hpp/.cpp`**: Non-copyable, movable RAII wrapper for `GLFWwindow*`, `VkSurfaceKHR`, framebuffer size queries, and resize flag tracking.
- **`src/core/DebugUtils.hpp/.cpp`**: Loads `VK_EXT_debug_utils` function pointers (`DebugUtils::init`), provides `DebugUtils::setObjectName(...)` overloads, and defines RAII `ScopedCmdLabel` for RenderDoc pass grouping.
- **`src/core/Context.hpp/.cpp`**: Non-copyable, non-movable Vulkan 1.4 hub. Manages `VkInstance`, Validation Layers, `VkDebugUtilsMessengerEXT`, `VkPhysicalDevice`, `VkDevice`, graphics/present queues, `VmaAllocator`, transient single-time command pool (`beginSingleTimeCommands`/`endSingleTimeCommands`), and feature/extension probing (`hasPushDescriptors()`, `hasNonSolidFill()`, `hasSamplerAnisotropy()`, `hasDebugUtils()`).
- **`src/core/Buffer.hpp/.cpp`**: Movable VMA-backed `VkBuffer` wrapper with `upload(...)` for host-visible buffers and `Buffer::createDeviceLocal(...)` using transient staging transfers.
- **`src/core/Image.hpp/.cpp`**: Movable VMA-backed `VkImage` + `VkImageView` wrapper with `Image::transitionLayout(...)` implemented exclusively via `Synchronization2` (`vkCmdPipelineBarrier2` / `VkImageMemoryBarrier2`).
- **`src/core/Swapchain.hpp/.cpp`**: Movable triple-buffered `VkSwapchainKHR` (`VK_FORMAT_B8G8R8A8_SRGB`, `VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT`), `VK_FORMAT_D32_SFLOAT` depth image (`m_depthImage`), and automatic `recreate(window)`.
- **`src/core/Pipeline.hpp/.cpp`**: Movable Dynamic Rendering `VkPipeline` wrapper (`renderPass = VK_NULL_HANDLE`) with optional `VK_POLYGON_MODE_LINE` wireframe variant, depth-only shadow config, Push Descriptor / fallback `VkDescriptorSetLayout`, and shared GPU structs `Vertex`, `PushConstants`, and `FrameUBO`.
- **`src/core/ImGuiLayer.hpp/.cpp`**: Non-copyable, non-movable Dear ImGui wrapper (`UseDynamicRendering = true`, bound to swapchain color + depth formats). Owns `InspectorState` and draws the **Vulkan Backend Inspector** UI (`Hardware & Backend`, `Performance & GPU Timings`, `VMA Memory Telemetry`, `PSX Retro Aesthetic`, `Lighting & Water`, `Camera & Debug Views`).
- **`src/core/Renderer.hpp/.cpp`**: Non-copyable, non-movable frame orchestrator (`MAX_FRAMES_IN_FLIGHT = 2`). Owns `VkQueryPool` GPU timestamp pools, `2048x2048` shadow map resources, offscreen PSX render targets (`m_psxColorImage`, `m_psxDepthImage`), `FrameUBO` buffers (+ fallback descriptor sets), all scene `Mesh`es and `std::vector<PropInstance>`, `populateProps()`, `drawPropMesh()`, and keyboard input handling.
- **`src/scene/Camera.hpp/.cpp`**: Perspective camera (`GLM_FORCE_DEPTH_ZERO_TO_ONE`, Vulkan Y-flip `proj[1][1] *= -1.0f`, `fov = 55.0f`, `near = 0.2f`, `far = 600.0f`). Supports **Orbit** (`m_orbitDistance = 56.0f`, range `12.0f..175.0f`) and **Fly** (`WASD` + `Q`/`E` + `Space`/`Left Shift` + `Left Ctrl` boost + RMB look) modes.
- **`src/scene/Mesh.hpp/.cpp`**: Movable indexed mesh owning device-local vertex/index buffers. Implements:
  - `sampleTerrainHeight(x, z)`: Multi-octave FBM + ridged mountain rim (`radialDist = 31.0f..59.0f`), widened central lake basin (`18.0f` radius), central sanctuary island `(1.5f, -1.0f)`, and shallow sunken shoal `(-10.5f, 6.8f)`.
  - `createTerrain(150, 120.0f)`: `120m x 120m` low-poly terrain with multi-biome vertex coloring (lakebed silt, wet pebbles/sand, mossy banks, lush grass, autumn leaf litter, slate/granite crags, snow peaks, island flagstones).
  - `createWaterPlane(110, 120.0f, -0.25f)`: Subdivided `120m x 120m` water plane at `y = -0.25f`.
  - `createSkyDome(350.0f)`: Inward-facing UV sphere sky dome.
  - `loadFromObj(...)`: Wavefront `.obj` loader (`assets/pine_tree.obj`, `assets/rock.obj`) with `createFallbackCrystal` fallback.
  - `createStoneRuins()`: Two-tier mossy stone plinth, 4 octagonal columns (2 supporting a carved lintel arch, 2 broken/weathered with rubble), and a central obelisk topped with a glowing cyan-emerald rune crystal.
  - `createRuinedPillar()`: Square mossy plinth, octagonal shaft, stone capital, and fallen rubble block.
  - `createBroadleafTree(...)`: Flared root base, main trunk, 3 `appendTaperedBranch` limbs, and 5 overlapping rounded **5-ring × 10-segment** `appendFoliageCluster` domes (used for `GoldTree` and `CrimsonTree`).
  - `createBushAndReeds()`: Twin rounded `appendFoliageCluster` shrubs + 3 cattail reed stalks with seed heads.

### Shaders (`shaders/`) & Assets (`assets/`)
- **`shaders/lowpoly.vert` / `shaders/lowpoly.frag` (`#version 460`)**:
  - Multi-wave vertex displacement for water (`pc.materialType == 1`).
  - Flat-shaded geometric normals in fragment shader (`cross(dFdx(fragWorldPos), dFdy(fragWorldPos))`).
  - Directional sun diffuse + hemisphere sky/ground ambient + Blinn-Phong water/terrain specular + 3x3 PCF shadows (`computeShadowPCF`).
  - Debug views (`pc.debugView`): `0` Final Lit, `1` Flat Normals RGB, `2` Shadow Factor, `3` Depth / Elevation ramp.
  - **PSX Retro Mode** (`ubo.psxParams`, `ubo.psxConfig`): GTE NDC-grid vertex snapping (skipped for sky dome `pc.materialType == 2`), `noperspective` affine attributes (`fragColorAffine`, `fragUVAffine`) + `samplePsxTexelPattern`, pixelated single-tap hard shadows, quantized `NdotL`/specular steps, steeper quantized fog (`psxFogFar`, default `125.0f`), and 4x4 Bayer dithering + RGB555 5-bit quantization (`applyPsxDitherAndQuantize`).
- **`shaders/shadow.vert` (`#version 460`)**: Depth-only vertex shader (`ubo.lightSpaceMatrix * pc.model * vec4(inPos, 1.0)`).
- **`shaders/triangle.vert` / `shaders/triangle.frag`**: Legacy Hello Triangle shaders still listed in `CMakeLists.txt` `SHADER_SOURCES`, unused by `main.cpp`.
- **`assets/pine_tree.obj` & `assets/rock.obj`**: Low-poly `.obj` assets on disk *(see `.gitignore` note in §5)*.

---

## 3. Rendering Pipeline & Interactive Controls

### Per-Frame Render Graph (`Renderer::renderFrame()`)
1. **Pass 1 — `"Shadow Depth Pass"` (`2048x2048`, `VK_FORMAT_D32_SFLOAT`):**
   - Light frustum: `lightPos = sunDir * 105.0f`, `glm::ortho(-72.0f, 72.0f, -72.0f, 72.0f, 10.0f, 210.0f)`, dynamic depth bias `(1.25f, 0.0f, 1.75f)`.
   - Draws `m_terrainMesh` and all `m_propInstances` (`PineTree`, `GoldTree`, `CrimsonTree`, `ShoreBush`, `Rock`, `StoneSanctuary`, `RuinedPillar`).
2. **Pass 2 — `"Main Low-Poly Pass"`:**
   - **PSX Offscreen Path (`psxEnabled && psxResolutionPreset != 3`):**
     1. Renders 3D scene (sky dome, terrain, props, water) into `m_psxColorImage` + `m_psxDepthImage` at `256x224` (preset `0`), `320x240` (preset `1`), or `512x384` (preset `2`).
     2. Blits `m_psxColorImage` onto `m_swapchain.getImage(imageIndex)` via `vkCmdBlitImage2` with `VK_FILTER_NEAREST` (`"PSX Nearest Blit"`).
     3. Begins a native-resolution Dynamic Rendering pass (`LOAD_OP_LOAD` on swapchain color + `m_swapchain.getDepthImageView()` attached) to render crisp Dear ImGui (`"ImGui Telemetry Overlay"`).
   - **Native Path (`!psxEnabled || psxResolutionPreset == 3`):**
     - Renders 3D scene + Dear ImGui directly into the swapchain color/depth attachments in one Dynamic Rendering pass.

### Interactive Controls
- `1`–`4`: Switch `debugView` (`0` Final Lit, `1` Flat Normals, `2` Shadow Factor, `3` Depth / Elevation)
- `F`: Toggle Wireframe (`VK_POLYGON_MODE_LINE`)
- `C`: Toggle Camera Mode (`Orbit` / `Fly`)
- `P`: Toggle **PSX Retro Mode**
- `WASD` + `Q`/`E` + **Right Mouse Button (RMB)**: Camera orbit / free-fly navigation (`Space`/`Shift`/`Ctrl` in Fly mode)

---

## 4. Completed Milestones (Git History Snapshot)

1. **`70d05b9` — Initial Engine (`commit iniziale per collegare a repo remota`)**  
   Completed Phases 1–4 of [`agents/task.md`](task.md): VMA allocator/wrappers, Dynamic Rendering, Synchronization2, Push Descriptors (+ fallback), RenderDoc `DebugUtils`, `2048x2048` PCF shadows, procedural terrain/water/skybox, `.obj` loader, GPU timestamp queries, and Dear ImGui inspector.
2. **`d3c38f4` — `add psx style`**  
   Added PSX offscreen low-res render target + nearest-neighbor blit, GTE vertex jitter, `noperspective` affine UV/color warping + procedural texel grid, pixelated hard shadows, 4x4 Bayer dithering + RGB555 quantization, retro fog, ImGui controls, and `P` keybind.
3. **`84ed967` — `add new ambient mesh`**  
   Added central lake sanctuary island + `StoneSanctuary`, 10 tilted `RuinedPillar` sunken lake ruins + shoal boulders, secondary hillside overlook sanctuary, rounded 5-ring × 10-segment `GoldTree` / `CrimsonTree` broadleaf trees, `ShoreBush` + cattail reeds, and multi-biome ground shading.
4. **`fb4b9f5` — `extended terrain`**  
   Expanded world size by ~33% (`90m` $\rightarrow$ `120m`, terrain grid `150`, water grid `110`), widened lake basin (`18.0f`) and mountain rim (`31.0f..59.0f`), expanded prop grid (`[-52, 52]`), and enlarged shadow frustum (`[-72, 72]`), default PSX fog (`125m`), and default Orbit distance (`56m`, max `175m`).

---

## 5. Active Tasks, Known Issues & Suggested Backlog

### Pending Exam Verification (from `agents/task.md` §4.4)
- [ ] **Interactive QA & Screen Recording / RenderDoc Capture:** Run `VulkanRenderer.exe` interactively and verify window resize, minimize/restore, PSX resolution preset switching (`256x224` / `320x240` / `512x384` / `Native`), debug views `1–4`, wireframe toggle, and zero `VK_LAYER_KHRONOS_validation` warnings/errors on exit.

### Known Technical Debt / Bugs to Fix
- **`.gitignore` ignores 3D `.obj` assets:** Line 9 of `.gitignore` has `*.obj` (intended for C/C++ build artifacts), which causes `assets/pine_tree.obj` and `assets/rock.obj` to be untracked in Git. On a fresh clone, the engine would fall back to `createFallbackCrystal`. **Fix:** Add `!assets/*.obj` to `.gitignore` and commit `assets/pine_tree.obj` and `assets/rock.obj`.
- **`README.md` is outdated:** Does not yet reflect PSX Retro Mode (`P`), offscreen nearest-neighbor blit, lake sanctuary ruins, broadleaf trees/reeds, or the `120m` terrain scale.
- **Unused legacy shaders:** `shaders/triangle.vert` and `shaders/triangle.frag` are still compiled by `CMakeLists.txt` (`SHADER_SOURCES`) despite being unused.
- **Repository cleanup:** Check whether `.md` removal + `agents/` additions (`GEMINI.md`, `AUDIT.md`) need to be committed and pushed.

### Optional Scene Expansion Backlog (Discussed Previously, Not Yet Requested)
- **Lakeside Cabin & Wooden Pier:** Multi-part timber cabin with stone chimney and lit windows near the shore + planked pier extending over the lake.
- **Animated Sailboats:** Low-poly boats floating on the lake and bobbing/tilting in sync with `ubo.waterParams` / elapsed time.
- **Drifting Low-Poly Clouds:** Faceted cloud ring above the mountain rim casting moving directional shadows across the valley.

---

## 6. Guardrails & Gotchas for Future Agents

1. **Vulkan 1.3/1.4 Core Only:** Never introduce `VkRenderPass`, `VkFramebuffer`, `vkCmdPipelineBarrier` (v1), or `vkQueueSubmit` (v1). Always use Dynamic Rendering (`vkCmdBeginRendering` / `vkCmdEndRendering`) and `Synchronization2` (`vkCmdPipelineBarrier2`, `vkQueueSubmit2`).
2. **ImGui Dynamic Rendering Depth Format Match:** `ImGuiLayer` initializes `VkPipelineRenderingCreateInfo` with `depthAttachmentFormat = m_swapchain.getDepthFormat()`. Any Dynamic Rendering pass calling `m_imguiLayer->render(cmd)` **must** attach `m_swapchain.getDepthImageView()`, or validation layers will error on attachment mismatch.
3. **PSX Sky Dome Exclusion:** Keep `pc.materialType != 2` guarded on vertex snapping in `shaders/lowpoly.vert` so sky dome triangles do not tear at frustum edges.
4. **Outward CCW Winding:** All procedural geometry in `src/scene/Mesh.cpp` must emit counter-clockwise outward faces (`VK_FRONT_FACE_COUNTER_CLOCKWISE`, `VK_CULL_MODE_BACK_BIT`).
5. **Windows Build Command (MSVC 2026 + Ninja):**
   ```powershell
   cmd /c '"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" && cmake --build out/build/x64-Debug'
   ```
   All targets must compile with **zero warnings** under `/W4 /permissive-` and `glslc` must compile all shaders cleanly.
