#include "tier0/platform.h"
#include "tier0/dbg.h"
#include "studiomdl.h"
#include "checkuv.h"
#include <cstdio>

s_texture_t g_texture[MAXSTUDIOSKINS]{};

int main() {
    s_vertexinfo_t verts[3]{};
    verts[0].texcoord = Vector2D(0.0f, 0.0f);
    verts[1].texcoord = Vector2D(1.0f, 0.0f);
    verts[2].texcoord = Vector2D(0.0f, 1.0f);
    s_face_t faces[1]{};
    faces[0].a = 0; faces[0].b = 1; faces[0].c = 2;

    s_source_t source;
    std::snprintf(source.filename, sizeof(source.filename), "checkuv-smoke");
    source.numvertices = 3;
    source.vertex = verts;
    source.numfaces = 1;
    source.face = faces;
    source.nummeshes = 1;
    source.meshindex[0] = 0;
    source.mesh[0].numfaces = 1;
    source.mesh[0].faceoffset = 0;

    CCheckUVCmd check;
    check.ClearCheck(CCheckUVCmd::CHECK_UV_ALL_FLAGS);
    check.SetCheck(CCheckUVCmd::CHECK_UV_FLAG_INVERSE);
    const s_source_t* sources[] = {&source};
    if (!check.CheckUVs(sources, 1)) return 1;

    verts[2].texcoord.y = -0.25f;
    if (check.CheckUVs(sources, 1)) return 2;
    std::puts("Source checkuv inverse-winding smoke passed");
    return 0;
}
