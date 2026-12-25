#pragma once
// SETTINGS: change numbers, save and build again

const float FLAKES_PER_PIXEL   = 0.20f;  // how many flakes for 1 pixel of screen width
const float FLAKE_MIN_RADIUS   = 1.3f;   // size of smallest flakes
const float FLAKE_MAX_RADIUS   = 3.8f;   // size of biggest flakes
const float FALL_SPEED         = 1.0f;   // 1.0 = normal, 2.0 = two times faster
const float WIND_STRENGTH      = 18.0f;  // how much flakes move left and right

const float SNOW_MAX_HEIGHT    = 26.0f;  // how high the snow can be
const float SNOW_UNEVENNESS    = 0.45f;  // 0 = flat, 0.8 = very bumpy
const float SNOW_GROW          = 3.0f;   // how much snow one flake adds
const float SNOW_SOFTNESS      = 0.6f;   // how fast small bumps become smooth

const float BRUSH_RADIUS       = 36.0f;  // how wide the mouse cleans snow
const float WINDOW_SHAKE       = 120.0f; // smaller number = more snow falls when window moves


// GitHub repository where new versions are: "user/repository"
const wchar_t* const GITHUB_REPO = L"VoxelKat/DesktopSnow";
