#version 460

layout(location = 0) in vec2 fragUV;

layout(set = 0, binding = 2) uniform sampler2DArray foliageTextures;

layout(push_constant) uniform PushConstants {
    mat4 model;
    int debugView;
    int materialType; // 0 = Solid, 1 = Water, 2 = Skybox, 3 = Alpha-Cutout Foliage
    int textureIndex;
    float pad1;
} pc;

void main() {
    if (pc.materialType == 3 || pc.materialType == 5) {
        float alpha = texture(foliageTextures, vec3(fragUV, float(pc.textureIndex))).a;
        if (alpha < 0.45) {
            discard;
        }
    }
}
