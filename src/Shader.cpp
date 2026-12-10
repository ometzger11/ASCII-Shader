#include "Shader.h"

#include <glm/gtc/type_ptr.hpp>

#include <cstdio>
#include <stdexcept>

namespace {

GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::fprintf(stderr, "Shader compile error:\n%s\n", log);
        glDeleteShader(s);
        throw std::runtime_error("shader compile failed");
    }
    return s;
}

} // namespace

Shader::Shader(const char* vertexSrc, const char* fragmentSrc) {
    GLuint vs = compile(GL_VERTEX_SHADER, vertexSrc);
    GLuint fs = compile(GL_FRAGMENT_SHADER, fragmentSrc);
    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
        std::fprintf(stderr, "Shader link error:\n%s\n", log);
        throw std::runtime_error("shader link failed");
    }
}

Shader::~Shader() { glDeleteProgram(program_); }

void Shader::set(const char* name, float v) const {
    glUniform1f(glGetUniformLocation(program_, name), v);
}
void Shader::set(const char* name, int v) const {
    glUniform1i(glGetUniformLocation(program_, name), v);
}
void Shader::set(const char* name, const glm::vec3& v) const {
    glUniform3fv(glGetUniformLocation(program_, name), 1, glm::value_ptr(v));
}
void Shader::set(const char* name, const glm::mat4& m) const {
    glUniformMatrix4fv(glGetUniformLocation(program_, name), 1, GL_FALSE, glm::value_ptr(m));
}
