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


#include "eastwood/XmiFile.h"

#include <array>
#include <limits>
#include <sstream>

// XMIDI Controllers
#define XMIDI_CONTROLLER_FOR_LOOP	116
#define XMIDI_CONTROLLER_NEXT_BREAK	117

// Maximum number of for loops we'll allow
#define XMIDI_MAX_FOR_LOOP_COUNT	128

// This is used to correct incorrect patch, vol and pan changes in midi files
// The bias is just a value to used to work out if a vol and pan belong with a 
// patch change. This is to ensure that the default state of a midi file is with
// the tracks centred, unless the first patch change says otherwise.
#define PATCH_VOL_PAN_BIAS	5

namespace eastwood {

namespace {

void writeU16BE(std::ostream &stream, uint16_t value)
{
    const uint16_t bytes = htobe16(value);
    stream.write(reinterpret_cast<const char*>(&bytes), sizeof(bytes));
}

void writeU32BE(std::ostream &stream, uint32_t value)
{
    const uint32_t bytes = htobe32(value);
    stream.write(reinterpret_cast<const char*>(&bytes), sizeof(bytes));
}

} // namespace

struct midi_event
{
    int32_t			time;
    EventType			status;

    uint8_t			data[2];

    std::vector<uint8_t>	buffer;

    midi_event			*next;

