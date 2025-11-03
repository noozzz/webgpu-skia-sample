#include <iostream>
#include <string>
#include <cstring>

#ifndef __EMSCRIPTEN__
#define __EMSCRIPTEN__
#endif

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#include <emscripten/fetch.h>
#include <webgpu/webgpu_cpp.h>
#include <GLFW/emscripten_glfw3.h>
#else
#include <GLFW/glfw3.h>
#include <dawn/webgpu_cpp_print.h>
#include <webgpu/webgpu_cpp.h>
#include <webgpu/webgpu_glfw.h>
#endif

#include "include/core/SkCanvas.h"
#include "include/core/SkFont.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTypeface.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkColorSpace.h"
#include "include/gpu/graphite/Context.h"
#include "include/gpu/graphite/ContextOptions.h"
#include "include/gpu/graphite/Surface.h"
#include "include/gpu/graphite/Recording.h"
#include "include/gpu/graphite/Recorder.h"
#include "include/gpu/graphite/BackendTexture.h"
#include "include/gpu/graphite/dawn/DawnBackendContext.h"
#include "include/gpu/graphite/dawn/DawnGraphiteTypes.h"
#include <vector>

enum class DrawMode {
  Triangle,
  Rectangle
};

wgpu::Instance instance;
wgpu::Adapter adapter;
wgpu::Device device;
wgpu::RenderPipeline trianglePipeline;
wgpu::RenderPipeline rectanglePipeline;

wgpu::Surface surface;
wgpu::TextureFormat format;
const uint32_t kWidth = 512;
const uint32_t kHeight = 512;

DrawMode currentMode = DrawMode::Triangle;
wgpu::Sampler sampler;
wgpu::BindGroup bindGroup;

// Skia Graphite (GPU backend) 변수
std::unique_ptr<skgpu::graphite::Context> graphiteContext;
std::unique_ptr<skgpu::graphite::Recorder> recorder;
sk_sp<SkSurface> skiaSurface;
wgpu::Texture skiaTexture;

//---------------------------------------------------------------------------------------
// WebGPU 초기화 함수
//---------------------------------------------------------------------------------------
void initWebGpuInstance() {
  static const auto kTimedWaitAny = wgpu::InstanceFeatureName::TimedWaitAny;
  wgpu::InstanceDescriptor instanceDesc{.requiredFeatureCount = 1,
                                        .requiredFeatures = &kTimedWaitAny};
  instance = wgpu::CreateInstance(&instanceDesc);

  wgpu::Future f1 = instance.RequestAdapter(
      nullptr, wgpu::CallbackMode::WaitAnyOnly,
      [](wgpu::RequestAdapterStatus status, wgpu::Adapter a,
         wgpu::StringView message) {
        if (status != wgpu::RequestAdapterStatus::Success) {
          std::cout << "RequestAdapter: " << std::string(message.data, message.length) << "\n";
          exit(0);
        }
        adapter = std::move(a);
      });
  instance.WaitAny(f1, UINT64_MAX);

  wgpu::DeviceDescriptor desc{};
  desc.SetUncapturedErrorCallback([](const wgpu::Device&,
                                     wgpu::ErrorType errorType,
                                     wgpu::StringView message) {
    std::cout << "Error: " << static_cast<int>(errorType) << " - message: " << std::string(message.data, message.length) << "\n";
  });

  wgpu::Future f2 = adapter.RequestDevice(
      &desc, wgpu::CallbackMode::WaitAnyOnly,
      [](wgpu::RequestDeviceStatus status, wgpu::Device d,
         wgpu::StringView message) {
        if (status != wgpu::RequestDeviceStatus::Success) {
          std::cout << "RequestDevice: " << std::string(message.data, message.length) << "\n";
          exit(0);
        }
        device = std::move(d);
      });
  instance.WaitAny(f2, UINT64_MAX);
}

//---------------------------------------------------------------------------------------
// configureWebGpuSurface()
//---------------------------------------------------------------------------------------
void configureWebGpuSurface() {
  wgpu::SurfaceCapabilities capabilities;
  surface.GetCapabilities(adapter, &capabilities);
  format = capabilities.formats[0];

  wgpu::SurfaceConfiguration config{.device = device,
                                    .format = format,
                                    .width = kWidth,
                                    .height = kHeight,
                                    .presentMode = wgpu::PresentMode::Fifo};
  surface.Configure(&config);
}

