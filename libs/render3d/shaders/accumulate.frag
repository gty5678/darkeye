#version 440
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 fragColor;
layout(binding = 0) uniform sampler2D currentScene;
layout(std140, binding = 1) uniform Present { vec4 params; vec4 clearColor; };
layout(binding = 2) uniform sampler2D previousMean;
void main()
{
    vec4 sampleColor=texture(currentScene,uv);
    fragColor=params.w>=1.0?sampleColor:mix(texture(previousMean,uv),sampleColor,params.w);
}