    midi_event() : time(0), status(), buffer(), next(nullptr)
    {
    }

};

// Constructor
XmiFile::XmiFile(std::istream &source) :
    info(), _iff(source), _events(), timing(), list(nullptr), current(nullptr)
{
    extractTracks();
}

XmiFile::~XmiFile()
{
}

int32_t XmiFile::retrieve(uint32_t track, std::ostream &dest)
{
    if (_events.empty())
        throw(Exception(LOG_ERROR, __FUNCTION__, "No midi data in loaded."));

    if (track >= info.tracks)
        throw(Exception(LOG_ERROR, __FUNCTION__, "Can't retrieve MIDI data, track out of range"));

    if (!dest)
        return -1;

    // Stage only the track payload so the caller's stream need not be seekable.
    std::ostringstream payload(std::ios::binary);
    payload.exceptions(std::ios::badbit | std::ios::failbit);
    writeTrackEvents(payload, _events[track]);
    const auto bytes = payload.view();
    constexpr int32_t headerBytes = 22; // 14 for MThd, 8 for MTrk.
    if (bytes.size() > std::numeric_limits<int32_t>::max() - headerBytes)
        throw(Exception(LOG_ERROR, __FUNCTION__, "MIDI track is too large"));

    dest.write("MThd", 4);
    writeU32BE(dest, 6);
    writeU16BE(dest, 0);
    writeU16BE(dest, 1);
    writeU16BE(dest, static_cast<uint16_t>(timing[track]));

    dest.write("MTrk", 4);
    writeU32BE(dest, static_cast<uint32_t>(bytes.size()));
    dest.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return dest ? headerBytes + static_cast<int32_t>(bytes.size()) : -1;
}

// Sets current to the new event and updates list
void XmiFile::createNewEvent(int32_t time)
{
    if (!list) {
	list = current = new midi_event;
	if (time)
	    current->time = time;
	return;
    }

    if (time < 0) {
	midi_event *event = new midi_event;
	event->next = list;
	list = current = event;
	return;
    }

    if (current->time > time)
	current = list;

    while (current->next) {
	if (current->next->time > time)	{
	    midi_event *event = new midi_event;

	    event->next = current->next;
	    current->next = event;
	    current = event;
	    current->time = time;
	    return;
	}

	current = current->next;
    }

    current->next = new midi_event;
    current = current->next;
    current->time = time;
}


// Conventional Variable Length Quantity
int32_t XmiFile::getVLQ(uint32_t &quant)
{
    int32_t i;
    quant = 0;
    uint32_t data;
    IffChunk chunk = _iff.getChunk();

    for (i = 0; i < 4; i++) {
	data = chunk->get();
	quant <<= 7;
	quant |= data & 0x7F;

	if (!(data & EV_NOTE_OFF)) {
	    i++;
	    break;
	}

    }
    return i;
}

// XMI delays add up to four low-bit bytes. Leave the next status byte
// in the stream; it belongs to the event decoder, not to the delay.
static uint32_t readXmiDelta(std::istream &chunk)
{
    uint32_t delta = 0;
    for (unsigned count = 0; count < 4; ++count) {
        const auto next = chunk.peek();
        if (next == std::istream::traits_type::eof() || (next & 0x80))
            break;
        delta += static_cast<uint32_t>(chunk.get());
    }
    return delta;
}

void XmiFile::putVLQ(std::ostream &dest, uint32_t value)
{
    // A MIDI VLQ is at most four 7-bit groups.
    if (value > 0x0fffffff)
        throw(Exception(LOG_ERROR, __FUNCTION__, "MIDI variable-length value is too large"));

    std::array<unsigned char, 4> bytes;
    auto *first = bytes.data() + bytes.size();
    *--first = static_cast<unsigned char>(value & 0x7f);
    while ((value >>= 7) != 0)
        *--first = static_cast<unsigned char>((value & 0x7f) | 0x80);

    dest.write(reinterpret_cast<const char*>(first), bytes.data() + bytes.size() - first);
}

// Converts Events
//
// Source is at the first data byte
// size 1 is single data byte
// size 2 is dual data byte
// size 3 is XMI Note on
// Returns bytes converted

int32_t XmiFile::convertEvent(const int32_t time, const EventType status, const int32_t size)
{
    uint32_t	delta = 0;
    int32_t	data;
    IffChunk chunk = _iff.getChunk();

    data = chunk->get();


    // Bank changes are handled here
    if ((status & 0xf0) == EV_CONTROL && data == 0) {
	data = chunk->get();

	createNewEvent (time);
	current->status = status;
	current->data[0] = 0;
	current->data[1] = data;


	return 2;
    }

    createNewEvent(time);
    current->status = status;

    current->data[0] = data;

    if (size == 1)
	return 1;

    current->data[1] = chunk->get();

    if (size == 2)
	return 2;

    // XMI Note On handling
    midi_event *prev = current;
    int32_t i = getVLQ(delta);
    createNewEvent(time+delta*3);

    current->status = status;
    current->data[0] = data;
    current->data[1] = 0;
    current = prev;

    return i + 2;
}

// Simple routine to convert system messages
int32_t XmiFile::convertSystemMessage(const int32_t time, const EventType status)
{
    int32_t i=0;
    uint32_t bufsiz;
    IffChunk chunk = _iff.getChunk();

    createNewEvent(time);
    current->status = status;

    // Handling of Meta events
    if (status == EV_META) {
	current->data[0] = chunk->get();
	i++;	
    }

    i += getVLQ(bufsiz);
    current->buffer.resize(bufsiz);

    if (current->buffer.empty()) return i;

    chunk->read(reinterpret_cast<char*>(&current->buffer.front()), current->buffer.size());

    return i+current->buffer.size();
}

// Decode an XMIDI EVNT chunk and return its MIDI timing division.
int32_t XmiFile::decodeXmiEvents()
{
    int32_t time = 0;
    bool end = false;
    int32_t tempo = 500000;
    bool tempoSet = false;

    const auto chunk = _iff.getChunk();

    while (!end && !chunk->eof()) {
        time += readXmiDelta(*chunk) * 3;
        const auto status = static_cast<EventType>(chunk->get());

	switch (status & 0xf0) {
	    case EV_NOTE_ON:
		convertEvent(time, status, 3);
		break;

		// 2 byte data
	    case EV_NOTE_OFF:
	    case EV_POLY_PRESS:
	    case EV_CONTROL:
	    case EV_PITCH:
		convertEvent(time, status, 2);
		break;


		// 1 byte data
	    case EV_PROG:
	    case EV_CHAN_PRES:
		convertEvent(time, status, 1);
		break;


	    case EV_SYSEX: {
		bool firstTempo = false;
		if (status == EV_META) {
		    const auto position = chunk->tellg();
		    const auto type = chunk->get();
		    if (type == META_EOT)
			end = true;
		    if (type == META_TEMPO) {
			if (tempoSet) {
			    uint32_t length;
			    getVLQ(length);
			    chunk->ignore(length);
			    break;
			}
			firstTempo = !tempoSet;
		    }
		    chunk->seekg(position);
		}
		convertSystemMessage(time, status);
		if (firstTempo && current->buffer.size() == 3) {
		    const auto &bytes = current->buffer;
		    const auto micros = (static_cast<int32_t>(bytes[0]) << 16) |
		                        (static_cast<int32_t>(bytes[1]) << 8) | bytes[2];
		    // XMI conversion expands event deltas by three.
		    tempo = 3 * micros;
		    tempoSet = true;
		}
		break;
	    }

	    default:
		break;
	}

    }
    return (tempo*3)/25000;
}

void XmiFile::writeTrackEvents(std::ostream &dest, const midi_event *first)
{
    int32_t time = 0;
    uint8_t lastStatus = 0;
    bool end = false;
    for (auto *event = first; event && !end; event = event->next) {
        putVLQ(dest, static_cast<uint32_t>(event->time - time));
        time = event->time;
        if (event->status != lastStatus || event->status >= EV_SYSEX)
            dest.put(event->status);
        lastStatus = event->status;

        switch (event->status & 0xf0) {
        case EV_NOTE_OFF:
        case EV_NOTE_ON:
        case EV_POLY_PRESS:
        case EV_CONTROL:
        case EV_PITCH:
            dest.put(event->data[0]);
            dest.put(event->data[1]);
            break;

        case EV_PROG:
        case EV_CHAN_PRES:
            dest.put(event->data[0]);
            break;

        case EV_SYSEX:
            if (event->status == EV_META) {
                end = event->data[0] == META_EOT;
                dest.put(event->data[0]);
            }
            putVLQ(dest, static_cast<uint32_t>(event->buffer.size()));
            if (!event->buffer.empty())
                dest.write(reinterpret_cast<const char*>(event->buffer.data()),
                           static_cast<std::streamsize>(event->buffer.size()));
            break;

        default:
            break;
        }
    }
}

int32_t XmiFile::extractTracks()
{
    int32_t 		count = 0;
    int16_t		ppqn;

    IffChunk		chunk = _iff.getChunk();
    // Could be XMIDI
    if(_iff.getType() == ID_FORM) {

	// XDIRless XMIDI, we can handle them here.
	if (_iff.getGroupType() == ID_XMID) {	
	    //cerr << "Warning: XMIDI doesn't have XDIR" << endl;
	    info.tracks = 1;

	} // Not an XMIDI that we recognise
	else if (_iff.getGroupType() != ID_XDIR)
	    throw(Exception(LOG_ERROR, __FUNCTION__, "Not a recognised XMID, expected 'XDIR' or 'XMID' section, got '%s'", ID2string(_iff.getGroupType()).c_str()));
	else {
	    info.tracks = 0;


	    if(chunk->id == ID_INFO)
		info.tracks = chunk->getU16LE();
	    else
		throw(Exception(LOG_ERROR, __FUNCTION__, "Expected 'INFO' section, got '%s'", static_cast<std::string>(*chunk).c_str()));

	    chunk = _iff.next();

	    if(_iff.getType(-2) != ID_CAT)
		throw(Exception(LOG_ERROR, __FUNCTION__, "Not a recognised XMID, expected 'CAT ' section, got '%s'", ID2string(_iff.getType(-2)).c_str()));

	    if(_iff.getGroupType() != ID_XMID)
		throw(Exception(LOG_ERROR, __FUNCTION__, "Chunk id '%s' != 'XMID'", ID2string(_iff.getGroupType()).c_str()));

	}

	// Ok it's an XMID, so pass it to the ExtractCode

	_events.resize(info.tracks);// = new midi_event *[info.tracks];
	timing.resize(info.tracks);

	for(IffChunk chunk = _iff.getChunk(); chunk && count != info.tracks; chunk = _iff.next()) {
	    if(chunk->id != ID_EVNT) {
		continue;
	    }

	    list = nullptr;

	    // Convert it
	    if (!(ppqn = decodeXmiEvents())) {
		//cerr << "Unable to convert data" << endl;
		break;
	    }
	    timing[count] = ppqn;
	    _events[count] = list;

	    // Increment Counter
	    count++;
	}


	return 1;

    }

    return 0;	
}

}