//---------------------------------------------------------------------------------------
// Skia Graphite 초기화 함수
//---------------------------------------------------------------------------------------
void initSkia() {
  const uint32_t width = 512;
  const uint32_t height = 512;

  // 1. Skia Graphite Context 생성 (WebGPU/Dawn backend)
  skgpu::graphite::DawnBackendContext dawnBackendContext;
  dawnBackendContext.fInstance = instance;
  dawnBackendContext.fDevice = device;
  dawnBackendContext.fQueue = device.GetQueue();

  skgpu::graphite::ContextOptions contextOptions{};
  graphiteContext = skgpu::graphite::ContextFactory::MakeDawn(
      dawnBackendContext, contextOptions);

  if (!graphiteContext) {
    std::cout << "Failed to create Graphite Context\n";
    return;
  }

  // 2. Recorder 생성
  recorder = graphiteContext->makeRecorder();
  if (!recorder) {
    std::cout << "Failed to create Recorder\n";
    return;
  }

  // 3. WebGPU 텍스처 생성 (Skia가 렌더링할 대상)
  wgpu::TextureDescriptor textureDesc{
      .usage = wgpu::TextureUsage::RenderAttachment | 
               wgpu::TextureUsage::TextureBinding,
      .dimension = wgpu::TextureDimension::e2D,
      .size = {width, height, 1},
      .format = wgpu::TextureFormat::RGBA8Unorm,
      .mipLevelCount = 1,
      .sampleCount = 1};

  skiaTexture = device.CreateTexture(&textureDesc);

  // 4. DawnTextureInfo 생성
  skgpu::graphite::DawnTextureInfo dawnTextureInfo(
      /*sampleCount=*/1,
      skgpu::Mipmapped::kNo,
      wgpu::TextureFormat::RGBA8Unorm,
      wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
      wgpu::TextureAspect::All);

  // 5. Skia BackendTexture 생성
  skgpu::graphite::BackendTexture backendTexture = 
      skgpu::graphite::BackendTextures::MakeDawn(
          {static_cast<int>(width), static_cast<int>(height)},
          dawnTextureInfo,
          skiaTexture.Get());

  // 6. Skia Surface 생성
  skiaSurface = SkSurfaces::WrapBackendTexture(
      recorder.get(),
      backendTexture,
      kRGBA_8888_SkColorType,
      /*colorSpace=*/nullptr,
      /*props=*/nullptr);

  if (!skiaSurface) {
    std::cout << "Failed to create Skia surface\n";
    return;
  }

  // 7. Sampler 생성
  wgpu::SamplerDescriptor samplerDesc{
      .addressModeU = wgpu::AddressMode::ClampToEdge,
      .addressModeV = wgpu::AddressMode::ClampToEdge,
      .addressModeW = wgpu::AddressMode::ClampToEdge,
      .magFilter = wgpu::FilterMode::Linear,
      .minFilter = wgpu::FilterMode::Linear,
      .mipmapFilter = wgpu::MipmapFilterMode::Linear,
      .lodMinClamp = 0.0f,
      .lodMaxClamp = 1.0f,
      .maxAnisotropy = 1};

  sampler = device.CreateSampler(&samplerDesc);
  
  std::cout << "Skia Graphite initialized successfully with Dawn backend\n";
}

//---------------------------------------------------------------------------------------
// render: triangle
//---------------------------------------------------------------------------------------
const char triangleShaderCode[] = R"(
    @vertex fn vertexMain(@builtin(vertex_index) i : u32) ->
      @builtin(position) vec4f {
        const pos = array(vec2f(0, 1), vec2f(-1, -1), vec2f(1, -1));
        return vec4f(pos[i], 0, 1);
    }
    @fragment fn fragmentMain() -> @location(0) vec4f {
        return vec4f(1, 0, 0, 1);
    }
)";

void createTrianglePipeline() {
  wgpu::ShaderSourceWGSL wgsl{{.code = triangleShaderCode}};

  wgpu::ShaderModuleDescriptor shaderModuleDescriptor{.nextInChain = &wgsl};
  wgpu::ShaderModule shaderModule =
      device.CreateShaderModule(&shaderModuleDescriptor);

  wgpu::ColorTargetState colorTargetState{.format = format};

  wgpu::FragmentState fragmentState{
      .module = shaderModule, .targetCount = 1, .targets = &colorTargetState};

  wgpu::RenderPipelineDescriptor descriptor{.vertex = {.module = shaderModule},
                                            .fragment = &fragmentState};
  trianglePipeline = device.CreateRenderPipeline(&descriptor);
}

