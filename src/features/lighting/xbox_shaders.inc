// CoCFix lighting - sources of the built-in Xbox profile (spec section 5, lighting report terms 1, 3, 4).
// Included inside namespace lighting by lighting_profile.cpp. Parameters arrive as #defines.

// Term 1: lightmap ramp. LM' = LM * c0 + (1 - c0), c0 = LightmapsRamp uploaded by the engine
// (0x471DB1 / 0x472391). RAMP_OVERRIDE=1 uses the RAMP parameter instead.
static const char kXboxLmapPsh[] = R"(ps_1_1
// BackgroundDiffuseLmap (CoCFix Xbox profile): t0 diffuse, t2 lightmap, v0 vertex colour
#if RAMP_OVERRIDE
def c7, RAMP, RAMP, RAMP, 1
#define RAMPC c7
#else
#define RAMPC c0
#endif
tex t0
tex t2
mul r1.rgb, 1-t2, RAMPC      // c*(1-LM); 1-r1 = LM*c + (1-c) (no modifiers on constants in ps_1_x)
mul r0.rgb, 1-r1, t0
+mul r0.a, t0.a, v0.a
mul_x2 r0.rgb, r0, v0
)";

static const char kXboxLmapDetailPsh[] = R"(ps_1_1
// BackgroundDiffuseLmapDetail (CoCFix Xbox profile): t0 diffuse, t1 detail, t2 lightmap
#if RAMP_OVERRIDE
def c7, RAMP, RAMP, RAMP, 1
#define RAMPC c7
#else
#define RAMPC c0
#endif
tex t0
tex t1
tex t2
mul r1.rgb, 1-t2, RAMPC      // c*(1-LM); 1-r1 = LM*c + (1-c)
mul_sat r0.rgb, t0, v0
mul_x2_sat r0.rgb, t1, r0
+mul r0.a, t0.a, v0.a
mul_x2 r0.rgb, 1-r1, r0
)";

// Terms 3 and 4: character overbright (v1.a) and specular (N.H)^SPEC_POWER * gloss.
// One source for SkinningBump_0, SkinningBump_0_Damage, SkinningBumpSpec_16 and
// SkinningBumpSpec_16_Damage; the manager defines HAS_SPEC and HAS_DAMAGE from the name.
static const char kXboxSkinningHlsl[] = R"(// entry: main  profile: ps_2_0
// Skinning (CoCFix Xbox profile). Inputs as written by the skinning vertex shaders.
sampler2D sDiffuse : register(s0);
sampler2D sNormal  : register(s1);
sampler2D sDamage  : register(s2);
float4 cAmbient     : register(c0);
float4 cNormalTweak : register(c3);

struct PSIn {
    float2 uv0      : TEXCOORD0;   // diffuse
    float2 uv1      : TEXCOORD1;   // normal map
    float2 uv2      : TEXCOORD2;   // damage
    float3 halfVec  : TEXCOORD3;   // biased half vector
    float4 light    : COLOR0;      // biased light in tangent space, .a = alpha
    float4 lightClr : COLOR1;      // light colour, .a = overbright
};

float4 main(PSIn i) : COLOR
{
    float4 nm = tex2D(sNormal, i.uv1);
    float3 N = (nm.a * cNormalTweak.rgb + nm.rgb) * 2 - 1;
    float ndl = dot(i.light.rgb * 2 - 1, N);
#if !SIGNED_NDL
    ndl = saturate(ndl);
#endif
    float3 d = ndl * i.lightClr.rgb;
    d += d * i.lightClr.a * OVERBRIGHT;
    d += cAmbient.rgb;
#if HAS_DAMAGE
    d = saturate(saturate(d) + (tex2D(sDamage, i.uv2).rgb * 2 - 1));
#endif
    float3 col = tex2D(sDiffuse, i.uv0).rgb * d;
#if HAS_SPEC && SPECULAR
    col += pow(saturate(dot(i.halfVec * 2 - 1, N)), SPEC_POWER) * nm.a * SPEC_STRENGTH;
#endif
    return float4(col, i.light.a);
}
)";
