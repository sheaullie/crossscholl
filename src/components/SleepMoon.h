#pragma once

#include <GfxRenderer.h>

// The small moon that marks a frame kept on screen while the device sleeps (Quick Resume, Picture show).
namespace sleepmoon {

// One sleep: a moon is wanted on the kept frame, and whether an activity already painted it itself
// (a grayscale picture keeps its gray levels only when the moon is drawn into every grayscale pass).
inline bool wanted = false;
inline bool drawn = false;

// Top-left corner of the moon: bottom left, clear of a rounded bottom corner.
void origin(const GfxRenderer& renderer, int& x, int& y);

// Draws the moon into the buffer of the given render pass: black ink on white in the BW pass, the same levels
// in absolute grayscale planes, and no gray at all in relative ones.
void draw(const GfxRenderer& renderer, GfxRenderer::RenderMode mode, bool absolutePlanes);

}  // namespace sleepmoon
