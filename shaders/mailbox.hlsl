row_major float4x4 LocalToLight : register(c0);

float4 MailboxVS(float3 position : POSITION0) : POSITION0 {
    return mul(float4(position,1),LocalToLight);
}
