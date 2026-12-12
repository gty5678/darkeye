#version 440

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vLocal;
layout(location = 2) in float vShape;
layout(location = 0) out vec4 fragColor;

void main()
{
    float coverage = 1.0;
    if (vShape == 1.0 || vShape == -1.0) {
        float dist = abs(vLocal.x);
        float edge = min(fwidth(dist), 0.5);
        coverage = 1.0 - smoothstep(1.0 - edge, 1.0, dist);
        if (vShape < 0.0) {
            float dashDist = abs(mod(vLocal.y + 5.0, 10.0) - 5.0);
            float dashEdge = clamp(0.5 * fwidth(vLocal.y), 0.01, 1.0);
            coverage *= 1.0 - smoothstep(3.0 - dashEdge, 3.0 + dashEdge, dashDist);
        }
    } else if (vShape >= 1.5) {
        float dist = length(vLocal);
        float edge = fwidth(dist);
        coverage = 1.0 - smoothstep(1.0 - edge, 1.0 + edge, dist);
        if (vShape > 2.0) {
            float inner = vShape - 2.0;
            coverage *= smoothstep(inner - edge, inner + edge, dist);
        }
    }

    float alpha = vColor.a * coverage;
    if (alpha < 0.001) {
        discard;
    }
    fragColor = vec4(vColor.rgb, alpha);
}


