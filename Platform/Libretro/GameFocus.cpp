#include "GameFocus.h"
#include <stdlib.h>
#include <algorithm>

// An event and the change it's for can arrive this many frames apart, as frontends get them in different ways
static const int MaximumDelay = 3;

//----------------------------------------------------------------------------------------------------------------------
void GameFocus::AddKey(bool down, unsigned int key)
{
	if (key >= _keys.size())
	{
		return;
	}

	// The next update is the first one which can see this key change
	int frame = _frame + 1;
	_keys[key].eventFrames[down? 1: 0] = frame;
	if (_keys[key].keptBefore)
	{
		_lastSentFrame = frame;
	}
}

//----------------------------------------------------------------------------------------------------------------------
void GameFocus::Update(retro_input_state_t getInputState)
{
	++_frame;
	_keyHeld = false;
	for (unsigned int i = RETROK_FIRST + 1; i < _keys.size(); ++i)
	{
		bool held = (getInputState(0, RETRO_DEVICE_KEYBOARD, 0, i) != 0);
		_keyHeld |= held;
		if (held != _keys[i].held)
		{
			_keys[i].held = held;
			_changes.push_back({i, held, _frame});
		}
	}

	// Check the changes which have had enough time for an event to arrive
	while (!_changes.empty() && ((_frame - _changes.front().frame) >= MaximumDelay))
	{
		Change change = _changes.front();
		_changes.erase(_changes.begin());
		Key& key = _keys[change.key];
		if (abs(key.eventFrames[change.down? 1: 0] - change.frame) <= MaximumDelay)
		{
			continue;
		}

		// When the window loses the focus, keys can be released without an event. That doesn't mean the frontend is using them.
		if (change.down)
		{
			key.keptBefore = true;
			_lastSentFrame = std::max(_lastSentFrame, key.eventFrames[0]);
		}
		if (key.keptBefore)
		{
			_lastKeptFrame = std::max(_lastKeptFrame, change.frame);
		}
	}
}
