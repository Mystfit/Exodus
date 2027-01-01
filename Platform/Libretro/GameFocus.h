// Works out whether the frontend is giving every key to the game, which RetroArch calls Game Focus. It hides the mouse cursor while it
// does that, but doesn't tell the core. Otherwise, the frontend keeps the keys which it uses itself. The core can still see that those
// are held, without getting an event. So if an event arrives for one which was kept before, Game Focus must have been turned on. This
// includes the key for Game Focus itself: turning it on keeps the press and sends the release, and turning it off does the opposite.
#ifndef __GAMEFOCUS_H__
#define __GAMEFOCUS_H__
#include "libretro.h"
#include <vector>

class GameFocus
{
public:
	void AddKey(bool down, unsigned int key);
	void Update(retro_input_state_t getInputState);
	bool IsOn() const { return _lastSentFrame > _lastKeptFrame; }

	// This is from the last update
	bool IsKeyHeld() const { return _keyHeld; }

private:
	struct Key
	{
		bool held = false;
		bool keptBefore = false;
		int eventFrames[2] = {NoFrame, NoFrame}; // For releasing and pressing it
	};
	struct Change { unsigned int key; bool down; int frame; };

private:
	static constexpr int NoFrame = -1000;

private:
	std::vector<Key> _keys = std::vector<Key>(RETROK_LAST);
	std::vector<Change> _changes;
	int _frame = 0;
	int _lastKeptFrame = NoFrame;
	int _lastSentFrame = NoFrame;
	bool _keyHeld = false;
};

#endif
