#pragma once
#include <cmath>
#include "../shared/bindings.h"

namespace lu {
// D3D row vectors. A sphere outside any of the six clip planes is
// excluded. A surviving sphere is a candidate, not a pixel visibility test.
inline int overlapsView(const float (&sphere)[4],const D3DMATRIX& view,const D3DMATRIX& clip) {
    if (!(sphere[3]>0)) return -1;
    for (float value:sphere) if (!std::isfinite(value)) return -1;
    double c[4]{};
    for (int i=0;i<4;++i)
        for (int j=0;j<4;++j)
            for (int k=0;k<4;++k)
                c[i]+=(k==3 ? 1.0 : sphere[k])*view.m[k][j]*clip.m[j][i];
    // LU's view is rigid, so the sphere radius is unchanged in view space.
    for (int axis=0;axis<3;++axis) for (int sign:{1,-1}) {
        const bool nearPlane=axis==2 && sign==1;
        double length2=0;
        for (int j=0;j<3;++j) {
            double n=(nearPlane ? 0.0 : clip.m[j][3])+sign*clip.m[j][axis];
            length2+=n*n;
        }
        double distance=(nearPlane ? 0.0 : c[3])+sign*c[axis];
        if (!(length2>0) || !std::isfinite(distance)) return -1;
        if (distance < -sphere[3]*std::sqrt(length2)) return 0;
    }
    return 1;
}
// LOT 3964, near LOD only. Wonderland sweep 81184-333254328 verified
// one opaque triangle list with float3 position at offset zero.
inline bool mailboxCandidate(const lot::Visibility& row,int camera,int shadow,bool submitted) {
    const auto& b=row.mesh;
    return !submitted && camera==0 && shadow==1 && b.lot==3964 && b.object &&
        b.vertices==991 && b.stride==36 && b.vb && b.ib &&
        !(row.flags&1) && row.hiddenAncestor==-1 && row.lodChild==0 && row.activeChild==0;
}

inline bool mailboxWorld(const lot::Transform& t,D3DMATRIX& world) {
    if (!(t.scale>0) || !std::isfinite(t.scale)) return false;
    world={};
    world._44=1;
    for (int i=0;i<3;++i) {
        if (!std::isfinite(t.position[i])) return false;
        world.m[3][i]=t.position[i];
        for (int j=0;j<3;++j) {
            // NiTransform acts on column vectors. D3D here uses row vectors.
            world.m[j][i]=t.scale*t.rotation[i][j];
            if (!std::isfinite(world.m[j][i])) return false;
        }
    }
    return true;
}
} // namespace lu
