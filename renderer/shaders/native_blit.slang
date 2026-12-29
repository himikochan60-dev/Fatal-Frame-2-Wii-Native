Texture2D<float4> sourceImage : register(t0);
SamplerState sourceSampler : register(s0);
struct Blit { float4 uvRect; uint channels; float2 step; uint turn; };   // turn: the brightness (low 16 bits) with another number for every blit above it, see fragmentMain
ConstantBuffer<Blit> blit : register(b0);
struct Output { float4 position : SV_Position; float2 uv : TEXCOORD0; };
Output vertexMain(uint id : SV_VertexID) {
    Output output;
    float2 uv = float2((id << 1) & 2, id & 2);
    output.position = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    output.uv = blit.uvRect.xy + uv * blit.uvRect.zw;
    return output;
}
float4 fragmentMain(Output input) : SV_Target0 {
    float4 color = sourceImage.SampleLevel(sourceSampler, input.uv, 0);
    // The driver keeps a version of this shader with the constants it saw before built in. After DLSS 5 in the same command list it took that one without looking again (a brightness of an
    // earlier day, whatever was chosen now): the brightness goes in one number with a counter, which never comes twice.
    const float lift = float(blit.turn & 0xFFFF) / 32768.0;
    if (blit.channels == 99) return float4((abs(lift - 1.0) > 1e-4 ? saturate(color.rgb) * pow(max(max(color.r, max(color.g, color.b)), 1e-4), lift - 1) : color.rgb) + (frac(52.9829189 * frac(dot(floor(input.position.xy), float2(0.00583715, 0.06711056)))) - 0.5) * (0.998 / 255.0), color.a);   // to the screen: keep what lies between two steps
    if (blit.channels == 98) {   // [PZ2] a light map of 64 x 64 for skin and cloth: what was spread over the neighbours becomes the shade between two steps again
        float4 sum = 0.0; float all = 0.0;
        for (int y = -3; y <= 3; ++y) for (int x = -3; x <= 3; ++x) { const float w = exp(-float(x * x + y * y) / 5.0); sum += w * sourceImage.SampleLevel(sourceSampler, clamp(input.uv + float2(x, y) * blit.step, min(blit.uvRect.xy, blit.uvRect.xy + blit.uvRect.zw) + blit.step * 0.5, max(blit.uvRect.xy, blit.uvRect.xy + blit.uvRect.zw) - blit.step * 0.5), 0); all += w; }
        return float4(sum.rgb / all, color.a);
    }
    if (blit.channels == 1) return color.aaaa;
    // [PZ2] the other GX copy formats, already laid out the way the texture unit returns them
    if (blit.channels >= 3) {
        const float luma = dot(color.rgb, float3(0.257, 0.504, 0.098)) + 16.0 / 255.0;
        if (blit.channels == 3) return color.rrrr;
        if (blit.channels == 4) return color.gggg;
        if (blit.channels == 5) return color.bbbb;
        if (blit.channels == 6) return luma.xxxx;
        if (blit.channels == 7) return float4(luma.xxx, color.a);
        if (blit.channels == 8) return float4(color.rrr, color.a);
        const uint depth = uint(saturate(color.r) * 16777215.0 + 0.5);
        const float3 bytes = float3((depth >> 16) & 255, (depth >> 8) & 255, depth & 255) / 255.0;
        if (blit.channels == 9) return bytes.xxxx;                      // Z8
        if (blit.channels == 10) return float4(bytes.yyy, bytes.x);     // Z16: high byte in alpha
        if (blit.channels == 11) return float4(bytes, 1.0);             // Z24X8
        if (blit.channels == 12) return bytes.yyyy;                     // Z8M
        return bytes.zzzz;                                              // Z8L
    }
    if (blit.channels == 2) color.a = 1.0;   // [PZ2] RGB565 on the console: the lights on skin and cloth go through such a copy and came out in steps; all eight bits are kept
    return color;
}
