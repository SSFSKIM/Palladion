// P.Terrain (three_d/terrain.py): what lies on land by how steep it is, how high, and what the water did there. The mesh says three numbers
// at each point: how much runs through it, how much loose ground lies on it, how open it is.
import palladion.shader;
// advice: off

struct Look {
    [Color] float3 rock, rock2;   // bare rock, and the other of its layers
    [Color] float3 scree;         // what fell from it
    [Color] float3 soil;
    [Color] float3 grass, grass2;
    [Color] float3 top;           // snow
    [Color] float3 wet;           // the beds of the rivers
    [Color] float3 shore;
    float green, green_up, green_to;   // how much grows, up to which share of the height, up to how many degrees
    float snow, snow_to;               // from which share of the height, up to how many degrees it lies
    float band, layered;               // how thick a layer is, as a share of the height, and how much the layers show
    float sands;                       // up to which share of the height the shore goes
    float rippled;                     // 0 to 1: the small waves of blown sand
    float size, low, tall, cell;       // metres: the largest patches, where the height begins, how much it is, how fine the mesh is
    uint draw;
}

struct Terrain : ISurfaceMaterial {
    typealias Params = Look;
    static const uint reads = kReadsColor;

    static Material eval(Look p, MaterialPoint at) {
        const float flow = at.color.r, loose = at.color.g, open = at.color.b;
        const float often = 1.0 / p.size;
        const float a = at.noise(often, 4, 0.0, p.draw + 1u), b = at.noise(often * 6.0, 5, 0.0, p.draw + 2u), c = at.noise(often * 45.0, 5, 0.0, p.draw + 3u);
        const float up = (at.own.z - p.low) / p.tall, steep = degrees(acos(clamp(abs(at.normal.z), 0.0, 1.0)));
        const float uneven = 0.5 * (a - 0.5) + 0.35 * (b - 0.5) + 0.25 * (c - 0.5);

        // Rock: layers that lie level, bend a little, and are not alike.
        const float3 across = float3(0.12, 0.12, 1.0) / (p.band * p.tall);
        const float layer = at.noise(across, 3, 0.35 * (a - 0.5), p.draw + 4u), thin = at.noise(across * float3(1.5, 1.5, 6.0), 3, 0.5 * (a - 0.5), p.draw + 5u);
        float3 color = lerp(p.rock, p.rock2, saturate(p.layered * (smoothstep(0.40, 0.60, layer) * 0.8 + 0.5 * (thin - 0.5)) + (1.0 - p.layered) * smoothstep(0.35, 0.65, b)));
        color *= lerp(0.80 + 0.25 * b + 0.30 * c, 0.95 + 0.10 * b, p.rippled);
        float rough = 0.86, high = 0.10;  // how uneven it is, as a share of a cell of the mesh

        // What is loose lies on what isn't too steep.
        const float fallen = smoothstep(0.30, 0.60, 0.55 * loose + 0.5 * smoothstep(46.0, 30.0, steep) + uneven);
        color = lerp(color, p.scree * lerp(0.72 + 0.56 * c, 0.95 + 0.10 * b, p.rippled), fallen), high = lerp(high, 0.07, fallen);
        const float earth = smoothstep(0.35, 0.65, smoothstep(p.green_to + 9.0, p.green_to - 9.0, steep) * smoothstep(p.green_up + 0.16, p.green_up - 0.12, up + 0.25 * uneven) + 0.7 * uneven);
        color = lerp(color, p.soil * lerp(0.75 + 0.5 * c, 0.95 + 0.10 * b, p.rippled), 0.85 * earth * min(1.0, 1.4 * p.green + 0.2));
        const float grows = p.green * smoothstep(0.40, 0.72, earth * (0.72 + 0.9 * uneven) + 0.12 * flow);
        color = lerp(color, lerp(p.grass, p.grass2, smoothstep(0.35, 0.68, 0.6 * a + 0.4 * b + 0.25 * up)) * (0.66 + 0.68 * c), grows), high = lerp(high, 0.05, grows);

        // Where water runs: a pale bed, dark along its middle.
        const float runs = smoothstep(0.52, 0.74, flow + 0.10 * (b - 0.5)) * smoothstep(32.0, 12.0, steep) * (1.0 - p.rippled);
        color = lerp(color, lerp(p.scree, p.wet, smoothstep(0.68, 0.86, flow)) * (0.8 + 0.4 * c), 0.8 * runs);
        rough = lerp(rough, 0.6, runs * smoothstep(0.68, 0.86, flow));

        if (p.sands > 0.0) {
            const float lies = smoothstep(p.sands * 1.4, p.sands * 0.7, up + 0.03 * uneven) * smoothstep(38.0, 22.0, steep);
            color = lerp(color, p.shore * (0.85 + 0.3 * c), lies), high = lerp(high, 0.02, lies);
            const float damp = smoothstep(0.012, 0.0, up);
            color *= 1.0 - 0.45 * damp, rough = lerp(rough, 0.35, damp);
        }
        const float white = smoothstep(0.0, 0.10, up - p.snow + 0.22 * uneven + 0.10 * (open - 0.5)) * smoothstep(p.snow_to + 6.0, p.snow_to - 6.0, steep + 26.0 * (b - 0.5) + 12.0 * (c - 0.5));
        color = lerp(color, p.top, white), rough = lerp(rough, 0.55, white), high = lerp(high, 0.03, white);

        SpreadNormal bent = at.uneven(0.5 / p.cell, high * p.cell, 6, 0.0, p.draw + 6u);
        if (p.rippled > 0.0) {
            const float3 waves = float3(1.0, 0.22, 0.25) * 1.6 / p.cell;
            bent = at.uneven(waves, 0.05 * p.cell * p.rippled * smoothstep(30.0, 20.0, steep), 3, 0.0, p.draw + 7u);
            rough = 0.8;
        }
        return metalRough(color, 0.0, rough).withNormal(bent).occluded(lerp(1.0, saturate(open * 1.5), 0.6));
    }
};
