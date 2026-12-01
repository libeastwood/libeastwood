/*
Copyright (C) 2000, 2001  Ryan Nunn

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
*/

// XMIDI/MIDI Converter/Loader

#ifndef EASTWOOD_XMIFILE_H
#define EASTWOOD_XMIFILE_H

#include <bitset>
#include <deque>
#include <list>
#include <string>
#include <vector>

#include "eastwood/IStream.h"
#include "eastwood/OStream.h"
#include "eastwood/IffFile.h"

namespace eastwood {

struct midi_event;
enum EventType {
    // Standard MIDI file event types
    EV_INVALID		= 0x00,
    EV_NOTE_OFF		= 0x80,
    EV_NOTE_ON		= 0x90,
    EV_POLY_PRESS	= 0xA0,
    EV_CONTROL		= 0xB0,
    EV_PROG		= 0xC0,
    EV_CHAN_PRES	= 0xD0,
    EV_PITCH		= 0xE0,
    EV_SYSEX		= 0xF0,
    EV_ESC		= 0xf7,
    EV_META		= 0xff,
    // Standard MIDI meta-event types
    META_EOT		= 0x2f,
    META_TRK_NAME	= 0x03,
    META_INS_NAME	= 0x04,
    META_TEMPO		= 0x51
};

class   XmiFile
{
    public:
	XmiFile(std::istream &source);
	~XmiFile();

	int32_t number_of_tracks()
	{
	    return info.tracks;
	};

	// Write one MIDI track. Returns the number of bytes, or -1 on stream
	// failure. Stream exceptions propagate; flushing is the caller's job.
	int32_t retrieve(uint32_t track, std::ostream &dest);

	// Convert all tracks without retaining the input stream.
	[[nodiscard]] static std::vector<std::string> decodeMidi(std::istream& source);

    protected:
	struct  midi_descriptor
	{
	    uint16_t	type;
	    uint16_t	tracks;
	};

	midi_descriptor	info;


    private:
	XmiFile(); // No default constructor

	// List manipulation
	void createNewEvent(int32_t time);

	// Variable length quantity
	void putVLQ(std::ostream &dest, uint32_t value);

	void convertEvent(std::istream &chunk, int32_t time, EventType status, int32_t size);
	void convertSystemMessage(std::istream &chunk, int32_t time, EventType status);

	int32_t decodeXmiEvents(std::istream &chunk);
	void writeTrackEvents(std::ostream &dest, const midi_event *first);

	int32_t extractTracks();
	void clearEvents() noexcept;

	IffFile			_iff;
	std::vector<midi_event*>	_events;
	std::vector<int16_t>	timing;

	midi_event		*list;
	midi_event		*current;

};

}

#endif //RANDGEN_XMIFILE_H
