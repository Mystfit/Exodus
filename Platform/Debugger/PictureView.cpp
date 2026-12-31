#include "PictureView.h"
#include <algorithm>
#include <list>

//----------------------------------------------------------------------------------------------------------------------
PictureView::PictureView(const Picture& picture)
:_picture(picture)
{ }

//----------------------------------------------------------------------------------------------------------------------
void PictureView::SetArea(const ImVec2& position, const ImVec2& size)
{
	_position = position;
	_size = size;
}

//----------------------------------------------------------------------------------------------------------------------
bool PictureView::GetPixelAt(const ImVec2& position, unsigned int& line, unsigned int& pixel) const
{
	return _picture.GetPixelAt((position.x - _position.x) / _size.x, (position.y - _position.y) / _size.y, line, pixel);
}

//----------------------------------------------------------------------------------------------------------------------
ImVec2 PictureView::GetPosition(unsigned int line, float pixel) const
{
	float x;
	float y;
	_picture.GetPosition(line, pixel, x, y);
	return ImVec2(_position.x + (x * _size.x), _position.y + (y * _size.y));
}

//----------------------------------------------------------------------------------------------------------------------
void PictureView::DrawOverlays(ImDrawList& drawList, const IS315_5313& vdp) const
{
	if (_picture.IsEmpty())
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
		vdp.GetImageBufferActiveScanPosY(_picture.GetPlane(), startY, endY);
		vdp.GetImageBufferActiveScanPosX(_picture.GetPlane(), startY, startX, endX);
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
		std::list<IS315_5313::SpriteBoundaryLineEntry> lines = vdp.GetSpriteBoundaryLines(_picture.GetPlane());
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
