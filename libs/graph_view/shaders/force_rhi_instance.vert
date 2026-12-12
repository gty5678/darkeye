#version 440
layout(location = 0) in vec4 positions;
layout(location = 1) in vec4 shape;
layout(location = 2) in vec4 color;
layout(std140, binding = 0) uniform Transform { mat4 uMvp; vec4 options; };
layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vLocal;
layout(location = 2) out float vShape;
void main() {
    int v = gl_VertexIndex % 9;
    vec2 x = positions.xy;
    vColor = color;
    vLocal = vec2(0.0);
    vShape = shape.z;
    if (shape.z >= 1.5) {
        const vec2 corners[6] = vec2[6](vec2(-1,-1),vec2(1,-1),vec2(1,1),vec2(-1,-1),vec2(1,1),vec2(-1,1));
        if (v < 6) { vLocal = corners[v] * 1.2; x += vLocal * shape.x; }
        else vColor.a = 0.0;
    } else {
        vec2 delta = positions.zw - positions.xy;
        float len = length(delta);
        vec2 dir = delta / max(len, 1e-6);
        vec2 normal = vec2(-dir.y, dir.x);
        float laneLimit = 0.85 * min(shape.x, shape.y);
        float lane = clamp(shape.w, -laneLimit, laneLimit);
        vec2 trim = sqrt(max(shape.xy * shape.xy - lane * lane, vec2(0.0)));
        vec2 a = positions.xy + dir * trim.x + normal * lane;
        vec2 b = positions.zw - dir * trim.y + normal * lane;
        bool thin = shape.z == 0.0 || shape.z == -2.0;
        float width = options.x * (thin ? 0.75 : 1.0);
        if (len <= shape.x + shape.y + 1e-5) vColor.a = 0.0;
        if (v < 6) {
            const int ends[6] = int[6](0,0,1,0,1,1);
            const float sides[6] = float[6](1,-1,-1,1,-1,1);
            float along = float(ends[v]);
            x = mix(a, b, along) + normal * sides[v] * width;
            vLocal = vec2(sides[v], along * (len - trim.x - trim.y) * options.w);
            vShape = shape.z == -2.0 ? -1.0 : 1.0;
        } else {
            vShape = 0.0;
            bool arrow = shape.z == -1.0;
            if (options.z < 0.5 || !arrow) vColor.a = 0.0;
            x = v == 6 ? b : b - dir * 4.0 * options.y + normal * (v == 7 ? 1.5 : -1.5) * options.y;
        }
    }
    gl_Position = uMvp * vec4(x, 0.0, 1.0);
}
