Texture2D<float> Visibility : register(t0, space0);
RWStructuredBuffer<float> Witness : register(u0, space0);

[numthreads(1, 1, 1)]
void vice_ao_temporal_readback_cs(uint3 id : SV_DispatchThreadID) {
    if (any(id != uint3(0, 0, 0))) return;
    Witness[0] = Visibility.Load(int3(1, 1, 0));
}
