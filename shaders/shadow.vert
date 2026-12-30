#version 460

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inUV;

layout(set = 0, binding = 0) uniform FrameUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    mat4 lightSpaceMatrix;
    vec4 sunDirectionIntensity; // xyz = normalized dir toward sun, w = intensity
    vec4 sunColorAmbient;       // rgb = sun color, a = ambient strength
    vec4 cameraPosTime;         // xyz = camera world pos, w = elapsed time (s)
    vec4 waterParams;           // x = waveSpeed, y = waveHeight, z = waterLevel, w = reserved
    vec4 psxParams;             // x = enabled, y = internalWidth, z = internalHeight, w = ditherStrength
    vec4 psxConfig;             // x = vertexSnapStrength, y = reserved, z = color15Bit, w = fogFar
    vec4 fogColorIndoor;        // rgb = fog/horizon color, w = indoorMode (0=outdoor, 1=dungeon)
    vec4 pointLightPosRadius[8];
    vec4 pointLightColorIntensity[8];
} ubo;

layout(push_constant) uniform PushConstants {
    mat4 model;
    int debugView;
    int materialType; // 0=Solid, 1=Water, 2=Skybox, 3=FoliageCutout, 4=TexturedOpaque, 5=TexturedCutout, 6=EmissiveFlame
    int textureIndex;
    float pad1;
} pc;

layout(location = 0) out vec2 fragUV;

void main() {
    fragUV = inUV;
    gl_Position = ubo.lightSpaceMatrix * pc.model * vec4(inPos, 1.0);
}
