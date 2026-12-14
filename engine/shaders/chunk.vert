#version 100
precision highp float;

attribute vec3 aPos;
attribute vec2 aLocalUV;
attribute vec4 aData; // x=tile, y=sky(0..1), z=block(0..1), w=shade(0..1)

uniform mat4 uVP;
uniform vec3 uChunkOrigin;
uniform vec3 uCameraPos;

varying vec2 vLocalUV;
varying float vTile;
varying float vSky;
varying float vBlk;
varying float vShade;
varying float vFogDist;

void main() {
    vec3 worldPos = uChunkOrigin + aPos;
    gl_Position = uVP * vec4(worldPos, 1.0);
    vLocalUV = aLocalUV;
    vTile = aData.x;
    vSky = aData.y / 255.0;
    vBlk = aData.z / 255.0;
    vShade = aData.w / 255.0;
    vFogDist = length(worldPos - uCameraPos);
}
