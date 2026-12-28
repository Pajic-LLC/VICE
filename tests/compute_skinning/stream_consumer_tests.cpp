#include "proof.hpp"
#include <array>
#include <vice/render/ray_tracing.hpp>
#include <vice/runtime/skin_stream_history.hpp>

using namespace skin_proof;
using namespace vice::runtime::experimental;
using enum ShaderRegisterClass;

int main() {
  Runner r(VICE_SKIN_MANIFEST);
  auto &gpu = *r.gpu;
  const bool rays = gpu.capabilities().ray_tracing;
  const bool metal = gpu.backend() == Backend::metal;
  const auto language =
      metal ? ShaderSourceLanguage::metal : ShaderSourceLanguage::hlsl;
  auto vs = load_cooked_shader(gpu, VICE_SKIN_VS_MANIFEST);
  require(bool(vs), "position stream shader");
  auto fs = gpu.create_shader_module(
      {.stage = ShaderStage::fragment,
       .language = language,
       .source =
           metal ? R"(
#include <metal_stdlib>
using namespace metal;
fragment float4 skin_fs(){return float4(1,0,0,1);}
)"
                 : R"(float4 skin_fs():SV_Target0{return float4(1,0,0,1);})",
       .entry_point = "skin_fs"});
  const std::array attrs{VertexAttributeDesc{.semantic = "POSITION",
                                             .shader_location = 0,
                                             .format = VertexFormat::float32x3,
                                             .offset = 0}};
  const std::array layouts{VertexBufferLayoutDesc{.stride = sizeof(MeshVertex),
                                                  .attributes = attrs}};
  GraphicsPipelineDesc desc;
  desc.vertex_shader = vs.module.get();
  desc.fragment_shader = fs.get();
  desc.vertex_buffers = layouts;
  desc.color_format = TextureFormat::rgba16_float;
  desc.cull_mode = CullMode::none;
  auto raster = gpu.create_graphics_pipeline(desc);
  require(bool(raster), "raster pipeline");
  const std::array bindings{
      ShaderResourceBindingDesc{
          .register_class = shader_resource, .binding = 0, .count = 1},
      ShaderResourceBindingDesc{
          .register_class = unordered_access, .binding = 0, .count = 1}};
  auto center_shader = gpu.create_shader_module(
      {.stage = ShaderStage::compute,
       .language = language,
       .source =
           metal
               ? R"(
#include <metal_stdlib>
using namespace metal;
kernel void probe(texture2d<float,access::read> tex [[texture(0)]],device float* dst [[buffer(0)]]) {dst[0]=tex.read(uint2(16,16)).r;}
)"
               : R"(Texture2D<float4> tex:register(t0);RWStructuredBuffer<float> dst:register(u0);[numthreads(1,1,1)]void probe(uint3 i:SV_DispatchThreadID){dst[i.x]=tex.Load(int3(16,16,0)).r;})",
       .resources = bindings,
       .entry_point = "probe"});
  require(bool(center_shader), "center shader");
  auto center = gpu.create_compute_pipeline(
      {.compute_shader = center_shader.get(), .thread_group_size = {1, 1, 1}});
  require(bool(center), "center pipeline");
  CookedShaderLoadResult ray_shader;
  std::unique_ptr<ComputePipeline> ray;
  if (rays) {
    ray_shader = load_cooked_shader(gpu, VICE_SKIN_RAY_MANIFEST);
    require(bool(ray_shader), "ray shader");
    ray =
        gpu.create_compute_pipeline({.compute_shader = ray_shader.module.get(),
                                     .thread_group_size = {1, 1, 1}});
    require(bool(ray), "ray pipeline");
  }
  auto make = [&](std::size_t size, BufferUsage usage, MemoryLocation memory) {
    auto b =
        gpu.create_buffer({.size = size, .usage = usage, .memory = memory});
    require(bool(b), "buffer allocation");
    return b;
  };
  using enum BufferUsage;
  using enum MemoryLocation;
  std::vector<std::unique_ptr<Buffer>> staging;
  auto upload = [&](CommandList &cmds, auto values, BufferUsage use) {
    auto bytes = std::as_bytes(values);
    auto a = make(bytes.size(), copy_source, cpu_to_gpu),
         b = make(bytes.size(), use | copy_destination, gpu_only);
    require(a->write(0, bytes) && cmds.copy_buffer(*a, 0, *b, 0, bytes.size()),
            "upload");
    staging.push_back(std::move(a));
    return b;
  };
  std::array<MeshVertex, 3> bind{};
  const float xyz[3][3] = {
      {-.45F, -.45F, .5F}, {.45F, -.45F, .5F}, {0, .45F, .5F}};
  for (unsigned i = 0; i < 3; i++) {
    std::copy_n(xyz[i], 3, bind[i].position);
    bind[i].normal[2] = 1;
  }
  std::array<presentation::SkinWeights, 3> weights{};
  for (auto &v : weights)
    v.weights[0] = 1;
  const std::array<unsigned, 3> indices{0, 1, 2};
  auto setup = gpu.create_command_list();
  require(bool(setup), "setup");
  auto input = upload(*setup, std::span{bind}, storage),
       w = upload(*setup, std::span{weights}, storage),
       idx = upload(*setup, std::span{indices}, index);
  require(gpu.submit(std::move(setup)) != invalid_submission, "queue setup");
  constexpr auto bytes = sizeof(bind);
  std::array<std::unique_ptr<Buffer>, SkinStreamHistory::capacity> slots;
  for (auto &slot : slots)
    slot = make(bytes, storage | vertex, gpu_only);
  auto color = gpu.create_texture(
      {.width = 32,
       .height = 32,
       .format = TextureFormat::rgba16_float,
       .usage = TextureUsage::color_attachment | TextureUsage::sampled});
  require(bool(color), "color");
  struct Frame {
    std::unique_ptr<Buffer> pal, cb, valid, scratch, read;
    SubmissionId submission{};
  };
  std::array<Frame, 3> frames;
  SkinStreamHistory history;
  std::unique_ptr<AccelerationStructure> blas, tlas;
  for (unsigned i = 0; i < frames.size(); ++i) {
    // Deliberately retain all three frame submissions regardless of when the
    // driver actually retires them. No wait or readback between poses.
    auto ticket = history.reserve(0, true);
    require(bool(ticket), "reserve generational stream");
    auto &f = frames[i];
    auto cmd = gpu.create_command_list();
    require(bool(cmd), "command list");
    std::array pal{math::identity()};
    if (i == 1)
      pal[0](0, 3) = .88F;
    f.pal = upload(*cmd, std::span{pal}, storage);
    f.cb = make(256, uniform, cpu_to_gpu);
    f.valid = make(12, storage | copy_source, gpu_only);
    f.scratch = make(4, storage | copy_source, gpu_only);
    f.read = make(24, copy_destination, gpu_to_cpu);
    auto &cur = *slots[ticket->streams().current];
    auto &prev = *slots[ticket->streams().previous];
    require(encode_skin_deformation(*cmd, *r.pipeline, {3, 1}, *f.cb, *input,
                                    *w, *f.pal, cur, *f.valid),
            "compute skin");
    require(cmd->copy_buffer(*f.valid, 0, *f.read, 12, 12), "capture validity");
    auto shade = [&](Buffer &geometry, unsigned offset) {
      RenderPassDesc pass;
      pass.clear_color = {0, 0, 0, 1};
      return cmd->begin_render_pass(*color, pass) &&
             cmd->set_graphics_pipeline(*raster) &&
             cmd->set_viewport({.width = 32, .height = 32}) &&
             cmd->set_scissor_rect({0, 0, 32, 32}) &&
             cmd->set_vertex_buffer(0, geometry) && cmd->draw(3) &&
             cmd->end_render_pass() && cmd->set_compute_pipeline(*center) &&
             cmd->set_compute_texture(
                 {.register_class = shader_resource, .binding = 0}, *color) &&
             cmd->set_compute_storage_buffer(
                 {.register_class = unordered_access, .binding = 0}, *f.scratch,
                 {.size = 4, .structure_stride = 4}) &&
             cmd->dispatch({1, 1, 1}) &&
             cmd->copy_buffer(*f.scratch, 0, *f.read, offset, 4);
    };
    require(shade(cur, 0) && shade(prev, 4), "actual current/previous raster");
    if (rays) {
      const std::array geometry{AccelerationStructureTriangleGeometryDesc{
          .vertex_buffer = &cur,
          .vertex_count = 3,
          .vertex_stride = sizeof(MeshVertex),
          .vertex_format = VertexFormat::float32x3,
          .index_buffer = idx.get(),
          .index_count = 3,
          .index_format = IndexFormat::uint32,
          .opaque = true}};
      const auto flags = AccelerationStructureBuildFlags::allow_update |
                         AccelerationStructureBuildFlags::prefer_fast_trace;
      const AccelerationStructureBuildDesc bottom{
          .type = AccelerationStructureType::bottom_level,
          .flags = flags,
          .geometries = geometry,
          .instances = {}};
      auto prepare = [&](std::unique_ptr<AccelerationStructure> &as,
                         const AccelerationStructureBuildDesc &d) {
        auto *prior = as.get();
        if (!prior) {
          AccelerationStructureBuildSizes sz{};
          if (!query_acceleration_structure_build_sizes(gpu, d, sz))
            return false;
          as = create_acceleration_structure(gpu, d, sz);
        }
        return as && build_acceleration_structure(*cmd, *as, d, prior);
      };
      require(prepare(blas, bottom), "build/refit BLAS from computed stream");
      const std::array inst{AccelerationStructureInstanceDesc{
          .bottom_level = blas.get(),
          .transform = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0},
          .instance_id = 1,
          .mask = 255}};
      const AccelerationStructureBuildDesc top{
          .type = AccelerationStructureType::top_level,
          .flags = flags,
          .geometries = {},
          .instances = inst};
      require(prepare(tlas, top), "build/refit TLAS retaining instance id");
      require(
          cmd->set_compute_pipeline(*ray) &&
              cmd->set_compute_acceleration_structure(
                  {.register_class = shader_resource, .binding = 0}, *tlas) &&
              cmd->set_compute_storage_buffer(
                  {.register_class = unordered_access, .binding = 0},
                  *f.scratch, {.size = 4}) &&
              cmd->dispatch({1, 1, 1}) &&
              cmd->copy_buffer(*f.scratch, 0, *f.read, 8, 4),
          "ray capture");
    }
    f.submission = gpu.submit(std::move(cmd));
    require(history.publish(*ticket, f.submission).has_value(),
            "publish accepted submission");
  }
  require(gpu.wait_for_submission(frames.back().submission), "retire fixture");
  for (unsigned i = 0; i < frames.size(); ++i) {
    struct Result {
      float current, previous;
      std::uint32_t hit;
      std::array<std::uint32_t, 3> valid;
    } result{};
    static_assert(sizeof(result) == 24);
    require(
        frames[i].read->read(0, std::as_writable_bytes(std::span{&result, 1})),
        "capture");
    std::cout << i << ": current=" << result.current
              << " previous=" << result.previous
              << " ray=" << (rays ? std::to_string(result.hit) : "unsupported")
              << '\n';
    require(result.valid == std::array<std::uint32_t, 3>{1, 1, 1},
            "all vertices accepted");
    require(result.current == (i != 1 ? 1.F : 0.F) &&
                result.previous == (i != 2 ? 1.F : 0.F),
            "current and previous geometry tracked by actual pixels");
    if (rays)
      require(result.hit == (i != 1 ? 1U : 0U),
              "stable BLAS/TLAS hit/miss/hit");
  }
}
