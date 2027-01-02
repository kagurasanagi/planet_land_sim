// なめらかな乱数のむら（Perlin 雑音、-1〜1 くらい）。同じ種なら、どの計算機でも同じ模様になる
uint rand_pcg(uint s) {
    uint b = s * 747796405u + 2891336453u, c = ((b >> ((b >> 28u) + 4u)) ^ b) * 277803737u;
    return (c >> 22u) ^ c;
}
uint rand_init(int seed) { return rand_pcg((uint)seed); }
uint rand_init(int seed, int offset) { return rand_pcg((uint)seed + rand_pcg((uint)offset)); }
float randf(inout uint s) { s = rand_pcg(s); return (float)(s >> 8) * (1.0 / 16777216.0); }

// 格子の点 p のでたらめな傾きと、点からの向き d の内積
float noise_corner(uint state, int3 p, float3 d) {
    uint s = (uint)p.x * 73856093u ^ (uint)p.y * 19349663u ^ ((uint)p.z * 53471161u + state);
    float3 g;
    g.x = randf(s) - 0.5;
    g.y = randf(s) - 0.5;
    g.z = randf(s) - 0.5;
    return dot(d, normalize(g));
}
float noise3(uint state, float3 p) {
    int3 i = (int3)floor(p);
    float3 d = p - floor(p), t = d * d * d * (d * (d * 6.0 - 15.0) + 10.0);
    float x[4];
    for (int k = 0; k < 4; k++) {
        int3 o = int3(0, k & 1, k >> 1);
        float a = noise_corner(state, i + o, d - (float3)o), b = noise_corner(state, i + o + int3(1, 0, 0), d - (float3)(o + int3(1, 0, 0)));
        x[k] = (b - a) * t.x + a;
    }
    float y0 = (x[1] - x[0]) * t.y + x[0], y1 = (x[3] - x[2]) * t.y + x[2];
    return (y1 - y0) * t.z + y0;
}
