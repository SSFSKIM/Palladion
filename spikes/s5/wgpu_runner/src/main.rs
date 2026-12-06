// S5 core-WebGPU execution check. Usage (from spikes/s5): wgpu_runner/target/release/s5_wgpu_runner [shaders_dir] [out_dir]
// Creates a device with NO optional features and the WebGPU-default limits, then for each path x expression builds
// the pipeline from validated WGSL with an explicit 4-storage-binding layout, dispatches, and writes the raw output.
use serde_json::json;
use std::time::Instant;

const PATHS: [&str; 4] = ["direct", "hoist", "slang", "interp"];

fn rd(p: &str) -> Option<Vec<u8>> { std::fs::read(p).ok() }

fn buf_init(dev: &wgpu::Device, label: &str, usage: wgpu::BufferUsages, data: &[u8]) -> wgpu::Buffer {
    // Storage bindings must be non-empty and 4-byte multiples; pad to at least 16 B.
    let size = ((data.len().max(16) + 3) / 4 * 4) as u64;
    let b = dev.create_buffer(&wgpu::BufferDescriptor { label: Some(label), size, usage, mapped_at_creation: true });
    { let mut v = b.slice(..).get_mapped_range_mut().unwrap(); v.slice(..data.len()).copy_from_slice(data); }
    b.unmap();
    b
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let sdir = args.get(1).cloned().unwrap_or("out/shaders".into());
    let odir = args.get(2).cloned().unwrap_or("out/wgpu".into());

    let instance = wgpu::Instance::new(wgpu::InstanceDescriptor::new_without_display_handle());
    let adapter = pollster::block_on(instance.request_adapter(&wgpu::RequestAdapterOptions::default())).expect("no adapter");
    let info = adapter.get_info();
    println!("{}", json!({"adapter": format!("{:?}", info), "wgpu_version": "31", "adapter_features_not_requested": format!("{:?}", adapter.features())}));

    let limits = wgpu::Limits::default();
    let features = wgpu::Features::empty();
    let (device, queue) = pollster::block_on(adapter.request_device(&wgpu::DeviceDescriptor {
        label: Some("s5-core"),
        required_features: features,
        required_limits: limits.clone(),
        ..Default::default()
    })).expect("request_device (core features + default limits) failed");
    println!("{}", json!({"device_features": format!("{:?}", device.features()), "device_limits": format!("{:#?}", device.limits()), "requested_limits_eq_default": device.limits() == wgpu::Limits::default()}));

    let entries: Vec<wgpu::BindGroupLayoutEntry> = (0..4u32).map(|i| wgpu::BindGroupLayoutEntry {
        binding: i, visibility: wgpu::ShaderStages::COMPUTE,
        ty: wgpu::BindingType::Buffer { ty: wgpu::BufferBindingType::Storage { read_only: i != 2 }, has_dynamic_offset: false, min_binding_size: None },
        count: None }).collect();
    let bgl = device.create_bind_group_layout(&wgpu::BindGroupLayoutDescriptor { label: Some("bgl"), entries: &entries });
    let pl = device.create_pipeline_layout(&wgpu::PipelineLayoutDescriptor { label: Some("pl"), bind_group_layouts: &[Some(&bgl)], immediate_size: 0 });

    for path in PATHS {
        std::fs::create_dir_all(format!("{odir}/{path}")).unwrap();
        for n in 1..=20 {
            let id = format!("E{n:02}");
            let wgsl_path = match path {
                "direct" => format!("{sdir}/{id}.wgsl"),
                "hoist" => format!("{sdir}/{id}.hoist.wgsl"),
                "slang" => format!("{sdir}/{id}.slang.wgsl"),
                _ => format!("{sdir}/interp.slang.wgsl"),
            };
            let aux_path = if path == "interp" { format!("{sdir}/{id}.tape.bin") } else { format!("{sdir}/{id}.consts.bin") };
            let mut rec = json!({"path": path, "expr": id, "wgsl": wgsl_path});
            let (src, params, samples, aux) = match (std::fs::read_to_string(&wgsl_path), rd(&format!("{sdir}/{id}.params.bin")), rd(&format!("{sdir}/{id}.samples.bin")), rd(&aux_path)) {
                (Ok(a), Some(b), Some(c), Some(d)) => (a, b, c, d),
                _ => { rec["error"] = json!("missing input file"); println!("{rec}"); continue; }
            };
            let count = samples.len() / 8;
            let out_floats = 4 + 12 * count;

            let scope = device.push_error_scope(wgpu::ErrorFilter::Validation);
            let t0 = Instant::now();
            let module = device.create_shader_module(wgpu::ShaderModuleDescriptor { label: Some(&wgsl_path), source: wgpu::ShaderSource::Wgsl(src.into()) });
            let t_module = t0.elapsed();
            let e_module = pollster::block_on(scope.pop());
            let scope = device.push_error_scope(wgpu::ErrorFilter::Validation);
            let t1 = Instant::now();
            let pipeline = device.create_compute_pipeline(&wgpu::ComputePipelineDescriptor {
                label: Some("p"), layout: Some(&pl), module: &module, entry_point: Some("s5_main"),
                compilation_options: Default::default(), cache: None });
            let t_pipe = t1.elapsed();
            let e_pipe = pollster::block_on(scope.pop());
            rec["module_ok"] = json!(e_module.is_none());
            rec["pipeline_ok"] = json!(e_pipe.is_none());
            rec["create_ms"] = json!((t_module + t_pipe).as_secs_f64() * 1e3);
            rec["module_ms"] = json!(t_module.as_secs_f64() * 1e3);
            rec["pipeline_ms"] = json!(t_pipe.as_secs_f64() * 1e3);
            if let Some(e) = &e_module { rec["module_error"] = json!(e.to_string()); }
            if let Some(e) = &e_pipe { rec["pipeline_error"] = json!(e.to_string()); }
            if e_module.is_some() || e_pipe.is_some() { rec["dispatch_ok"] = json!(false); println!("{rec}"); continue; }

            let scope = device.push_error_scope(wgpu::ErrorFilter::Validation);
            let st = wgpu::BufferUsages::STORAGE;
            let b0 = buf_init(&device, "params", st, &params);
            let b1 = buf_init(&device, "samples", st, &samples);
            let out_bytes = (out_floats * 4) as u64;
            let b2 = device.create_buffer(&wgpu::BufferDescriptor { label: Some("out"), size: out_bytes, usage: st | wgpu::BufferUsages::COPY_SRC, mapped_at_creation: false });
            let b3 = buf_init(&device, "aux", st, &aux);
            let rb = device.create_buffer(&wgpu::BufferDescriptor { label: Some("readback"), size: out_bytes, usage: wgpu::BufferUsages::MAP_READ | wgpu::BufferUsages::COPY_DST, mapped_at_creation: false });
            let bg = device.create_bind_group(&wgpu::BindGroupDescriptor { label: Some("bg"), layout: &bgl, entries: &[
                wgpu::BindGroupEntry { binding: 0, resource: b0.as_entire_binding() },
                wgpu::BindGroupEntry { binding: 1, resource: b1.as_entire_binding() },
                wgpu::BindGroupEntry { binding: 2, resource: b2.as_entire_binding() },
                wgpu::BindGroupEntry { binding: 3, resource: b3.as_entire_binding() } ] });
            let mut enc = device.create_command_encoder(&Default::default());
            {
                let mut pass = enc.begin_compute_pass(&Default::default());
                pass.set_pipeline(&pipeline);
                pass.set_bind_group(0, &bg, &[]);
                pass.dispatch_workgroups(((count + 63) / 64) as u32, 1, 1);
            }
            enc.copy_buffer_to_buffer(&b2, 0, &rb, 0, out_bytes);
            queue.submit([enc.finish()]);
            let (tx, rx) = std::sync::mpsc::channel();
            rb.slice(..).map_async(wgpu::MapMode::Read, move |r| { tx.send(r).unwrap(); });
            device.poll(wgpu::PollType::wait_indefinitely()).unwrap();
            let map_ok = rx.recv().unwrap().is_ok();
            let e_disp = pollster::block_on(scope.pop());
            if let Some(e) = &e_disp { rec["dispatch_error"] = json!(e.to_string()); }
            if map_ok && e_disp.is_none() {
                let data = rb.slice(..).get_mapped_range().unwrap().to_vec();
                rb.unmap();
                std::fs::write(format!("{odir}/{path}/{id}.out.bin"), &data).unwrap();
                let f: &[f32] = unsafe { std::slice::from_raw_parts(data.as_ptr() as *const f32, out_floats) };
                rec["dispatch_ok"] = json!(true);
                rec["samples"] = json!(count);
                rec["out0"] = json!(f[0]);
            } else { rec["dispatch_ok"] = json!(false); }
            println!("{rec}");
        }
    }
}
