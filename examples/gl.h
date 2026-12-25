// The few OpenGL 3.3 functions that example.c needs, loaded through GLFW so that the example has no other dependencies.
// There is nothing about SSBUMP in here. A real program would use a loader such as glad.

#ifndef EXAMPLE_GL_H
#define EXAMPLE_GL_H

#include <GLFW/glfw3.h>
#include <stdio.h>

#ifdef _WIN32
#define EXAMPLE_GLCALL __stdcall
#else
#define EXAMPLE_GLCALL
#endif

// Some systems only have the OpenGL 1.1 names
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#endif

#define EXAMPLE_GL_FUNCTIONS(X)                                                                                                    \
    X(GLuint, CreateShader, (GLenum type))                                                                                         \
    X(void, ShaderSource, (GLuint shader, GLsizei count, const char *const *text, const GLint *length))                            \
    X(void, CompileShader, (GLuint shader))                                                                                        \
    X(void, GetShaderiv, (GLuint shader, GLenum name, GLint *value))                                                               \
    X(void, GetShaderInfoLog, (GLuint shader, GLsizei size, GLsizei *length, char *log))                                           \
    X(GLuint, CreateProgram, (void))                                                                                               \
    X(void, AttachShader, (GLuint program, GLuint shader))                                                                         \
    X(void, LinkProgram, (GLuint program))                                                                                         \
    X(void, GetProgramiv, (GLuint program, GLenum name, GLint *value))                                                             \
    X(void, GetProgramInfoLog, (GLuint program, GLsizei size, GLsizei *length, char *log))                                         \
    X(void, UseProgram, (GLuint program))                                                                                          \
    X(GLint, GetUniformLocation, (GLuint program, const char *name))                                                               \
    X(void, Uniform1i, (GLint location, GLint x))                                                                                  \
    X(void, Uniform1f, (GLint location, GLfloat x))                                                                                \
    X(void, Uniform3f, (GLint location, GLfloat x, GLfloat y, GLfloat z))                                                          \
    X(void, GenVertexArrays, (GLsizei count, GLuint *arrays))                                                                      \
    X(void, BindVertexArray, (GLuint array))                                                                                       \
    X(void, ActiveTexture, (GLenum texture))                                                                                       \
    X(void, GenerateMipmap, (GLenum target))

// Named exGl* so that they cannot clash with a system header that already declares them
#define X(result, name, arguments)                                                                                                 \
    typedef result(EXAMPLE_GLCALL *exGl##name##Type) arguments;                                                                    \
    static exGl##name##Type exGl##name;
EXAMPLE_GL_FUNCTIONS(X)
#undef X

static int
load_gl(void)
{
#define X(result, name, arguments)                                                                                                 \
    exGl##name = (exGl##name##Type)glfwGetProcAddress("gl" #name);                                                                 \
    if (!exGl##name) {                                                                                                             \
        fprintf(stderr, "OpenGL function gl%s is missing\n", #name);                                                               \
        return 0;                                                                                                                  \
    }
    EXAMPLE_GL_FUNCTIONS(X)
#undef X
    return 1;
}

#endif
