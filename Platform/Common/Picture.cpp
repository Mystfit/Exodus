#include "Picture.h"
#include <algorithm>
#include <string.h>

//----------------------------------------------------------------------------------------------------------------------
unsigned int Picture::Update(IS315_5313& vdp, bool running, bool showBorders, bool pal, bool& changed)
{
	changed = false;
	unsigned int frameToken = vdp.GetImageLastRenderedFrameToken();
	unsigned int newFrames = frameToken - _lastFrameToken;
	bool showDrawing = vdp.GetVideoSingleBuffering();

	// If the system stopped at the end of a picture, the VDP hasn't moved on to the next one yet
	bool showFinished = !running && vdp.GetImageDrawingBufferAtVSync();
	if ((newFrames == 0) && (showBorders == _lastShowBorders) && (showFinished == _lastShowFinished) && !showDrawing)
	{
		return 0;
	}
	_lastFrameToken = frameToken;
	_lastShowBorders = showBorders;
	_lastShowFinished = showFinished;

	// Find the part of each line to show. The width can be changed between lines.
	unsigned int plane = (showDrawing || showFinished)? vdp.GetImageDrawingBufferPlaneNo(): vdp.GetImageCompletedBufferPlaneNo();
	vdp.LockImageBufferData(plane);
	unsigned int startY = 0;
	unsigned int endY = vdp.GetImageBufferLineCount(plane);
	if (!showBorders)
	{
		vdp.GetImageBufferActiveScanPosY(plane, startY, endY);
	}
	endY = std::min(endY, IS315_5313::ImageBufferHeight + 0u);
	std::vector<Line> lines;
	unsigned int minimumWidth = IS315_5313::ImageBufferWidth;
	unsigned int maximumWidth = 0;
	for (unsigned int y = startY; y < endY; ++y)
	{
		unsigned int startX = 0;
		unsigned int endX = vdp.GetImageBufferLineWidth(plane, y);
		if (!showBorders)
		{
			vdp.GetImageBufferActiveScanPosX(plane, y, startX, endX);
		}
		endX = std::min(endX, IS315_5313::ImageBufferWidth + 0u);
		Line line = {startX, (endX > startX)? (endX - startX): 0};
		lines.push_back(line);
		minimumWidth = std::min(minimumWidth, line.width);
		maximumWidth = std::max(maximumWidth, line.width);
	}
	if (maximumWidth == 0)
	{
		vdp.UnlockImageBufferData(plane);
		return newFrames;
	}

	// Copy the picture. If the width does change, stretch every line to one that both 256 and 320 pixels fit into exactly.
	_width = (minimumWidth == maximumWidth)? (int)maximumWidth: 1280;
	_height = (int)lines.size();
	_pixels.resize((size_t)(_width * _height));
	const unsigned char* source = vdp.GetImageBufferData(plane);
	for (int y = 0; y < _height; ++y)
	{
		const unsigned char* sourceLine = source + ((((startY + (unsigned int)y) * IS315_5313::ImageBufferWidth) + lines[y].start) * 4);
		unsigned int* targetLine = &_pixels[(size_t)(y * _width)];
		if ((int)lines[y].width == _width)
		{
			memcpy(targetLine, sourceLine, (size_t)_width * 4);
			continue;
		}
		for (int x = 0; x < _width; ++x)
		{
			memcpy(&targetLine[x], sourceLine + ((((unsigned int)x * lines[y].width) / (unsigned int)_width) * 4), 4);
		}
	}
	vdp.UnlockImageBufferData(plane);
	_plane = plane;
	_firstLine = startY;
	_lines = std::move(lines);

	// Pixels aren't square. In the 320 pixel mode, they're 32:35 on NTSC televisions. The 256 pixel mode covers the same width, so
	// its pixels are wider.
	double pixelAspectRatio = pal? 1.109: (32.0 / 35.0);
	if (maximumWidth < 300)
	{
		pixelAspectRatio *= 320.0 / 256.0;
	}
	_aspectRatio = ((double)maximumWidth * pixelAspectRatio) / (double)_height;
	changed = true;
	return newFrames;
}

//----------------------------------------------------------------------------------------------------------------------
void Picture::Clear()
{
	_pixels.clear();
	_lines.clear();
	_width = 0;
	_height = 0;
}

//----------------------------------------------------------------------------------------------------------------------
bool Picture::GetPixelAt(float x, float y, unsigned int& line, unsigned int& pixel) const
{
	if (_lines.empty() || !(x >= 0) || !(x < 1) || !(y >= 0) || !(y < 1))
	{
		return false;
	}
	size_t row = std::min((size_t)(y * (float)_lines.size()), _lines.size() - 1);
	line = _firstLine + (unsigned int)row;
	pixel = _lines[row].start + (unsigned int)(x * (float)_lines[row].width);
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
void Picture::GetPosition(unsigned int line, float pixel, float& x, float& y) const
{
	x = 0;
	y = 0;
	if (_lines.empty())
	{
		return;
	}
	float row = (float)line - (float)_firstLine;
	const Line& entry = _lines[(size_t)std::clamp(row, 0.0f, (float)(_lines.size() - 1))];
	x = (pixel - (float)entry.start) / (float)std::max(entry.width, 1u);
	y = row / (float)_lines.size();
}
