// Optional validation kernel. Bind topology, palette extents and normalized
// eight-weight tuples must have passed the regular authoring checks before upload.
// Scalar-word mesh I/O preserves VICE's 44-byte MeshVertex layout on Metal & D3D.
cbuffer SkinDispatch : register(b0) { uint vertexCount; uint jointCount; uint2 reserved; }
StructuredBuffer<uint> bindWords : register(t0);
StructuredBuffer<uint> weightWords : register(t1); // 4 pairs of uint16 joints; 8 float weights
StructuredBuffer<float4> paletteColumns : register(t2);
RWStructuredBuffer<uint> resultWords : register(u0);
RWStructuredBuffer<uint> validVertex : register(u1);

struct Affine { float3 a; float3 b; float3 c; float3 t; };
Affine fetchJoint(uint j) {
    Affine m;
    m.a = paletteColumns[4*j].xyz; m.b = paletteColumns[4*j+1].xyz;
    m.c = paletteColumns[4*j+2].xyz; m.t = paletteColumns[4*j+3].xyz;
    return m;
}

bool applyNormal(Affine m, float3 n, out float3 result) {
    const float3 x=cross(m.b,m.c), y=cross(m.c,m.a), z=cross(m.a,m.b);
    const float det=dot(m.a,x);
    const float scale=length(m.a)*length(m.b)*length(m.c);
    result=0;
    if (!isfinite(det) || !isfinite(scale) || scale == 0 || abs(det)<1e-8*scale) return false;
    result=(x*n.x+y*n.y+z*n.z)/det;
    return all(isfinite(result));
}

[numthreads(64,1,1)]
void vice_skin_deform_cs(uint3 dispatchId:SV_DispatchThreadID) {
    const uint i=dispatchId.x;
    if (i>=vertexCount) return;
    const uint v=11*i, w=12*i;
    validVertex[i]=0;
    uint joints[8]; float weights[8];
    Affine blended=(Affine)0;
    uint strongest=0;
    [unroll] for (uint k=0;k<8;++k) {
        joints[k]=(weightWords[w+(k>>1)]>>(16*(k&1)))&65535;
        weights[k]=asfloat(weightWords[w+4+k]);
        if (joints[k]>=jointCount || !isfinite(weights[k]) || weights[k]<0 || weights[k]>1) return;
        if (weights[k]>weights[strongest]) strongest=k;
        if (weights[k]>0) {
            const Affine m=fetchJoint(joints[k]);
            blended.a+=weights[k]*m.a; blended.b+=weights[k]*m.b;
            blended.c+=weights[k]*m.c; blended.t+=weights[k]*m.t;
        }
    }
    const float3 p=asfloat(uint3(bindWords[v],bindWords[v+1],bindWords[v+2]));
    const float3 n=asfloat(uint3(bindWords[v+6],bindWords[v+7],bindWords[v+8]));
    const float3 position=blended.a*p.x+blended.b*p.y+blended.c*p.z+blended.t;
    float3 normal;
    if (!applyNormal(blended,n,normal)) {
        normal=0;
        [unroll] for(uint j=0;j<8;++j) if(weights[j]>0) {
            float3 jointNormal;
            if (!applyNormal(fetchJoint(joints[j]),n,jointNormal)) return;
            normal+=weights[j]*jointNormal;
        }
    }
    if (dot(normal,normal)<1e-20) {
        if (!applyNormal(fetchJoint(joints[strongest]),n,normal)) return;
    }
    const float norm2=dot(normal,normal);
    if (!all(isfinite(position)) || !isfinite(norm2) || norm2<1e-20) return;
    normal*=rsqrt(norm2);
    resultWords[v]=asuint(position.x);resultWords[v+1]=asuint(position.y);resultWords[v+2]=asuint(position.z);
    resultWords[v+3]=bindWords[v+3];resultWords[v+4]=bindWords[v+4];resultWords[v+5]=bindWords[v+5];
    resultWords[v+6]=asuint(normal.x);resultWords[v+7]=asuint(normal.y);resultWords[v+8]=asuint(normal.z);
    resultWords[v+9]=bindWords[v+9];resultWords[v+10]=bindWords[v+10];
    validVertex[i]=1;
}
