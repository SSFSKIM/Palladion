# print what each pipeline costs the driver; for a timing build alone, never committed
import sys
p=sys.argv[1]+'/cpp/gpu/vulkan/device_vk.cpp'; s=open(p).read()
s=s.replace('''    const VkResult r = vkCreateComputePipelines(dev, kept.cache(), 1, &ci, nullptr, &p);
''','''    const VkResult r = vkCreateComputePipelines(dev, kept.cache(), 1, &ci, nullptr, &p);
    if (std::getenv("PLD_PIPES")) std::fprintf(stderr, "PIPE %9.1f ms  %s %s\\n", double(nowNs() - t0) / 1e6, d.label.c_str(), d.entry.c_str());
''',1)
s=s.replace('''    const VkResult r = vkCreateGraphicsPipelines(dev, kept.cache(), 1, &ci, nullptr, &p);
''','''    const VkResult r = vkCreateGraphicsPipelines(dev, kept.cache(), 1, &ci, nullptr, &p);
    if (std::getenv("PLD_PIPES")) std::fprintf(stderr, "PIPE %9.1f ms  %s %s %s\\n", double(nowNs() - t0) / 1e6, d.label.c_str(), d.vertex.c_str(), d.fragment.c_str());
''',1)
open(p,'w').write(s)
