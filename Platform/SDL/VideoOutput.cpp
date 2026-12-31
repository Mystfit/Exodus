#include "VideoOutput.h"
#include <algorithm>
#include <cmath>

//----------------------------------------------------------------------------------------------------------------------
VideoOutput::~VideoOutput()
{
	SDL_DestroyTexture(_texture);
}

//----------------------------------------------------------------------------------------------------------------------
unsigned int VideoOutput::Update(SDL_Renderer* renderer, IS315_5313& vdp, bool running, bool showBorders, bool pal)
{
	bool changed;
	unsigned int newFrames = _picture.Update(vdp, running, showBorders, pal, changed);
	if (!changed)
	{
		return newFrames;
	}

	// Create the texture again if the size changed
	int width = _picture.GetWidth();
	int height = _picture.GetHeight();
	if ((_texture == nullptr) || (_textureWidth != width) || (_textureHeight != height))
	{
		SDL_DestroyTexture(_texture);
		_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBX32, SDL_TEXTUREACCESS_STREAMING, width, height);
		_textureWidth = width;
		_textureHeight = height;
	}
	SDL_UpdateTexture(_texture, nullptr, _picture.GetPixels(), width * 4);
	return newFrames;
}

//----------------------------------------------------------------------------------------------------------------------
void VideoOutput::Draw(SDL_Renderer* renderer, const SDL_FRect& area, bool wholeMultiples, bool smooth, const ImVec2& uiScale)
{
	if ((_texture == nullptr) || _picture.IsEmpty())
	{
		return;
	}
	double aspectRatio = _picture.GetAspectRatio();
	double height = std::min((double)area.h, (double)area.w / aspectRatio);
	if (wholeMultiples && (height >= _picture.GetHeight()))
	{
		height = std::floor(height / _picture.GetHeight()) * _picture.GetHeight();
	}
	SDL_FRect target;
	target.w = (float)std::round(height * aspectRatio);
	target.h = (float)std::round(height);
	target.x = std::floor(area.x + ((area.w - target.w) / 2));
	target.y = std::floor(area.y + ((area.h - target.h) / 2));

	_view.SetArea(ImVec2(target.x / uiScale.x, target.y / uiScale.y), ImVec2(target.w / uiScale.x, target.h / uiScale.y));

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
	_picture.Clear();
}

//----------------------------------------------------------------------------------------------------------------------
bool VideoOutput::SaveImage(const std::string& path) const
{
	if (_picture.IsEmpty())
	{
		return false;
	}
	SDL_Surface* surface = SDL_CreateSurfaceFrom(_picture.GetWidth(), _picture.GetHeight(), SDL_PIXELFORMAT_RGBX32, (void*)_picture.GetPixels(), _picture.GetWidth() * 4);
#if SDL_VERSION_ATLEAST(3, 4, 0)
	bool result = SDL_SavePNG(surface, path.c_str());
#else
	bool result = SDL_SaveBMP(surface, path.c_str());
#endif
	SDL_DestroySurface(surface);
	return result;
}
