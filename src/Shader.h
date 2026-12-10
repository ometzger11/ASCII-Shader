#pragma once

#include <glad/gl.h>
#include <glm/glm.hpp>

class Shader {
public:
    Shader(const char* vertexSrc, const char* fragmentSrc);
    ~Shader();
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;

    void use() const { glUseProgram(program_); }
    GLuint id() const { return program_; }

    void set(const char* name, float v) const;
    void set(const char* name, int v) const;
    void set(const char* name, const glm::vec3& v) const;
    void set(const char* name, const glm::mat4& m) const;

private:
    GLuint program_ = 0;
};
