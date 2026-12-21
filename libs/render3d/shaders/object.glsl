layout(std140, binding = 0) uniform Object {
    mat4 mvp;
    mat4 model;
    mat4 normalMatrix;
    vec4 baseColor;
    vec4 eye;
    vec4 material;
    vec4 flags;
    vec4 surface; // normal scale, AO strength, normal texture present, tangent present
    vec4 emission; // linear RGB factor, strength
    vec4 transmission; // factor, IOR, model-space thickness, inverse attenuation distance
    vec4 attenuation; // linear absorption color, base-color anisotropy tap limit
    vec4 sparkle; // time, seed, enabled, base color tile aspect
    vec4 coat; // clearcoat strength, roughness, wrinkle height, diffuse fill
    vec4 iridescence; // factor, film IOR, film thickness nm, disc diffraction strength
    vec4 anisotropy; // strength, rotation radians, packed base color U bounds
};
