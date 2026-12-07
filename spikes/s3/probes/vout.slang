#pragma once
static const uint kProbeW = 64;   // fragment probes render a kProbeW x kProbeW target
struct VOut {
    float4 pos : SV_Position;
    nointerpolation uint inst : INST;
};
