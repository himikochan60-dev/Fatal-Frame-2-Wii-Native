// [PZ2] GX depth textures: a depth copy of the scene laid into the depth buffer again (Project Zero 2 does it for its glow, in a corner of the picture, so that a lamp behind somebody does not shine through).
Texture2D<float4> sourceImage : register(t0);
struct Place { float4 area; float4 uvRect; float bias; uint format; };   // area: left, top, width, height in pixels of the target
ConstantBuffer<Place> place : register(b0);
float4 vertexMain(uint id : SV_VertexID) : SV_Position {
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv.x * 2 - 1, 1 - uv.y * 2, 0, 1);
}
float fragmentMain(float4 position : SV_Position) : SV_Depth {
    uint2 size; sourceImage.GetDimensions(size.x, size.y);
    const float2 uv = place.uvRect.xy + (position.xy - place.area.xy) / place.area.zw * place.uvRect.zw;
    const uint3 b = uint3(round(sourceImage.Load(int3(min(uint2(saturate(uv) * size), size - 1), 0)).rgb * 255.0));
    const uint z = place.format == 0 ? b.x : place.format == 1 ? b.x | b.y << 8 : b.x << 16 | b.y << 8 | b.z;
    return saturate((float(z) + place.bias) / 16777215.0);
}
