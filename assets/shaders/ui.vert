#version 100
precision highp float;

attribute vec2 aPos;
attribute vec2 aUV;
attribute vec4 aColor;

uniform mat4 uOrtho;

varying vec2 vUV;
varying vec4 vColor;

void main() {
    gl_Position = uOrtho * vec4(aPos, 0.0, 1.0);
    vUV = aUV;
    vColor = aColor;
}
