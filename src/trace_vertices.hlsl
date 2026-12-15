// Route one float4 per input vertex to a diagnostic row.
float4 Row : register(c0);
void TraceVS(float3 position : POSITION, float x : TEXCOORD0,
             out float4 clip : POSITION, out float4 data : TEXCOORD0) {
    clip=float4(x,Row.x,0.5,1);
    data=float4(position,1);
}
float4 TracePS(float4 data : TEXCOORD0) : COLOR { return data; }
