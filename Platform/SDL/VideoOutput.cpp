#include "VideoOutput.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <list>

//----------------------------------------------------------------------------------------------------------------------
VideoOutput::~VideoOutput()
{
	SDL_DestroyTexture(_texture);
}

//----------------------------------------------------------------------------------------------------------------------
unsigned int VideoOutput::Update(SDL_Renderer* renderer, IS315_5313& vdp, bool running, bool showBorders, bool pal)
{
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
		Uint32* targetLine = &_pixels[(size_t)(y * _width)];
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

	// Create the texture again if the size changed
	if ((_texture == nullptr) || (_textureWidth != _width) || (_textureHeight != _height))
	{
		SDL_DestroyTexture(_texture);
		_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBX32, SDL_TEXTUREACCESS_STREAMING, _width, _height);
		_textureWidth = _width;
		_textureHeight = _height;
	}
	SDL_UpdateTexture(_texture, nullptr, _pixels.data(), _width * 4);
	return newFrames;
}

//----------------------------------------------------------------------------------------------------------------------
void VideoOutput::Draw(SDL_Renderer* renderer, const SDL_FRect& area, bool wholeMultiples, bool smooth, const ImVec2& uiScale)
{
	if ((_texture == nullptr) || (_height == 0))
	{
		return;
	}
	double height = std::min((double)area.h, (double)area.w / _aspectRatio);
	if (wholeMultiples && (height >= _height))
	{
		height = std::floor(height / _height) * _height;
	}
	SDL_FRect target;
	target.w = (float)std::round(height * _aspectRatio);
	target.h = (float)std::round(height);
	target.x = std::floor(area.x + ((area.w - target.w) / 2));
	target.y = std::floor(area.y + ((area.h - target.h) / 2));

	_position = ImVec2(target.x / uiScale.x, target.y / uiScale.y);
	_size = ImVec2(target.w / uiScale.x, target.h / uiScale.y);

	// Pixels are never a whole number wide, so the nearest pixel would give uneven columns. The pixel art mode only blends the
	// edges.
	SDL_ScaleMode scaleMode = SDL_SCALEMODE_LINEAR;
	if (!smooth)
	{
#if SDL_VERSION_ATLEAST(3, 4, 0)
		scaleMode = SDL_SCALEMODE_PIXELART;
#else
		scaleMode = SDL_SCALEMODE_NEAREST;
#endif
	}
	SDL_SetTextureScaleMode(_texture, scaleMode);
	SDL_RenderTexture(renderer, _texture, nullptr, &target);
}

//----------------------------------------------------------------------------------------------------------------------
void VideoOutput::Clear()
{
	SDL_DestroyTexture(_texture);
	_texture = nullptr;
	_pixels.clear();
	_lines.clear();
	_width = 0;
	_height = 0;
}

//----------------------------------------------------------------------------------------------------------------------
bool VideoOutput::SaveImage(const std::string& path) const
{
	if (_pixels.empty())
	{
		return false;
	}
	SDL_Surface* surface = SDL_CreateSurfaceFrom(_width, _height, SDL_PIXELFORMAT_RGBX32, (void*)_pixels.data(), _width * 4);
#if SDL_VERSION_ATLEAST(3, 4, 0)
	bool result = SDL_SavePNG(surface, path.c_str());
#else
	bool result = SDL_SaveBMP(surface, path.c_str());
#endif
	SDL_DestroySurface(surface);
	return result;
}

//----------------------------------------------------------------------------------------------------------------------
// Debugging functions
//----------------------------------------------------------------------------------------------------------------------
bool VideoOutput::GetPixelAt(const ImVec2& position, unsigned int& line, unsigned int& pixel) const
{
	float x = (position.x - _position.x) / _size.x;
	float y = (position.y - _position.y) / _size.y;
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
ImVec2 VideoOutput::GetPosition(unsigned int line, float pixel) const
{
	if (_lines.empty())
	{
		return _position;
	}
	float row = (float)line - (float)_firstLine;
	const Line& entry = _lines[(size_t)std::clamp(row, 0.0f, (float)(_lines.size() - 1))];
	float width = (float)std::max(entry.width, 1u);
	return ImVec2(_position.x + (((pixel - (float)entry.start) / width) * _size.x), _position.y + ((row / (float)_lines.size()) * _size.y));
}

//----------------------------------------------------------------------------------------------------------------------
void VideoOutput::DrawOverlays(ImDrawList& drawList, const IS315_5313& vdp) const
{
	if (_lines.empty())
	{
		return;
	}
	drawList.PushClipRect(_position, ImVec2(_position.x + _size.x, _position.y + _size.y));
	if (vdp.GetVideoShowBoundaryActiveImage())
	{
		unsigned int startX;
		unsigned int endX;
		unsigned int startY;
		unsigned int endY;
		vdp.GetImageBufferActiveScanPosY(_plane, startY, endY);
		vdp.GetImageBufferActiveScanPosX(_plane, startY, startX, endX);
		drawList.AddRect(GetPosition(startY, (float)startX), GetPosition(endY, (float)endX), IM_COL32(0, 255, 0, 255));
	}
	auto drawSafeArea = [&](float margin, ImU32 color)
	{
		drawList.AddRect(ImVec2(_position.x + (_size.x * margin), _position.y + (_size.y * margin)), ImVec2(_position.x + (_size.x * (1 - margin)), _position.y + (_size.y * (1 - margin))), color);
	};
	if (vdp.GetVideoShowBoundaryTitleSafe())
	{
		drawSafeArea(0.1f, IM_COL32(204, 204, 0, 255));
	}
	if (vdp.GetVideoShowBoundaryActionSafe())
	{
		drawSafeArea(0.05f, IM_COL32(204, 0, 0, 255));
	}
	if (vdp.GetVideoEnableSpriteBoxing())
	{
		std::list<IS315_5313::SpriteBoundaryLineEntry> lines = vdp.GetSpriteBoundaryLines(_plane);
		for (const IS315_5313::SpriteBoundaryLineEntry& line : lines)
		{
			drawList.AddLine(GetPosition((unsigned int)std::max(line.linePosYStart, 0), (float)line.linePosXStart), GetPosition((unsigned int)std::max(line.linePosYEnd, 0), (float)line.linePosXEnd), IM_COL32(255, 255, 255, 200));
		}
	}
	if (vdp.GetVideoHighlightRenderPos() && vdp.GetCurrentRenderPosOnScreen())
	{
		// A single pixel is hard to see, so draw lines across the picture as well
		unsigned int line = vdp.GetCurrentRenderPosScreenY();
		float pixel = (float)vdp.GetCurrentRenderPosScreenX();
		ImVec2 start = GetPosition(line, pixel);
		ImVec2 end = GetPosition(line + 1, pixel + 1);
		drawList.AddRectFilled(ImVec2(_position.x, start.y), ImVec2(_position.x + _size.x, end.y), IM_COL32(255, 0, 0, 90));
		drawList.AddRectFilled(ImVec2(start.x - 1, start.y - 1), ImVec2(end.x + 1, end.y + 1), IM_COL32(255, 0, 0, 255));
	}
	drawList.PopClipRect();
}
