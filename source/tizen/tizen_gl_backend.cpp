#define GL_GLEXT_PROTOTYPES
#include "gl_backend.h"
#include "lura.h"
#include "font_atlas.h"
#include <GLES2/gl2.h>
#include <cstddef>
#include <vector>

namespace lura {
static GLuint g_vbo = 0, g_prog = 0, g_fontTex = 0;
static GLint g_uProj = -1, g_uUseTex = -1, g_uTex = -1;
static int g_winW = 1920, g_winH = 1080;

static const char* VS_CODE = R"(
attribute vec2 a_pos;
attribute vec2 a_uv;
attribute vec4 a_col;
uniform mat4 u_proj;
varying vec2 v_uv;
varying vec4 v_col;
void main() {
    v_uv = a_uv;
    v_col = a_col;
    gl_Position = u_proj * vec4(a_pos, 0.0, 1.0);
})";

static const char* FS_CODE = R"(
precision mediump float;
varying vec2 v_uv;
varying vec4 v_col;
uniform sampler2D u_tex;
uniform int u_useTex;
void main() {
    if (u_useTex == 1) gl_FragColor = vec4(v_col.rgb, v_col.a * texture2D(u_tex, v_uv).a);
    else gl_FragColor = v_col;
})";

static GLuint compileShader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    return sh;
}

bool glBackendInit(int width, int height) {
    g_winW = width > 0 ? width : 1920;
    g_winH = height > 0 ? height : 1080;

    GLuint vs = compileShader(GL_VERTEX_SHADER, VS_CODE);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, FS_CODE);
    g_prog = glCreateProgram();
    glAttachShader(g_prog, vs);
    glAttachShader(g_prog, fs);
    glBindAttribLocation(g_prog, 0, "a_pos");
    glBindAttribLocation(g_prog, 1, "a_uv");
    glBindAttribLocation(g_prog, 2, "a_col");
    glLinkProgram(g_prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    g_uProj = glGetUniformLocation(g_prog, "u_proj");
    g_uUseTex = glGetUniformLocation(g_prog, "u_useTex");
    g_uTex = glGetUniformLocation(g_prog, "u_tex");

    glGenTextures(1, &g_fontTex);
    glBindTexture(GL_TEXTURE_2D, g_fontTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, FONT_ATLAS_W, FONT_ATLAS_H, 0, GL_ALPHA, GL_UNSIGNED_BYTE, fontAtlas());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, SCENE_MAX_VERTS * 4 * sizeof(SceneVertex), nullptr, GL_STREAM_DRAW);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glViewport(0, 0, g_winW, g_winH);
    return true;
}

void glBackendResize(int width, int height) {
    g_winW = width > 0 ? width : 1;
    g_winH = height > 0 ? height : 1;
    glViewport(0, 0, g_winW, g_winH);
}

void glBackendRender(const Scene& scene) {
    glClearColor(scene.bgR / 255.0f, scene.bgG / 255.0f, scene.bgB / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (scene.nVerts == 0 || scene.nPrims == 0) return;

    static std::vector<SceneVertex> solidTris;
    static std::vector<SceneVertex> textTris;
    solidTris.clear();
    textTris.clear();

    for (uint32_t i = 0; i < scene.nPrims; ++i) {
        const ScenePrim& p = scene.prims[i];
        if (p.count == 0) continue;
        if (p.kind == PRIM_TEXT_QUADS) {
            for (uint32_t q = 0; q + 3 < p.count; q += 4) {
                const auto& v0 = scene.verts[p.start + q];
                const auto& v1 = scene.verts[p.start + q + 1];
                const auto& v2 = scene.verts[p.start + q + 2];
                const auto& v3 = scene.verts[p.start + q + 3];
                textTris.insert(textTris.end(), {v0, v1, v2, v0, v2, v3});
            }
        } else if (p.kind == PRIM_TRI_STRIP) {
            for (uint32_t k = 0; k + 2 < p.count; ++k) {
                const auto& v0 = scene.verts[p.start + k];
                const auto& v1 = scene.verts[p.start + k + 1];
                const auto& v2 = scene.verts[p.start + k + 2];
                if (k & 1) solidTris.insert(solidTris.end(), {v1, v0, v2});
                else       solidTris.insert(solidTris.end(), {v0, v1, v2});
            }
        } else if (p.kind == PRIM_TRI_FAN) {
            const auto& v0 = scene.verts[p.start];
            for (uint32_t k = 1; k + 1 < p.count; ++k) {
                solidTris.insert(solidTris.end(), {v0, scene.verts[p.start + k], scene.verts[p.start + k + 1]});
            }
        } else {
            for (uint32_t k = 0; k < p.count; ++k) {
                solidTris.push_back(scene.verts[p.start + k]);
            }
        }
    }

    size_t solidCount = solidTris.size();
    solidTris.insert(solidTris.end(), textTris.begin(), textTris.end());
    if (solidTris.empty()) return;

    glUseProgram(g_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_fontTex);
    glUniform1i(g_uTex, 0);

    float L = 0.0f, R = (float)g_winW, B = (float)g_winH, T = 0.0f;
    float ortho[16] = {
        2.0f/(R-L), 0, 0, 0,  0, 2.0f/(T-B), 0, 0,
        0, 0, -1.0f, 0,       -(R+L)/(R-L), -(T+B)/(T-B), 0, 1.0f
    };
    glUniformMatrix4fv(g_uProj, 1, GL_FALSE, ortho);

    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, solidTris.size() * sizeof(SceneVertex), solidTris.data(), GL_STREAM_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (void*)offsetof(SceneVertex, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), (void*)offsetof(SceneVertex, u));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SceneVertex), (void*)offsetof(SceneVertex, r));

    if (solidCount > 0) {
        glUniform1i(g_uUseTex, 0);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)solidCount);
    }
    if (solidTris.size() > solidCount) {
        glUniform1i(g_uUseTex, 1);
        glDrawArrays(GL_TRIANGLES, (GLint)solidCount, (GLsizei)(solidTris.size() - solidCount));
    }
}

void glBackendShutdown() {
    if (g_vbo) glDeleteBuffers(1, &g_vbo);
    if (g_fontTex) glDeleteTextures(1, &g_fontTex);
    if (g_prog) glDeleteProgram(g_prog);
}
} // namespace lura
