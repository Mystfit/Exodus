// Draws the picture from the console with the correct shape, using SDL
#ifndef __VIDEOOUTPUT_H__
#define __VIDEOOUTPUT_H__
#include "../Debugger/PictureView.h"
#include <SDL3/SDL.h>
#include "imgui.h"
#include <string>

class VideoOutput
{
public:
	VideoOutput() = default;
	VideoOutput(const VideoOutput&) = delete;
	VideoOutput& operator=(const VideoOutput&) = delete;
	~VideoOutput();

	// Copies the last complete picture, if it's new. Returns the number of pictures completed since the last call.
	unsigned int Update(SDL_Renderer* renderer, IS315_5313& vdp, bool running, bool showBorders, bool pal);
	void Draw(SDL_Renderer* renderer, const SDL_FRect& area, bool wholeMultiples, bool smooth, const ImVec2& uiScale);
	void Clear();
	bool SaveImage(const std::string& path) const;
	const PictureView& GetView() const { return _view; }

private:
	Picture _picture;
	PictureView _view{_picture};
	SDL_Texture* _texture = nullptr;
	int _textureWidth = 0;
	int _textureHeight = 0;
};

#endif
