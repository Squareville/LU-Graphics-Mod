float UnlitGate(float3 scene)
{
    return smoothstep(0.75, 1.0, max(scene.r, max(scene.g, scene.b)));
}
