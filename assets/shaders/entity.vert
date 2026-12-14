#version 100
precision highp float;

attribute vec3 aPos;
attribute vec2 aUV;
attribute vec4 aColor;

uniform mat4 uMVP;

varying vec2 vUV;
varying vec4 vColor;

void main() {
    gl_Position = uMVP * vec4(aPos, 1.0);
    vUV = aUV;
    vColor = aColor;
}
