// Optional occupied-rectangle probe. The capture's sources belong to
// FrameRenderer; this object owns only the pass, parameters and destination.
struct Gather {
  rhi::Device& dev;
  rhi::ShaderModule* code = nullptr;
  rhi::BindGroupLayout* layout = nullptr;
  rhi::ComputePipeline* pipeline = nullptr;
  rhi::BindGroup* bindings = nullptr;
  rhi::Buffer *spec = nullptr, *packed = nullptr;
  explicit Gather(rhi::Device& d) : dev(d) {}
  Gather(const Gather&) = delete;
  ~Gather() {
    if (bindings) dev.destroy(bindings);
    if (spec) dev.destroy(spec);
    if (packed) dev.destroy(packed);
    if (pipeline) dev.destroy(pipeline);
    if (layout) dev.destroy(layout);
    if (code) dev.destroy(code);
  }
  void prepare(Patch q) {
    narrow::require(q.valid() && q.width==width && q.height==height && steps==8);
    const auto& source=donor_shader::orbit_donor();
    code=rhi::createShaderModule(dev,source);
    layout=rhi::createBindGroupLayout(dev,source,0);
    narrow::require(code && layout);
    rhi::BindGroupLayout* groups[]={layout};
    pipeline=dev.createComputePipeline({{code,"csGather"},groups,"orbit.gather"});
    spec=dev.createBuffer({32,rhi::kBufUniform | rhi::kBufCopyDst,"orbit.box"});
    packed=dev.createBuffer({q.donor(),rhi::kBufStorage | rhi::kBufReadback,"orbit.gather"});
    narrow::require(pipeline && spec && packed);
    const U words[8]={q.box.x,q.box.y,q.box.w,q.box.h,width,height,steps,0};
    dev.writeBuffer(spec,0,words,sizeof words);
  }
  void record(rhi::CommandEncoder& e,const tier0::GpuOutput& y,Patch q) {
    narrow::require(spec && packed && !bindings);
    const rhi::BindGroupEntry use[]={{0,spec,0,32},{1,y.overlay,0,A(count)*steps*16},
                                      {2,y.entity,0,A(count)*4},{3,packed,0,q.donor()}};
    bindings=dev.createBindGroup({layout,use,"orbit.capture"});
    narrow::require(bindings);
    rhi::BindGroup* groups[]={bindings};
    auto* pass=e.beginComputePass({groups,"orbit.gather"});
    narrow::require(pass);
    pass->setPipeline(pipeline);
    pass->setBindGroup(0,bindings);
    pass->dispatch((q.box.w+7)/8,(q.box.h+7)/8,steps);
    pass->end();
  }
};
