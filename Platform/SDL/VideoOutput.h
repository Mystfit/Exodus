// Copies each picture from the VDP to a texture, and draws it with the correct shape
#ifndef __VIDEOOUTPUT_H__
#define __VIDEOOUTPUT_H__
#include "315-5313/IS315_5313.h"
#include <SDL3/SDL.h>
#include <string>
#include <vector>

class VideoOutput
{
public:
	~VideoOutput();

	// Copies the last complete picture, if it's new. Returns the number of pictures completed since the last call.
	unsigned int Update(SDL_Renderer* renderer, IS315_5313& vdp, bool showBorders, bool pal);
	void Draw(SDL_Renderer* renderer, const SDL_FRect& area, bool wholeMultiples, bool smooth);
	void Clear();
	bool SaveImage(const std::string& path) const;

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
};

#endif