void drawTriangle() {
  wgpu::SurfaceTexture surfaceTexture;
  surface.GetCurrentTexture(&surfaceTexture);

  wgpu::RenderPassColorAttachment attachment{
      .view = surfaceTexture.texture.CreateView(),
      .loadOp = wgpu::LoadOp::Clear,
      .storeOp = wgpu::StoreOp::Store};

  wgpu::RenderPassDescriptor renderpass{.colorAttachmentCount = 1,
                                        .colorAttachments = &attachment};

  wgpu::CommandEncoder encoder = device.CreateCommandEncoder();
  wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&renderpass);
  pass.SetPipeline(trianglePipeline);
  pass.Draw(3);
  pass.End();
  wgpu::CommandBuffer commands = encoder.Finish();
  device.GetQueue().Submit(1, &commands);
}

//---------------------------------------------------------------------------------------
// render: rectangle with texture from Skia
//---------------------------------------------------------------------------------------
const char rectangleShaderCode[] = R"(
    struct VertexOutput {
        @builtin(position) position : vec4f,
        @location(0) texCoord : vec2f,
    }

    @vertex fn vertexMain(@builtin(vertex_index) i : u32) -> VertexOutput {
        const pos = array(
            vec2f(-0.8, 0.8), vec2f(0.8, 0.8),
            vec2f(-0.8, -0.8), vec2f(0.8, -0.8)
        );
        const uv = array(
            vec2f(0, 0), vec2f(1, 0),
            vec2f(0, 1), vec2f(1, 1)
        );
        var output : VertexOutput;
        output.position = vec4f(pos[i], 0, 1);
        output.texCoord = uv[i];
        return output;
    }

    @group(0) @binding(0) var textureSampler : sampler;
    @group(0) @binding(1) var textureData : texture_2d<f32>;

    @fragment fn fragmentMain(input : VertexOutput) -> @location(0) vec4f {
        return textureSample(textureData, textureSampler, input.texCoord);
    }
)";

void drawSkia() {
  if (!skiaSurface) {
    std::cout << "Skia surface not initialized\n";
    return;
  }
  
  SkCanvas* canvas = skiaSurface->getCanvas();
  
  // Clear with blue background
  canvas->clear(SK_ColorBLUE);
  
  // Setup paint for text
  SkPaint paint;
  paint.setColor(SK_ColorWHITE);
  paint.setAntiAlias(true);
  
  // Setup font
  SkFont font;
  font.setSize(48);
  font.setEdging(SkFont::Edging::kAntiAlias);
  
  // Draw text
  const char* text = "Hello, World!";
  canvas->drawSimpleText(text, strlen(text), SkTextEncoding::kUTF8, 
                         100, 256, font, paint);
  
  // Flush Skia commands
  std::unique_ptr<skgpu::graphite::Recording> recording = recorder->snap();
  if (recording) {
    skgpu::graphite::InsertRecordingInfo info;
    info.fRecording = recording.get();
    graphiteContext->insertRecording(info);
    graphiteContext->submit();
  }
}

void createRectanglePipeline() {
  wgpu::ShaderSourceWGSL wgsl{{.code = rectangleShaderCode}};

  wgpu::ShaderModuleDescriptor shaderModuleDescriptor{.nextInChain = &wgsl};
  wgpu::ShaderModule shaderModule =
      device.CreateShaderModule(&shaderModuleDescriptor);

  wgpu::BindGroupLayoutEntry entries[2];
  entries[0].binding = 0;
  entries[0].visibility = wgpu::ShaderStage::Fragment;
  entries[0].sampler.type = wgpu::SamplerBindingType::Filtering;

  entries[1].binding = 1;
  entries[1].visibility = wgpu::ShaderStage::Fragment;
  entries[1].texture.sampleType = wgpu::TextureSampleType::Float;
  entries[1].texture.viewDimension = wgpu::TextureViewDimension::e2D;

  wgpu::BindGroupLayoutDescriptor bindGroupLayoutDesc{
      .entryCount = 2,
      .entries = entries};

  wgpu::BindGroupLayout bindGroupLayout = device.CreateBindGroupLayout(&bindGroupLayoutDesc);

  wgpu::PipelineLayoutDescriptor pipelineLayoutDesc{
      .bindGroupLayoutCount = 1,
      .bindGroupLayouts = &bindGroupLayout};

  wgpu::PipelineLayout pipelineLayout = device.CreatePipelineLayout(&pipelineLayoutDesc);

  wgpu::ColorTargetState colorTargetState{.format = format};

  wgpu::FragmentState fragmentState{
      .module = shaderModule, .targetCount = 1, .targets = &colorTargetState};

  wgpu::RenderPipelineDescriptor descriptor{
      .layout = pipelineLayout,
      .vertex = {.module = shaderModule},
      .fragment = &fragmentState};
  
  rectanglePipeline = device.CreateRenderPipeline(&descriptor);

  wgpu::TextureViewDescriptor viewDesc{
      .format = wgpu::TextureFormat::RGBA8Unorm,
      .dimension = wgpu::TextureViewDimension::e2D,
      .baseMipLevel = 0,
      .mipLevelCount = 1,
      .baseArrayLayer = 0,
      .arrayLayerCount = 1,
      .aspect = wgpu::TextureAspect::All};

  wgpu::TextureView textureView = skiaTexture.CreateView(&viewDesc);

  wgpu::BindGroupEntry bindGroupEntries[2];
  bindGroupEntries[0].binding = 0;
  bindGroupEntries[0].sampler = sampler;

  bindGroupEntries[1].binding = 1;
  bindGroupEntries[1].textureView = textureView;

  wgpu::BindGroupDescriptor bindGroupDesc{
      .layout = bindGroupLayout,
      .entryCount = 2,
      .entries = bindGroupEntries};

  bindGroup = device.CreateBindGroup(&bindGroupDesc);
}

