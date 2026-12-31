// Copies each picture from the VDP to a texture, and draws it with the correct shape
#ifndef __VIDEOOUTPUT_H__
#define __VIDEOOUTPUT_H__
#include "315-5313/IS315_5313.h"
#include <SDL3/SDL.h>
#include "imgui.h"
#include <string>
#include <vector>

class VideoOutput
{
public:
	~VideoOutput();

	// Copies the last complete picture, if it's new. Returns the number of pictures completed since the last call.
	unsigned int Update(SDL_Renderer* renderer, IS315_5313& vdp, bool running, bool showBorders, bool pal);
	void Draw(SDL_Renderer* renderer, const SDL_FRect& area, bool wholeMultiples, bool smooth, const ImVec2& uiScale);
	void Clear();
	bool SaveImage(const std::string& path) const;

	// Debugging functions. Lines and pixels are numbered from the start of the VDP's image buffer, which includes the borders. They
	// use where the picture was last drawn. GetPixelAt returns false if the position is outside the picture.
	bool GetPixelAt(const ImVec2& position, unsigned int& line, unsigned int& pixel) const;
	ImVec2 GetPosition(unsigned int line, float pixel) const;
	void DrawOverlays(ImDrawList& drawList, const IS315_5313& vdp) const;

private:
	// The part of a line which is shown
	struct Line { unsigned int start; unsigned int width; };

private:
	SDL_Texture* _texture = nullptr;
	int _textureWidth = 0;
	int _textureHeight = 0;
	std::vector<Uint32> _pixels;
	int _width = 0;
	int _height = 0;
	double _aspectRatio = 1.0;
	unsigned int _lastFrameToken = 0;
	bool _lastShowBorders = false;
	bool _lastShowFinished = false;
	unsigned int _plane = 0;
	unsigned int _firstLine = 0;
	std::vector<Line> _lines;
	ImVec2 _position;
	ImVec2 _size;
};

#endif
