// Where the picture from the console was last drawn, so that the debugger can point to parts of it
#ifndef __PICTUREVIEW_H__
#define __PICTUREVIEW_H__
#include "../Common/Picture.h"
#include "imgui.h"

class PictureView
{
public:
	PictureView(const Picture& picture);
	void SetArea(const ImVec2& position, const ImVec2& size);

	// Lines and pixels are numbered from the start of the VDP's image buffer. GetPixelAt returns false if the position is outside the
	// picture.
	bool GetPixelAt(const ImVec2& position, unsigned int& line, unsigned int& pixel) const;
	ImVec2 GetPosition(unsigned int line, float pixel) const;

	// Draws the outlines and markers which are turned on in the VDP's debug settings
	void DrawOverlays(ImDrawList& drawList, const IS315_5313& vdp) const;

private:
	const Picture& _picture;
	ImVec2 _position;
	ImVec2 _size;
};

#endif
