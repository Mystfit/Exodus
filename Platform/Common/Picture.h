// The last complete picture from the VDP, ready to be drawn
#ifndef __PICTURE_H__
#define __PICTURE_H__
#include "315-5313/IS315_5313.h"
#include <vector>

class Picture
{
public:
	// Copies the last complete picture, if it's new. Returns the number of pictures completed since the last call. Changed is true if
	// the pixels were copied again, which also happens when the borders are turned on or off.
	unsigned int Update(IS315_5313& vdp, bool running, bool showBorders, bool pal, bool& changed);
	void Clear();

	// Each pixel is four bytes, which are red, green, blue, and one that isn't used
	bool IsEmpty() const { return _pixels.empty(); }
	int GetWidth() const { return _width; }
	int GetHeight() const { return _height; }
	const unsigned int* GetPixels() const { return _pixels.data(); }
	double GetAspectRatio() const { return _aspectRatio; }
	unsigned int GetPlane() const { return _plane; }

	// Converts between places in the picture, from 0 to 1, and in the VDP's image buffer, where lines and pixels are numbered from
	// the start and include the borders. GetPixelAt returns false if the position is outside the picture.
	bool GetPixelAt(float x, float y, unsigned int& line, unsigned int& pixel) const;
	void GetPosition(unsigned int line, float pixel, float& x, float& y) const;

private:
	// The part of a line which is shown
	struct Line { unsigned int start; unsigned int width; };

private:
	std::vector<unsigned int> _pixels;
	int _width = 0;
	int _height = 0;
	double _aspectRatio = 1.0;
	unsigned int _lastFrameToken = 0;
	bool _lastShowBorders = false;
	bool _lastShowFinished = false;
	unsigned int _plane = 0;
	unsigned int _firstLine = 0;
	std::vector<Line> _lines;
};

#endif
