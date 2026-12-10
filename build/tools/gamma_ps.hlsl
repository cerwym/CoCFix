// Brightness pass: applies the game's gamma ramp (a 256x1 lookup texture) to the frame.
// Rebuild src/generated/gamma_shader.inc with:  fxc /T ps_2_0 /E main /Fh out.h build/tools/gamma_ps.hlsl
sampler2D src : register(s0);
sampler2D lut : register(s1);
float4 main(float2 uv : TEXCOORD0) : COLOR
{
    float4 c = tex2D(src, uv);
    float3 i = saturate(c.rgb) * (255.0 / 256.0) + 0.5 / 256.0;
    float3 o;
    o.r = tex2D(lut, float2(i.r, 0.5)).r;
    o.g = tex2D(lut, float2(i.g, 0.5)).g;
    o.b = tex2D(lut, float2(i.b, 0.5)).b;
    return float4(o, c.a);
}