void drawRectangle() {
  wgpu::SurfaceTexture surfaceTexture;
  surface.GetCurrentTexture(&surfaceTexture);

  wgpu::RenderPassColorAttachment attachment{
      .view = surfaceTexture.texture.CreateView(),
      .loadOp = wgpu::LoadOp::Clear,
      .storeOp = wgpu::StoreOp::Store};

  wgpu::RenderPassDescriptor renderpass{.colorAttachmentCount = 1,
                                        .colorAttachments = &attachment};

  wgpu::CommandEncoder encoder = device.CreateCommandEncoder();
  wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&renderpass);
  pass.SetPipeline(rectanglePipeline);
  pass.SetBindGroup(0, bindGroup);
  pass.Draw(4);
  pass.End();
  wgpu::CommandBuffer commands = encoder.Finish();
  device.GetQueue().Submit(1, &commands);
}

//---------------------------------------------------------------------------------------
// render()
//---------------------------------------------------------------------------------------
void render() {
  if (currentMode == DrawMode::Triangle) {
    drawTriangle();
  } else {
    // 올바른 순서: 먼저 Skia로 텍스처에 그리기
    drawSkia();
    // 그 다음 해당 텍스처를 사각형에 렌더링
    drawRectangle();
  }
}

void initGraphics() {
  if (currentMode == DrawMode::Rectangle) {
    createRectanglePipeline();
  } else {
    createTrianglePipeline();
  }
}

wgpu::Surface glfwCreateWindowWGPUSurface(wgpu::Instance instance, GLFWwindow* window) {
  wgpu::EmscriptenSurfaceSourceCanvasHTMLSelector fromCanvasHTMLSelector;
  fromCanvasHTMLSelector.selector = "canvas";

  wgpu::SurfaceDescriptor surfaceDescriptor;
  surfaceDescriptor.nextInChain = &fromCanvasHTMLSelector;

  return instance.CreateSurface(&surfaceDescriptor);
}

void startGlfw() {
  if (!glfwInit()) {
    return;
  }

  // no OpenGL (use canvas2D)
  glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);

  // make it not Hi DPI Aware (simplify rendering code a bit)
  glfwWindowHint(GLFW_SCALE_FRAMEBUFFER, GLFW_FALSE);

#if defined(__EMSCRIPTEN__)
  // setting the association window <-> canvas
  emscripten::glfw3::SetNextWindowCanvasSelector("#canvas");
#endif

  GLFWwindow* window = glfwCreateWindow(kWidth, kHeight, "WebGPU window", nullptr, nullptr);

#if defined(__EMSCRIPTEN__)
  // makes the canvas resizable to the size of its div container
  // emscripten::glfw3::MakeCanvasResizable(window, "#canvas-container");
  surface = glfwCreateWindowWGPUSurface(instance, window);
#else
  surface = wgpu::glfw::CreateSurfaceForWindow(instance, window);
#endif

  initGraphics();

#if defined(__EMSCRIPTEN__)
  emscripten_set_main_loop(render, 0, false);
#else
  while (!glfwWindowShouldClose(window)) {
    glfwPollEvents();
    render();
    surface.Present();
    instance.ProcessEvents();
  }
#endif
}

int main() {
  currentMode = DrawMode::Rectangle;
  std::cout << "Mode: Rectangle with texture\n";

  // currentMode = DrawMode::Triangle;
  // std::cout << "Mode: Triangle\n";

  initWebGpuInstance();
  configureWebGpuSurface();
  initSkia();

  startGlfw();
}
